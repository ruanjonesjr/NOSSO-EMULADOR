#include "Lz4Block.hpp"

#include <limits>
#include <utility>

namespace nosso::fs {
namespace {
bool readLength(const uint8_t* input, size_t inputSize, size_t& cursor,
                size_t base, size_t& length) {
    length = base;
    if (base != 15) return true;
    for (;;) {
        if (cursor >= inputSize) return false;
        const uint8_t value = input[cursor++];
        if (length > std::numeric_limits<size_t>::max() - value) return false;
        length += value;
        if (value != 255) return true;
    }
}
}

bool decodeLz4Block(const uint8_t* input, size_t inputSize,
                    size_t outputSize, std::vector<uint8_t>& output) {
    if ((input == nullptr && inputSize != 0) ||
        outputSize > output.max_size()) return false;

    std::vector<uint8_t> decoded(outputSize);
    size_t in = 0;
    size_t out = 0;

    while (in < inputSize) {
        const uint8_t token = input[in++];
        size_t literalLength = 0;
        if (!readLength(input, inputSize, in, token >> 4, literalLength) ||
            literalLength > inputSize - in || literalLength > outputSize - out) return false;

        for (size_t i = 0; i < literalLength; ++i) decoded[out++] = input[in++];

        // A final literal-only sequence has no match offset.
        if (in == inputSize) {
            if (out != outputSize) return false;
            output = std::move(decoded);
            return true;
        }

        if (inputSize - in < 2) return false;
        const size_t offset = size_t{input[in]} | (size_t{input[in + 1]} << 8);
        in += 2;
        if (offset == 0 || offset > out) return false;

        size_t matchLength = 0;
        if (!readLength(input, inputSize, in, token & 0x0F, matchLength) ||
            matchLength > std::numeric_limits<size_t>::max() - 4) return false;
        matchLength += 4;
        if (matchLength > outputSize - out) return false;

        for (size_t i = 0; i < matchLength; ++i) {
            decoded[out] = decoded[out - offset];
            ++out;
        }
    }

    if (out != outputSize) return false;
    output = std::move(decoded);
    return true;
}

} // namespace nosso::fs
