#include "EmulatorCore.hpp"

namespace nosso {

bool EmulatorCore::initialize() {
    if (state_ != CoreState::Stopped) return false;
    state_ = CoreState::Ready;
    return true;
}

void EmulatorCore::shutdown() noexcept {
    state_ = CoreState::Stopped;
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
        state_ = CoreState::Ready; // HLE dispatch will resume the CPU after handling the SVC.
    }
    return result;
}

} // namespace nosso
