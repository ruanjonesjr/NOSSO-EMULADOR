#pragma once

#include "Maxwell3DEngine.hpp"

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

namespace nosso {

// Thread-safe bridge between guest GPU submission and the Android frame loop.
// Each draw keeps its own dynamic state and vertex range until the frame consumes it.
class MaxwellFrameQueue final {
public:
    struct Draw {
        std::vector<Maxwell3DEngine::RenderVertex> vertices;
        Maxwell3DEngine::Viewport viewport{};
        Maxwell3DEngine::Scissor scissor{};
        Maxwell3DEngine::Primitive primitive{Maxwell3DEngine::Primitive::Triangles};
        Maxwell3DEngine::DepthState depth{};
    };

    struct Frame {
        std::vector<Draw> draws;
        std::size_t vertexCount{0};
    };

    struct Statistics {
        uint64_t acceptedDraws{0};
        uint64_t droppedDraws{0};
        std::size_t queuedVertices{0};
        std::size_t queuedDraws{0};
    };

    explicit MaxwellFrameQueue(std::size_t maxVertices) noexcept;
    bool enqueue(const Maxwell3DEngine::DrawCommand& command) noexcept;
    Frame takeFrame() noexcept;
    Statistics statistics() const noexcept;
    void reset() noexcept;

private:
    static bool validPrimitive(Maxwell3DEngine::Primitive primitive,
                               std::size_t count) noexcept;

    const std::size_t maxVertices_;
    mutable std::mutex mutex_;
    std::vector<Draw> draws_;
    std::size_t queuedVertices_{0};
    uint64_t acceptedDraws_{0};
    uint64_t droppedDraws_{0};
};

} // namespace nosso
