#pragma once

#include "Maxwell3DEngine.hpp"

#include <array>
#include <vector>

namespace nosso {

// Converts decoded Maxwell draw-order attributes into a compact host vertex
// stream. This is a limited bridge, not guest shader translation: attribute
// zero becomes position; attributes one, two and three are forwarded as color, normal and texcoord.
class MaxwellDrawPacket final {
public:
    static constexpr std::size_t MaxVertices = 1U << 20U;

    static bool build(const Maxwell3DEngine::DrawCommand& command,
                      Maxwell3DEngine::Primitive& primitive,
                      std::vector<Maxwell3DEngine::RenderVertex>& vertices) noexcept;
};

} // namespace nosso
