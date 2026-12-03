#include "MaxwellVertexDecoder.hpp"
#include <algorithm>
#include <cstring>
#include <limits>
namespace nosso {
namespace {
uint32_t componentCount(uint32_t format) noexcept {
    switch (format) {
        case 0x01: return 4; // R32G32B32A32
        case 0x02: return 3; // R32G32B32
        case 0x04: return 2; // R32G32
        case 0x12: return 1; // R32
        default: return 0;
    }
}
const Maxwell3DEngine::VertexStream* findStream(
        const Maxwell3DEngine::DrawCommand& command, uint32_t slot) noexcept {
    for (const auto& stream : command.vertexStreams)
        if (stream.slot == slot) return &stream;
    return nullptr;
}
}
bool MaxwellVertexDecoder::decode(
        const Maxwell3DEngine::DrawCommand& command,
        std::vector<std::array<float, 4>>& output) noexcept {
    output.clear();
    if (command.vertexAttributes.empty() || command.assembledIndices.empty()) return true;
    if (command.assembledIndices.size() > std::numeric_limits<std::size_t>::max() / 32U)
        return false;
    try { output.resize(command.assembledIndices.size() * 32U); }
    catch (...) { output.clear(); return false; }
    for (auto& value : output) value = {{0.0f, 0.0f, 0.0f, 1.0f}};
    for (const auto& attribute : command.vertexAttributes) {
        if (!attribute.active) continue;
        const uint32_t components = componentCount(attribute.format);
        // Maxwell numerical type 7 denotes 32-bit floating-point attributes.
        if (attribute.numericalType != 7U || components == 0U ||
            attribute.byteSize != components * sizeof(float) || attribute.index >= 32U) {
            output.clear(); return false;
        }
        const auto* stream = findStream(command, attribute.stream);
        if (!stream || stream->stride == 0U ||
            static_cast<uint64_t>(attribute.offset) + attribute.byteSize > stream->stride) {
            output.clear(); return false;
        }
        for (std::size_t vertex = 0; vertex < command.assembledIndices.size(); ++vertex) {
            const uint32_t index = command.assembledIndices[vertex];
            if (index < stream->firstVertex) { output.clear(); return false; }
            const uint64_t relative = static_cast<uint64_t>(index - stream->firstVertex);
            if (relative > std::numeric_limits<uint64_t>::max() / stream->stride) {
                output.clear(); return false;
            }
            const uint64_t offset = relative * stream->stride + attribute.offset;
            if (offset > stream->data.size() ||
                attribute.byteSize > stream->data.size() - static_cast<std::size_t>(offset)) {
                output.clear(); return false;
            }
            auto& dst = output[vertex * 32U + attribute.index];
            for (uint32_t c = 0; c < components; ++c)
                std::memcpy(&dst[c], stream->data.data() + offset + c * sizeof(float), sizeof(float));
            if (attribute.swapRedBlue) std::swap(dst[0], dst[2]);
        }
    }
    return true;
}
} // namespace nosso
