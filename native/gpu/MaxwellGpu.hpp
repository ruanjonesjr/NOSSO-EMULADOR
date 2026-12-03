#pragma once

#include "GpuAddressSpace.hpp"
#include "GpuCommandQueue.hpp"
#include "Maxwell3DEngine.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace nosso {

// Connects FIFO_DMA pushbuffers, subchannel object binding and Maxwell 3D.
class MaxwellGpu final {
public:
    struct SubmitResult {
        bool success{false};
        bool memoryFault{false};
        std::size_t packets{0};
        std::size_t methods{0};
        uint64_t drawCount{0};
        uint64_t clearCount{0};
        const char* error{nullptr};
    };

    MaxwellGpu() noexcept;
    using DrawHandler = Maxwell3DEngine::DrawHandler;
    using ClearHandler = Maxwell3DEngine::ClearHandler;

    void reset() noexcept;
    void setDrawHandler(DrawHandler handler);
    void setClearHandler(ClearHandler handler);

    bool mapPushbuffer(uint64_t gpuAddress, std::size_t byteSize);
    bool writePushbuffer(uint64_t gpuAddress, const uint32_t* words,
                         std::size_t wordCount);
    SubmitResult submit(uint64_t gpuAddress, std::size_t wordCount);

    // Reads a contiguous vertex range from GPU virtual memory.
    bool readVertexBuffer(uint64_t gpuAddress, uint32_t firstVertex,
                          uint32_t vertexCount, uint32_t stride,
                          std::vector<uint8_t>& output) const;
    bool bindVertexBuffer(uint32_t slot, uint64_t gpuAddress,
                          uint32_t stride) noexcept;
    void unbindVertexBuffer(uint32_t slot) noexcept;

    const Maxwell3DEngine& engine() const noexcept { return engine_; }
    const GpuCommandProcessor& processor() const noexcept { return processor_; }
    const GpuAddressSpace& addressSpace() const noexcept { return addressSpace_; }

private:
    struct VertexBufferBinding {
        uint64_t address{0};
        uint32_t stride{0};
        bool valid{false};
    };
    std::array<VertexBufferBinding, 16> vertexBuffers_{};
    GpuAddressSpace addressSpace_;
    GpuCommandProcessor processor_;
    GpuCommandQueue queue_;
    Maxwell3DEngine engine_;
    DrawHandler drawHandler_{};
};

} // namespace nosso
