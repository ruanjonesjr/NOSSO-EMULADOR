#include "MaxwellDrawPacket.hpp"

#include <limits>

namespace nosso {

bool MaxwellDrawPacket::build(
        const Maxwell3DEngine::DrawCommand& command,
        Maxwell3DEngine::Primitive& primitive,
        std::vector<std::array<float, 4>>& positions) noexcept {
    positions.clear();
    if (command.vertexFetchFault || command.vertexDecodeFault ||
        command.assembledIndices.empty() ||
        command.assembledIndices.size() > MaxVertices)
        return false;

    bool hasPosition = false;
    for (const auto& attribute : command.vertexAttributes) {
        if (attribute.active && attribute.index == 0U) {
            hasPosition = true;
            break;
        }
    }
    if (!hasPosition) return false;

    const auto count = command.assembledIndices.size();
    if (count > std::numeric_limits<std::size_t>::max() / 32U ||
        command.decodedVertexAttributes.size() != count * 32U)
        return false;

    switch (command.assembledPrimitive) {
        case Maxwell3DEngine::Primitive::Points:
            break;
        case Maxwell3DEngine::Primitive::Lines:
            if ((count % 2U) != 0U) return false;
            break;
        case Maxwell3DEngine::Primitive::Triangles:
            if ((count % 3U) != 0U) return false;
            break;
        default:
            return false;
    }

    try {
        positions.reserve(count);
        for (std::size_t vertex = 0; vertex < count; ++vertex)
            positions.push_back(command.decodedVertexAttributes[vertex * 32U]);
    } catch (...) {
        positions.clear();
        return false;
    }

    primitive = command.assembledPrimitive;
    return !positions.empty();
}

} // namespace nosso
