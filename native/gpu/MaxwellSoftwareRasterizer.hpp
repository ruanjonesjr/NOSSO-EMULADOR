#pragma once

#include "Maxwell3DEngine.hpp"

#include <cstdint>
#include <vector>

namespace nosso {

// Deterministic CPU reference rasterizer for validating Maxwell draw packets.
// Pixels are packed as 0xAABBGGRR. This is not a replacement for guest shaders.
class MaxwellSoftwareRasterizer final {
public:
    struct Statistics {
        uint64_t submitted{0};
        uint64_t triangles{0};
        uint64_t lines{0};
        uint64_t points{0};
        uint64_t fragmentsTested{0};
        uint64_t fragmentsWritten{0};
        uint64_t rejected{0};
    };

    bool resize(uint32_t width, uint32_t height) noexcept;
    void reset() noexcept;
    void clear(uint32_t rgba = 0xFF000000U, float depth = 1.0f) noexcept;
    bool draw(const Maxwell3DEngine::DrawCommand& command) noexcept;

    uint32_t width() const noexcept { return width_; }
    uint32_t height() const noexcept { return height_; }
    const std::vector<uint32_t>& color() const noexcept { return color_; }
    const std::vector<float>& depth() const noexcept { return depth_; }
    const Statistics& statistics() const noexcept { return statistics_; }

private:
    struct ScreenVertex {
        float x{0}, y{0}, z{1};
        float color[4]{1, 1, 1, 1};
    };

    bool transform(const Maxwell3DEngine::RenderVertex& input,
                   const Maxwell3DEngine::Viewport& viewport,
                   ScreenVertex& output) const noexcept;
    bool insideScissor(int32_t x, int32_t y,
                       const Maxwell3DEngine::Scissor& scissor) const noexcept;
    bool depthPass(float incoming, float stored,
                   const Maxwell3DEngine::DepthState& state) const noexcept;
    void writeFragment(int32_t x, int32_t y, float z,
                       const float* color,
                       const Maxwell3DEngine::DrawCommand& command) noexcept;
    void drawPoint(const ScreenVertex& vertex,
                   const Maxwell3DEngine::DrawCommand& command) noexcept;
    void drawLine(const ScreenVertex& a, const ScreenVertex& b,
                  const Maxwell3DEngine::DrawCommand& command) noexcept;
    void drawTriangle(const ScreenVertex& a, const ScreenVertex& b,
                      const ScreenVertex& c,
                      const Maxwell3DEngine::DrawCommand& command) noexcept;

    uint32_t width_{0};
    uint32_t height_{0};
    std::vector<uint32_t> color_{};
    std::vector<float> depth_{};
    Statistics statistics_{};
};

} // namespace nosso
