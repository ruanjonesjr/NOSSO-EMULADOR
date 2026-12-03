#pragma once

#include "Maxwell3DEngine.hpp"

#include <array>
#include <vector>

namespace nosso {

// Converts decoded Maxwell draw-order attributes into a compact host vertex
// stream. This is a geometry bridge, not shader translation: attribute zero
// is forwarded as a four-component position for the Vulkan passthrough path.
class MaxwellDrawPacket final {
public:
    static constexpr std::size_t MaxVertices = 1U << 20U;

    static bool build(const Maxwell3DEngine::DrawCommand& command,
                      Maxwell3DEngine::Primitive& primitive,
                      std::vector<std::array<float, 4>>& positions) noexcept;
};

} // namespace nosso
