#include "MaxwellSoftwareRasterizer.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace nosso {
namespace {
constexpr uint32_t MaxDimension = 4096U;
constexpr float Epsilon = 1.0e-7f;

float clamp01(float value) noexcept {
    return std::max(0.0f, std::min(1.0f, value));
}

uint32_t packColor(const float* color) noexcept {
    const auto channel = [](float value) {
        return static_cast<uint32_t>(clamp01(value) * 255.0f + 0.5f);
    };
    return channel(color[0]) | (channel(color[1]) << 8U) |
           (channel(color[2]) << 16U) | (channel(color[3]) << 24U);
}

float edge(float ax, float ay, float bx, float by,
           float px, float py) noexcept {
    return (px - ax) * (by - ay) - (py - ay) * (bx - ax);
}
} // namespace

bool MaxwellSoftwareRasterizer::resize(uint32_t width, uint32_t height) noexcept {
    if (width == 0 || height == 0 || width > MaxDimension ||
        height > MaxDimension ||
        static_cast<uint64_t>(width) * height >
            static_cast<uint64_t>(std::numeric_limits<std::size_t>::max() /
                                  sizeof(uint32_t)))
        return false;
    try {
        std::vector<uint32_t> newColor(static_cast<std::size_t>(width) * height,
                                       0xFF000000U);
        std::vector<float> newDepth(static_cast<std::size_t>(width) * height, 1.0f);
        width_ = width;
        height_ = height;
        color_.swap(newColor);
        depth_.swap(newDepth);
        statistics_ = {};
        return true;
    } catch (...) {
        return false;
    }
}

void MaxwellSoftwareRasterizer::reset() noexcept {
    width_ = height_ = 0;
    color_.clear();
    depth_.clear();
    statistics_ = {};
}

void MaxwellSoftwareRasterizer::clear(uint32_t rgba, float depth) noexcept {
    std::fill(color_.begin(), color_.end(), rgba);
    std::fill(depth_.begin(), depth_.end(), clamp01(depth));
}

bool MaxwellSoftwareRasterizer::transform(
        const Maxwell3DEngine::RenderVertex& input,
        const Maxwell3DEngine::Viewport& viewport,
        ScreenVertex& output) const noexcept {
    const float w = input.position[3];
    if (!std::isfinite(w) || std::fabs(w) <= Epsilon) return false;
    const float invW = 1.0f / w;
    const float nx = input.position[0] * invW;
    const float ny = input.position[1] * invW;
    const float nz = input.position[2] * invW;
    if (!std::isfinite(nx) || !std::isfinite(ny) || !std::isfinite(nz))
        return false;

    const float vx = viewport.valid ? viewport.x : 0.0f;
    const float vy = viewport.valid ? viewport.y : 0.0f;
    const float vw = viewport.valid && viewport.width > 0
        ? viewport.width : static_cast<float>(width_);
    const float vh = viewport.valid && viewport.height > 0
        ? viewport.height : static_cast<float>(height_);
    const float minDepth = viewport.valid ? viewport.minDepth : 0.0f;
    const float maxDepth = viewport.valid ? viewport.maxDepth : 1.0f;

    output.x = vx + (nx * 0.5f + 0.5f) * vw;
    output.y = vy + (1.0f - (ny * 0.5f + 0.5f)) * vh;
    output.z = clamp01(minDepth + nz * (maxDepth - minDepth));
    for (unsigned i = 0; i < 4; ++i) {
        output.color[i] = std::isfinite(input.color[i])
            ? clamp01(input.color[i]) : 1.0f;
    }
    return true;
}

bool MaxwellSoftwareRasterizer::insideScissor(
        int32_t x, int32_t y,
        const Maxwell3DEngine::Scissor& scissor) const noexcept {
    if (!scissor.enabled || !scissor.valid) return true;
    const int64_t right = static_cast<int64_t>(scissor.x) + scissor.width;
    const int64_t bottom = static_cast<int64_t>(scissor.y) + scissor.height;
    return x >= scissor.x && y >= scissor.y &&
           static_cast<int64_t>(x) < right &&
           static_cast<int64_t>(y) < bottom;
}

bool MaxwellSoftwareRasterizer::depthPass(
        float incoming, float stored,
        const Maxwell3DEngine::DepthState& state) const noexcept {
    if (!state.testEnabled) return true;
    switch (state.compare) {
        case Maxwell3DEngine::CompareOp::Never: return false;
        case Maxwell3DEngine::CompareOp::Less: return incoming < stored;
        case Maxwell3DEngine::CompareOp::Equal: return incoming == stored;
        case Maxwell3DEngine::CompareOp::LessOrEqual: return incoming <= stored;
        case Maxwell3DEngine::CompareOp::Greater: return incoming > stored;
        case Maxwell3DEngine::CompareOp::NotEqual: return incoming != stored;
        case Maxwell3DEngine::CompareOp::GreaterOrEqual: return incoming >= stored;
        case Maxwell3DEngine::CompareOp::Always: return true;
    }
    return false;
}

void MaxwellSoftwareRasterizer::writeFragment(
        int32_t x, int32_t y, float z, const float* rgba,
        const Maxwell3DEngine::DrawCommand& command) noexcept {
    if (x < 0 || y < 0 || x >= static_cast<int32_t>(width_) ||
        y >= static_cast<int32_t>(height_) || !insideScissor(x, y, command.scissor))
        return;
    const std::size_t index = static_cast<std::size_t>(y) * width_ +
                              static_cast<uint32_t>(x);
    ++statistics_.fragmentsTested;
    if (!depthPass(z, depth_[index], command.depth)) return;
    color_[index] = packColor(rgba);
    if (command.depth.writeEnabled) depth_[index] = z;
    ++statistics_.fragmentsWritten;
}

void MaxwellSoftwareRasterizer::drawPoint(
        const ScreenVertex& v,
        const Maxwell3DEngine::DrawCommand& command) noexcept {
    ++statistics_.points;
    writeFragment(static_cast<int32_t>(std::floor(v.x)),
                  static_cast<int32_t>(std::floor(v.y)), v.z, v.color, command);
}

void MaxwellSoftwareRasterizer::drawLine(
        const ScreenVertex& a, const ScreenVertex& b,
        const Maxwell3DEngine::DrawCommand& command) noexcept {
    ++statistics_.lines;
    const float dx = b.x - a.x, dy = b.y - a.y;
    const int steps = static_cast<int>(std::ceil(std::max(std::fabs(dx), std::fabs(dy))));
    if (steps <= 0) {
        drawPoint(a, command);
        return;
    }
    for (int i = 0; i <= steps; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(steps);
        float color[4]{};
        for (unsigned c = 0; c < 4; ++c)
            color[c] = a.color[c] + (b.color[c] - a.color[c]) * t;
        writeFragment(static_cast<int32_t>(std::floor(a.x + dx * t)),
                      static_cast<int32_t>(std::floor(a.y + dy * t)),
                      a.z + (b.z - a.z) * t, color, command);
    }
}

void MaxwellSoftwareRasterizer::drawTriangle(
        const ScreenVertex& a, const ScreenVertex& b, const ScreenVertex& c,
        const Maxwell3DEngine::DrawCommand& command) noexcept {
    ++statistics_.triangles;
    const float area = edge(a.x, a.y, b.x, b.y, c.x, c.y);
    if (!std::isfinite(area) || std::fabs(area) <= Epsilon) return;

    const int32_t minX = std::max(0, static_cast<int32_t>(std::floor(
        std::min({a.x, b.x, c.x}))));
    const int32_t minY = std::max(0, static_cast<int32_t>(std::floor(
        std::min({a.y, b.y, c.y}))));
    const int32_t maxX = std::min(static_cast<int32_t>(width_) - 1,
        static_cast<int32_t>(std::ceil(std::max({a.x, b.x, c.x}))));
    const int32_t maxY = std::min(static_cast<int32_t>(height_) - 1,
        static_cast<int32_t>(std::ceil(std::max({a.y, b.y, c.y}))));
    if (minX > maxX || minY > maxY) return;

    const float invArea = 1.0f / area;
    for (int32_t y = minY; y <= maxY; ++y) {
        for (int32_t x = minX; x <= maxX; ++x) {
            const float px = static_cast<float>(x) + 0.5f;
            const float py = static_cast<float>(y) + 0.5f;
            const float wa = edge(b.x, b.y, c.x, c.y, px, py) * invArea;
            const float wb = edge(c.x, c.y, a.x, a.y, px, py) * invArea;
            const float wc = 1.0f - wa - wb;
            if (wa < -Epsilon || wb < -Epsilon || wc < -Epsilon) continue;
            float color[4]{};
            for (unsigned channel = 0; channel < 4; ++channel)
                color[channel] = wa * a.color[channel] +
                                 wb * b.color[channel] + wc * c.color[channel];
            const float z = clamp01(wa * a.z + wb * b.z + wc * c.z);
            writeFragment(x, y, z, color, command);
        }
    }
}

bool MaxwellSoftwareRasterizer::draw(
        const Maxwell3DEngine::DrawCommand& command) noexcept {
    ++statistics_.submitted;
    if (width_ == 0 || height_ == 0 || !command.renderPacketValid ||
        command.renderVertices.empty()) {
        ++statistics_.rejected;
        return false;
    }

    std::vector<ScreenVertex> vertices;
    try {
        vertices.resize(command.renderVertices.size());
    } catch (...) {
        ++statistics_.rejected;
        return false;
    }
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        if (!transform(command.renderVertices[i], command.viewport, vertices[i])) {
            ++statistics_.rejected;
            return false;
        }
    }

    switch (command.renderPrimitive) {
        case Maxwell3DEngine::Primitive::Points:
            for (const auto& vertex : vertices) drawPoint(vertex, command);
            return true;
        case Maxwell3DEngine::Primitive::Lines:
            if ((vertices.size() & 1U) != 0U) break;
            for (std::size_t i = 0; i < vertices.size(); i += 2U)
                drawLine(vertices[i], vertices[i + 1U], command);
            return true;
        case Maxwell3DEngine::Primitive::Triangles:
            if (vertices.size() % 3U != 0U) break;
            for (std::size_t i = 0; i < vertices.size(); i += 3U)
                drawTriangle(vertices[i], vertices[i + 1U], vertices[i + 2U], command);
            return true;
        default:
            break;
    }
    ++statistics_.rejected;
    return false;
}

} // namespace nosso
