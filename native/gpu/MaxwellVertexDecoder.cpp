#include "MaxwellVertexDecoder.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

namespace nosso {
namespace {

struct FormatInfo {
    uint8_t components;
    uint8_t componentBytes;
};

FormatInfo formatInfo(uint32_t format) noexcept {
    switch (format) {
        case 0x01: return {4, 4}; // R32G32B32A32
        case 0x02: return {3, 4}; // R32G32B32
        case 0x03: return {4, 2}; // R16G16B16A16
        case 0x04: return {2, 4}; // R32G32
        case 0x05: return {3, 2}; // R16G16B16
        case 0x0A: return {4, 1}; // R8G8B8A8
        case 0x0F: return {2, 2}; // R16G16
        case 0x12: return {1, 4}; // R32
        case 0x13: return {3, 1}; // R8G8B8
        case 0x18: return {2, 1}; // R8G8
        case 0x1B: return {1, 2}; // R16
        case 0x1D: return {1, 1}; // R8
        case 0x2F: return {4, 1}; // A8B8G8R8 packed bytes
        case 0x30: return {4, 0}; // A2B10G10R10 packed word
        case 0x31: return {3, 0}; // B10G11R11 unsigned-float packed word
        case 0x33: return {4, 1}; // X8B8G8R8 packed bytes
        case 0x32: return {2, 1}; // G8R8
        case 0x34: return {1, 1}; // A8
        default: return {};
    }
}

const Maxwell3DEngine::VertexStream* findStream(
        const Maxwell3DEngine::DrawCommand& command, uint32_t slot) noexcept {
    for (const auto& stream : command.vertexStreams)
        if (stream.slot == slot) return &stream;
    return nullptr;
}

uint32_t readUnsigned(const uint8_t* bytes, uint32_t width) noexcept {
    uint32_t value = 0;
    for (uint32_t i = 0; i < width; ++i)
        value |= static_cast<uint32_t>(bytes[i]) << (i * 8U);
    return value;
}

int64_t signExtend(uint32_t value, uint32_t bits) noexcept {
    const uint64_t mask = bits == 32U ? UINT32_MAX :
        ((uint64_t{1} << bits) - 1U);
    const uint64_t sign = uint64_t{1} << (bits - 1U);
    const uint64_t bounded = static_cast<uint64_t>(value) & mask;
    return (bounded & sign) != 0U
        ? static_cast<int64_t>(bounded) - static_cast<int64_t>(uint64_t{1} << bits)
        : static_cast<int64_t>(bounded);
}

// R11G11B10 uses unsigned 5-bit exponents with 6/6/5 mantissa bits.
bool decodeUnsignedFloat(uint32_t raw, uint32_t mantissaBits,
                         float& output) noexcept {
    constexpr uint32_t exponentMask = 0x1FU;
    constexpr int exponentBias = 15;
    const uint32_t mantissaMask = (1U << mantissaBits) - 1U;
    const uint32_t mantissa = raw & mantissaMask;
    const uint32_t exponent = (raw >> mantissaBits) & exponentMask;
    if (exponent == exponentMask) {
        if (mantissa != 0U) return false; // NaN is not safe for the render path.
        return false; // Infinity is rejected as non-finite vertex input.
    }
    if (exponent == 0U) {
        output = std::ldexp(static_cast<float>(mantissa),
                            1 - exponentBias - static_cast<int>(mantissaBits));
    } else {
        const float significand = 1.0f +
            static_cast<float>(mantissa) / static_cast<float>(1U << mantissaBits);
        output = std::ldexp(significand,
                            static_cast<int>(exponent) - exponentBias);
    }
    return std::isfinite(output);
}

bool decodeHalfFloat(uint16_t raw, float& output) noexcept {
    const bool negative = (raw & 0x8000U) != 0U;
    const uint32_t exponent = (raw >> 10U) & 0x1FU;
    const uint32_t mantissa = raw & 0x03FFU;
    if (exponent == 0x1FU) return false; // Reject NaN and infinity.
    float value = exponent == 0U
        ? std::ldexp(static_cast<float>(mantissa), -24)
        : std::ldexp(1.0f + static_cast<float>(mantissa) / 1024.0f,
                     static_cast<int>(exponent) - 15);
    output = negative ? -value : value;
    return std::isfinite(output);
}

bool decodeComponent(const uint8_t* bytes, uint32_t width,
                     uint32_t numericalType, float& output) noexcept {
    const uint32_t bits = width * 8U;
    const uint32_t raw = readUnsigned(bytes, width);
    if (numericalType == 7U) {
        if (width == 2U) return decodeHalfFloat(static_cast<uint16_t>(raw), output);
        if (width != 4U) return false;
        std::memcpy(&output, &raw, sizeof(output));
        return std::isfinite(output);
    }

    if (numericalType == 1U) { // SNORM
        const int64_t signedValue = signExtend(raw, bits);
        const int64_t maximum = (int64_t{1} << (bits - 1U)) - 1;
        output = std::max(-1.0f, static_cast<float>(
            static_cast<double>(signedValue) / static_cast<double>(maximum)));
        return true;
    }
    if (numericalType == 2U) { // UNORM
        const uint32_t maximum = bits == 32U ? UINT32_MAX :
            ((1U << bits) - 1U);
        output = static_cast<float>(static_cast<double>(raw) /
                                   static_cast<double>(maximum));
        return true;
    }
    if (numericalType == 3U || numericalType == 6U) { // SINT / SSCALED
        output = static_cast<float>(signExtend(raw, bits));
        return true;
    }
    if (numericalType == 4U || numericalType == 5U) { // UINT / USCALED
        output = static_cast<float>(raw);
        return true;
    }
    return false;
}

} // namespace

bool MaxwellVertexDecoder::decode(
        const Maxwell3DEngine::DrawCommand& command,
        std::vector<std::array<float, 4>>& output) noexcept {
    output.clear();
    if (command.vertexAttributes.empty() || command.assembledIndices.empty())
        return true;
    if (command.assembledIndices.size() >
        std::numeric_limits<std::size_t>::max() / 32U)
        return false;

    try {
        output.resize(command.assembledIndices.size() * 32U);
    } catch (...) {
        output.clear();
        return false;
    }
    for (auto& value : output)
        value = {{0.0f, 0.0f, 0.0f, 1.0f}};

    for (const auto& attribute : command.vertexAttributes) {
        if (!attribute.active) continue;
        const FormatInfo format = formatInfo(attribute.format);
        const bool packed1010102 = attribute.format == 0x30U;
        const bool packed111110 = attribute.format == 0x31U;
        if (format.components == 0U ||
            ((!packed1010102 && !packed111110) && format.componentBytes == 0U) ||
            attribute.index >= 32U ||
            attribute.byteSize != ((packed1010102 || packed111110) ? 4U :
                static_cast<uint32_t>(format.components) * format.componentBytes)) {
            output.clear();
            return false;
        }
        if (attribute.numericalType == 7U &&
            (!packed111110 && (packed1010102 ||
             (format.componentBytes != 2U && format.componentBytes != 4U)))) {
            output.clear();
            return false;
        }
        if (packed111110 && attribute.numericalType != 7U) {
            output.clear();
            return false;
        }
        if (attribute.numericalType < 1U || attribute.numericalType > 7U) {
            output.clear();
            return false;
        }

        const auto* stream = findStream(command, attribute.stream);
        if (!stream || stream->stride == 0U ||
            static_cast<uint64_t>(attribute.offset) + attribute.byteSize >
                stream->stride) {
            output.clear();
            return false;
        }

        for (std::size_t vertex = 0;
             vertex < command.assembledIndices.size(); ++vertex) {
            const uint32_t index = command.assembledIndices[vertex];
            if (index < stream->firstVertex) {
                output.clear();
                return false;
            }
            const uint64_t relative =
                static_cast<uint64_t>(index - stream->firstVertex);
            if (relative > std::numeric_limits<uint64_t>::max() /
                               stream->stride) {
                output.clear();
                return false;
            }
            const uint64_t offset =
                relative * stream->stride + attribute.offset;
            if (offset > stream->data.size() ||
                attribute.byteSize >
                    stream->data.size() - static_cast<std::size_t>(offset)) {
                output.clear();
                return false;
            }

            auto& destination =
                output[vertex * 32U + attribute.index];
            const uint8_t* input =
                stream->data.data() + static_cast<std::size_t>(offset);
            if (packed111110) {
                const uint32_t packed = readUnsigned(input, 4U);
                const uint32_t widths[3] = {11U, 11U, 10U};
                const uint32_t shifts[3] = {0U, 11U, 22U};
                const uint32_t mantissas[3] = {6U, 6U, 5U};
                for (uint32_t component = 0; component < 3U; ++component) {
                    const uint32_t raw = (packed >> shifts[component]) &
                        ((1U << widths[component]) - 1U);
                    if (!decodeUnsignedFloat(raw, mantissas[component],
                                             destination[component])) {
                        output.clear();
                        return false;
                    }
                }
            } else if (packed1010102) {
                const uint32_t packed = readUnsigned(input, 4U);
                const uint32_t widths[4] = {10U, 10U, 10U, 2U};
                const uint32_t shifts[4] = {0U, 10U, 20U, 30U};
                for (uint32_t component = 0; component < 4U; ++component) {
                    const uint32_t width = widths[component];
                    const uint32_t raw = (packed >> shifts[component]) &
                        ((1U << width) - 1U);
                    if (attribute.numericalType == 1U) {
                        const int64_t signedValue = signExtend(raw, width);
                        const int64_t maximum = (int64_t{1} << (width - 1U)) - 1;
                        destination[component] = std::max(-1.0f,
                            static_cast<float>(static_cast<double>(signedValue) /
                                               static_cast<double>(maximum)));
                    } else if (attribute.numericalType == 2U) {
                        destination[component] = static_cast<float>(
                            static_cast<double>(raw) /
                            static_cast<double>((1U << width) - 1U));
                    } else if (attribute.numericalType == 3U ||
                               attribute.numericalType == 6U) {
                        destination[component] =
                            static_cast<float>(signExtend(raw, width));
                    } else if (attribute.numericalType == 4U ||
                               attribute.numericalType == 5U) {
                        destination[component] = static_cast<float>(raw);
                    } else {
                        output.clear();
                        return false;
                    }
                }
            } else {
                for (uint32_t component = 0;
                     component < format.components; ++component) {
                    if (!decodeComponent(input + component * format.componentBytes,
                                         format.componentBytes,
                                         attribute.numericalType,
                                         destination[component])) {
                        output.clear();
                        return false;
                    }
                }
            }
            if (attribute.swapRedBlue && format.components >= 3U)
                std::swap(destination[0], destination[2]);
        }
    }
    return true;
}

} // namespace nosso
