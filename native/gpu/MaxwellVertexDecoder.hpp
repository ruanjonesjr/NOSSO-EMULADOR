#pragma once
#include "Maxwell3DEngine.hpp"
#include <array>
#include <vector>
namespace nosso {
class MaxwellVertexDecoder final {
public:
    // Output layout: emitted vertex order, 32 attribute slots, four float components.
    static bool decode(const Maxwell3DEngine::DrawCommand& command,
                       std::vector<std::array<float, 4>>& output) noexcept;
};
} // namespace nosso
