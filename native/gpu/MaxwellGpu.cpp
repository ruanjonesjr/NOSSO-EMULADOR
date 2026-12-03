#include "MaxwellGpu.hpp"

#include <utility>

namespace nosso {

MaxwellGpu::MaxwellGpu() noexcept
    : queue_(addressSpace_, processor_) {
    processor_.setMethodHandler([this](const GpuCommandProcessor::MethodWrite& write) {
        return engine_.handle(write);
    });
}

void MaxwellGpu::setDrawHandler(DrawHandler handler) {
    engine_.setDrawHandler(std::move(handler));
}

void MaxwellGpu::setClearHandler(ClearHandler handler) {
    engine_.setClearHandler(std::move(handler));
}

void MaxwellGpu::reset() noexcept {
    engine_.reset();
    processor_.reset();
    addressSpace_.clear();
}

bool MaxwellGpu::mapPushbuffer(uint64_t gpuAddress, std::size_t byteSize) {
    return byteSize != 0 && (byteSize % sizeof(uint32_t)) == 0 &&
        addressSpace_.map(gpuAddress, byteSize, GpuMemoryPermission::ReadWrite);
}

bool MaxwellGpu::writePushbuffer(uint64_t gpuAddress, const uint32_t* words,
                                 std::size_t wordCount) {
    if (words == nullptr || wordCount == 0 ||
        wordCount > GpuCommandQueue::MaxPushbufferWords)
        return false;
    return addressSpace_.write(gpuAddress, words, wordCount * sizeof(uint32_t));
}

MaxwellGpu::SubmitResult MaxwellGpu::submit(uint64_t gpuAddress,
                                            std::size_t wordCount) {
    const auto result = queue_.submit(gpuAddress, wordCount);
    SubmitResult output{};
    output.success = result.success;
    output.memoryFault = result.memoryFault;
    output.packets = result.commandResult.packets;
    output.methods = result.commandResult.methods;
    output.drawCount = engine_.drawCount();
    output.clearCount = engine_.clearCount();
    output.error = result.error;
    return output;
}

} // namespace nosso
