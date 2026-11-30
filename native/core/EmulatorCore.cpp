#include "EmulatorCore.hpp"

#include <utility>

namespace nosso {

bool EmulatorCore::initialize() {
    if (state_ != CoreState::Stopped) return false;
    state_ = CoreState::Ready;
    return true;
}

void EmulatorCore::shutdown() noexcept {
    state_ = CoreState::Stopped;
    memory_.clear();
    svcDispatcher_.clear();
    scheduler_.reset();
}

bool EmulatorCore::mapGuestMemory(uint64_t address, uint64_t size, MemoryPermission permission) {
    return state_ != CoreState::Stopped && memory_.map(address, size, permission);
}

bool EmulatorCore::loadCode(uint64_t address, const void* bytes, size_t size) {
    return state_ != CoreState::Stopped && memory_.write(address, bytes, size);
}

bool EmulatorCore::start(uint64_t entryPoint, uint64_t stackPointer) noexcept {
    if (state_ != CoreState::Ready) return false;
    cpu_.reset(entryPoint, stackPointer);
    state_ = CoreState::Running;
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
    CpuRunResult result = cpu_.run(memory_, instructionBudget);
    if (result.reason == CpuStopReason::InvalidInstruction || result.reason == CpuStopReason::MemoryFault) {
        state_ = CoreState::Faulted;
    } else if (result.reason == CpuStopReason::SupervisorCall) {
        hle::SvcContext context{};
        context.x = cpu_.x;
        context.pc = cpu_.pc;
        context.sp = cpu_.sp;
        const auto svcResult = svcDispatcher_.dispatch(result.exceptionCode, context);
        cpu_.x = context.x;
        cpu_.pc = context.pc;
        cpu_.sp = context.sp;
        state_ = svcResult == hle::SvcResult::Handled ? CoreState::Running : CoreState::Faulted;
        if (svcResult != hle::SvcResult::Handled) result.reason = CpuStopReason::InvalidInstruction;
    }
    return result;
}

} // namespace nosso
