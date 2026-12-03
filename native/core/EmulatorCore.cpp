#include "EmulatorCore.hpp"

#include <chrono>
#include <utility>

namespace nosso {

bool EmulatorCore::initialize() {
    if (state_ != CoreState::Stopped) return false;
    processes_.clear();
    auto mainProcess = std::make_shared<hle::KernelProcess>(mainProcessId_);
    if (!mainProcess->start()) return false;
    processes_.emplace(mainProcessId_, std::move(mainProcess));
    svcDispatcher_.clear();

    // Small, explicitly supported Horizon-compatible SVC subset.
    if (!svcDispatcher_.registerHandler(0x10U, [](hle::SvcContext& context) {
            context.x[0] = 0; // Single emulated CPU core for now.
            return hle::SvcResult::Handled;
        }) ||
        !svcDispatcher_.registerHandler(0x1EU, [](hle::SvcContext& context) {
            const auto now = std::chrono::steady_clock::now().time_since_epoch();
            const auto nanoseconds =
                    std::chrono::duration_cast<std::chrono::nanoseconds>(now).count();
            context.x[0] = static_cast<uint64_t>(nanoseconds) * 192U / 10000U;
            return hle::SvcResult::Handled;
        }) ||
        !svcDispatcher_.registerHandler(0x0BU, [this](hle::SvcContext& context) {
            if (context.x[0] != 0) return hle::SvcResult::NotImplemented;
            return yieldGuestThread() ? hle::SvcResult::Handled : hle::SvcResult::InvalidCall;
        }) ||
        !svcDispatcher_.registerHandler(0x0AU, [this](hle::SvcContext&) {
            return activeThreadId_ != 0 && terminateGuestThread(activeThreadId_)
                    ? hle::SvcResult::Handled : hle::SvcResult::InvalidCall;
        })) {
        svcDispatcher_.clear();
        processes_.clear();
        return false;
    }

    state_ = CoreState::Ready;
    return true;
}

void EmulatorCore::shutdown() noexcept {
    state_ = CoreState::Stopped;
    svcDispatcher_.clear();
    scheduler_.reset();
    for (auto& entry : processes_) entry.second->terminate();
    processes_.clear();
    activeThreadId_ = 0;
}

std::shared_ptr<hle::KernelProcess> EmulatorCore::createProcess(uint64_t processId) {
    if (state_ == CoreState::Stopped || processId == 0 || processes_.find(processId) != processes_.end()) return {};
    auto process = std::make_shared<hle::KernelProcess>(processId);
    if (!process->start()) return {};
    processes_.emplace(processId, process);
    return process;
}

std::shared_ptr<hle::KernelProcess> EmulatorCore::findProcess(uint64_t processId) const {
    const auto it = processes_.find(processId);
    return it == processes_.end() || it->second->state() != hle::ProcessState::Running
        ? std::shared_ptr<hle::KernelProcess>{} : it->second;
}

bool EmulatorCore::terminateProcess(uint64_t processId) {
    const auto it = processes_.find(processId);
    if (it == processes_.end() || processId == mainProcessId_) return false;
    const auto active = scheduler_.find(activeThreadId_);
    const bool activeBelongsToProcess = active && active->processId() == processId;
    scheduler_.terminateProcessThreads(processId);
    if (activeBelongsToProcess) {
        activeThreadId_ = 0;
        switchToNextThread();
    }
    if (!it->second->terminate()) return false;
    processes_.erase(it);
    return true;
}

bool EmulatorCore::mapGuestMemory(uint64_t address, uint64_t size, MemoryPermission permission) {
    const auto process = findProcess(mainProcessId_);
    return process && process->mapMemory(address, size, permission);
}

bool EmulatorCore::loadCode(uint64_t address, const void* bytes, size_t size) {
    const auto process = findProcess(mainProcessId_);
    return process && process->writeMemory(address, bytes, size);
}

bool EmulatorCore::start(uint64_t entryPoint, uint64_t stackPointer) noexcept {
    if (state_ != CoreState::Ready) return false;
    const auto mainProcess = findProcess(mainProcessId_);
    if (!mainProcess || !mainProcess->validateThreadContext(entryPoint, stackPointer)) return false;
    cpu_.reset(entryPoint, stackPointer);
    const auto thread = scheduler_.create(0, cpu_.saveContext(), mainProcessId_);
    if (!thread) return false;
    const auto selected = scheduler_.scheduleNext();
    if (!selected) { scheduler_.reset(); return false; }
    activeThreadId_ = selected->id();
    cpu_.loadContext(selected->context());
    state_ = CoreState::Running;
    return true;
}

uint64_t EmulatorCore::createGuestThread(uint64_t entryPoint, uint64_t stackPointer, int32_t priority, uint64_t processId) {
    if (state_ != CoreState::Running || entryPoint == 0 || stackPointer == 0) return 0;
    const auto process = findProcess(processId);
    if (!process || !process->validateThreadContext(entryPoint, stackPointer)) return 0;
    hle::GuestCpuContext context{};
    context.pc = entryPoint;
    context.sp = stackPointer;
    const auto thread = scheduler_.create(priority, context, processId);
    return thread ? thread->id() : 0;
}

bool EmulatorCore::yieldGuestThread() {
    if (activeThreadId_ == 0 || state_ != CoreState::Running) return false;
    const auto active = scheduler_.find(activeThreadId_);
    if (!active) return false;
    active->context() = cpu_.saveContext();
    if (!scheduler_.yield(activeThreadId_)) return false;
    activeThreadId_ = 0;
    return switchToNextThread();
}

bool EmulatorCore::waitGuestThread(uint64_t threadId) {
    if (threadId == 0) return false;
    if (threadId == activeThreadId_) {
        const auto active = scheduler_.find(activeThreadId_);
        if (!active) return false;
        active->context() = cpu_.saveContext();
    }
    if (!scheduler_.setWaiting(threadId)) return false;
    if (threadId == activeThreadId_) {
        activeThreadId_ = 0;
        switchToNextThread();
    }
    return true;
}

bool EmulatorCore::wakeGuestThread(uint64_t threadId) { return scheduler_.wake(threadId); }

bool EmulatorCore::setGuestThreadPriority(uint64_t threadId, int32_t priority) {
    return state_ == CoreState::Running && scheduler_.setPriority(threadId, priority);
}

bool EmulatorCore::terminateGuestThread(uint64_t threadId) {
    if (!scheduler_.terminate(threadId)) return false;
    if (threadId == activeThreadId_) {
        activeThreadId_ = 0;
        switchToNextThread();
    }
    return true;
}

bool EmulatorCore::registerSvc(uint32_t svcId, hle::SvcDispatcher::Handler handler) {
    return state_ != CoreState::Stopped && svcDispatcher_.registerHandler(svcId, std::move(handler));
}

CpuRunResult EmulatorCore::runSlice(uint64_t instructionBudget) {
    if (state_ != CoreState::Running) {
        CpuRunResult result{};
        result.reason = CpuStopReason::MemoryFault;
        return result;
    }
    auto active = scheduler_.find(activeThreadId_);
    if (!active || active->state() != hle::GuestThreadState::Running) {
        if (!switchToNextThread()) {
            if (scheduler_.liveThreadCount() == 0) state_ = CoreState::Ready;
            CpuRunResult idle{};
            idle.reason = CpuStopReason::BudgetExhausted;
            return idle;
        }
        active = scheduler_.find(activeThreadId_);
    }
    if (!active) {
        CpuRunResult fault{};
        fault.reason = CpuStopReason::MemoryFault;
        return fault;
    }

    cpu_.loadContext(active->context());
    CpuRunResult result{};
    const auto process = findProcess(active->processId());
    const bool executed = process && process->accessMemory(
        [&](GuestMemory& processMemory) { result = cpu_.run(processMemory, instructionBudget); });
    if (!executed) result.reason = CpuStopReason::MemoryFault;
    active->context() = cpu_.saveContext();

    if (result.reason == CpuStopReason::InvalidInstruction || result.reason == CpuStopReason::MemoryFault) {
        scheduler_.terminate(activeThreadId_);
        activeThreadId_ = 0;
        if (!switchToNextThread()) state_ = CoreState::Faulted;
    } else if (result.reason == CpuStopReason::SupervisorCall) {
        hle::SvcContext context{};
        context.x = cpu_.x;
        context.fp = cpu_.fp;
        context.pc = cpu_.pc;
        context.sp = cpu_.sp;
        context.n = cpu_.n;
        context.z = cpu_.z;
        context.c = cpu_.c;
        context.v = cpu_.v;
        const auto svcResult = svcDispatcher_.dispatch(result.exceptionCode, context);
        // A yielding/terminating SVC may already have switched the CPU to a
        // different guest thread. Never overwrite that new context.
        if (activeThreadId_ == active->id() &&
            active->state() == hle::GuestThreadState::Running) {
            cpu_.x = context.x;
            cpu_.fp = context.fp;
            cpu_.pc = context.pc;
            cpu_.sp = context.sp;
            cpu_.n = context.n;
            cpu_.z = context.z;
            cpu_.c = context.c;
            cpu_.v = context.v;
            active->context() = cpu_.saveContext();
        } else {
            hle::GuestCpuContext saved{};
            saved.x = context.x;
            saved.fp = context.fp;
            saved.pc = context.pc;
            saved.sp = context.sp;
            saved.n = context.n;
            saved.z = context.z;
            saved.c = context.c;
            saved.v = context.v;
            active->context() = saved;
        }
        if (svcResult != hle::SvcResult::Handled) {
            state_ = CoreState::Faulted;
            result.reason = CpuStopReason::InvalidInstruction;
        }
    } else if (result.reason == CpuStopReason::BudgetExhausted) {
        if (scheduler_.yield(activeThreadId_)) {
            activeThreadId_ = 0;
            switchToNextThread();
        }
    }
    return result;
}

bool EmulatorCore::switchToNextThread() noexcept {
    const auto selected = scheduler_.scheduleNext();
    if (!selected) return false;
    activeThreadId_ = selected->id();
    cpu_.loadContext(selected->context());
    return true;
}

} // namespace nosso
