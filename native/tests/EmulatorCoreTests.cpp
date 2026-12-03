#include "EmulatorCore.hpp"
#include "../hle/KernelSession.hpp"
#include "../hle/KernelSync.hpp"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <vector>

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

void testCoreSvcExecutionAndGuestMemory() {
    nosso::EmulatorCore core;
    require(core.initialize(), "initialize integrated emulator core");
    require(core.state() == nosso::CoreState::Ready, "core enters ready state");
    require(core.mapGuestMemory(0x10000, 0x1000, nosso::MemoryPermission::ReadWrite),
            "map guest executable page");
    require(core.mapGuestMemory(0x20000, 0x1000, nosso::MemoryPermission::ReadWrite),
            "map guest stack page");
    const std::array<uint32_t, 5> code{{
        0xD2A00041U, // MOVZ X1, #2, LSL #16
        0xF2806001U, // MOVK X1, #0x300
        0xD4000841U, // SVC #0x42
        0xF9000020U, // STR X0, [X1]
        0xD503201FU  // NOP
    }};
    require(core.loadCode(0x10000, code.data(), sizeof(code)), "load guest code");
    auto process = core.findProcess(core.mainProcessId());
    require(process && process->protectMemory(0x10000, 0x1000,
                    nosso::MemoryPermission::ReadExecute), "protect guest code RX");
    uint32_t firstInstruction = 0;
    require(process->readMemory(0x10000, &firstInstruction, sizeof(firstInstruction)),
            "RX guest page remains readable");
    const uint8_t forbiddenWrite = 0;
    require(!process->writeMemory(0x10000, &forbiddenWrite, sizeof(forbiddenWrite)),
            "RX guest page rejects writes");
    require(!process->readMemory(0x21000, &firstInstruction, sizeof(firstInstruction)),
            "unmapped memory is not readable");
    require(core.registerSvc(0x42U, [](nosso::hle::SvcContext& context) {
        context.x[0] = 0x123456789ABCDEF0ULL;
        return nosso::hle::SvcResult::Handled;
    }), "register test HLE service");
    require(core.start(0x10000, 0x21000), "start guest thread");
    require(core.state() == nosso::CoreState::Running, "core enters running state");
    const auto svc = core.runSlice(3);
    require(svc.reason == nosso::CpuStopReason::SupervisorCall,
            "guest SVC is routed through integrated dispatcher");
    const auto after = core.runSlice(2);
    require(after.reason == nosso::CpuStopReason::BudgetExhausted,
            "guest resumes after handled SVC");
    uint64_t observed = 0;
    require(process->readMemory(0x20300, &observed, sizeof(observed)),
            "read result written by resumed guest code");
    require(observed == 0x123456789ABCDEF0ULL,
            "HLE return register reaches guest instruction stream");
    core.shutdown();
    require(core.state() == nosso::CoreState::Stopped, "shutdown resets core state");
}

void testProcessHandlesAndLifecycle() {
    nosso::EmulatorCore core;
    require(core.initialize(), "initialize process lifecycle core");
    auto process = core.createProcess(7);
    require(process && process->state() == nosso::hle::ProcessState::Running,
            "create independent guest process");
    auto event = std::make_shared<nosso::hle::KernelEvent>(true, true);
    const auto handle = process->insertHandle(event);
    require(handle != 0 && process->handleCount() == 1, "insert process kernel handle");
    require(std::dynamic_pointer_cast<nosso::hle::KernelEvent>(process->getHandle(handle)) == event,
            "resolve typed process kernel handle");
    require(process->closeHandle(handle) && process->handleCount() == 0,
            "close process kernel handle");
    require(core.terminateProcess(7), "terminate independent process");
    require(!core.findProcess(7), "terminated process is no longer discoverable");
    core.shutdown();
}

void testSchedulerPriorityWaitWakeAndTermination() {
    nosso::hle::ThreadScheduler scheduler;
    nosso::CpuContext context{};
    context.pc = 0x10000;
    context.sp = 0x20000;
    const auto low = scheduler.create(20, context, 1);
    const auto high = scheduler.create(5, context, 1);
    const auto middle = scheduler.create(10, context, 2);
    require(low && high && middle, "create threads across guest processes");
    require(scheduler.scheduleNext()->id() == high->id(),
            "scheduler selects the numerically highest priority");
    require(scheduler.yield(high->id()), "running thread yields into ready queue");
    require(scheduler.setPriority(low->id(), 1), "change ready thread priority");
    require(scheduler.scheduleNext()->id() == low->id(),
            "priority update affects next scheduling decision");
    require(scheduler.setWaiting(low->id()), "running thread enters wait state");
    require(scheduler.scheduleNext()->id() == high->id(),
            "waiting thread is excluded from scheduling");
    require(scheduler.wake(low->id()), "wake waiting thread");
    require(scheduler.scheduleNext()->id() == low->id(),
            "woken high-priority thread becomes eligible");
    require(scheduler.terminate(low->id()), "terminate running guest thread");
    require(scheduler.scheduleNext()->id() == high->id(),
            "terminated thread is never scheduled again");
    require(scheduler.terminateProcessThreads(2) == 1,
            "process teardown terminates its remaining guest threads");
    require(scheduler.liveThreadCount() == 1,
            "live thread count excludes terminated threads");
}

void testKernelSynchronizationAndIpc() {
    nosso::hle::KernelEvent manual(true, false);
    require(!manual.tryWait(), "unsignaled event does not wake waiter");
    manual.signal();
    require(manual.tryWait() && manual.tryWait(), "manual-reset event remains signaled");
    manual.reset();
    require(!manual.tryWait(), "reset clears manual event");

    nosso::hle::KernelEvent automatic(false, true);
    require(automatic.tryWait() && !automatic.tryWait(),
            "auto-reset event is consumed by one waiter");

    nosso::hle::KernelMutex mutex;
    require(mutex.lock(11), "guest thread acquires free mutex");
    require(!mutex.lock(12), "different guest thread cannot steal mutex");
    require(!mutex.unlock(12), "non-owner cannot release mutex");
    require(mutex.unlock(11), "owner releases mutex");

    auto pair = nosso::hle::KernelSession::createPair();
    require(pair.first && pair.second, "create paired IPC sessions");
    nosso::hle::IpcMessage outgoing;
    outgoing.payload = {0x10, 0x20, 0x30, 0x40};
    require(pair.first->send(std::move(outgoing)), "send bounded IPC message");
    nosso::hle::IpcMessage incoming;
    require(pair.second->receive(incoming), "receive IPC message on peer");
    require(incoming.payload == std::vector<uint8_t>({0x10, 0x20, 0x30, 0x40}),
            "IPC payload is preserved");
    require(!pair.second->receive(incoming), "receive drains queued message");
    require(pair.first->close(), "close IPC endpoint");
    require(!pair.second->send({}), "closed peer rejects new IPC message");
}
}

int main() {
    testCoreSvcExecutionAndGuestMemory();
    testProcessHandlesAndLifecycle();
    testSchedulerPriorityWaitWakeAndTermination();
    testKernelSynchronizationAndIpc();
    std::cout << "All integrated emulator core tests passed\n";
    return 0;
}
