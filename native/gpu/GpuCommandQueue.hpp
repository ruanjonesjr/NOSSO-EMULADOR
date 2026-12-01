#pragma once

#include "GpuAddressSpace.hpp"
#include "GpuCommandProcessor.hpp"

#include <cstddef>
#include <cstdint>

namespace nosso {

// Executes a bounded pushbuffer fetched from GPU virtual memory.
class GpuCommandQueue final {
public:
    static constexpr std::size_t MaxPushbufferWords = 1U << 20U;

    struct QueueResult {
        bool success{false};
        bool memoryFault{false};
        GpuCommandProcessor::SubmitResult commandResult{};
        const char* error{nullptr};
    };

    GpuCommandQueue(GpuAddressSpace& addressSpace,
                    GpuCommandProcessor& commandProcessor) noexcept;

    QueueResult submit(uint64_t gpuAddress, std::size_t wordCount);

private:
    GpuAddressSpace& addressSpace_;
    GpuCommandProcessor& commandProcessor_;
};

} // namespace nosso
