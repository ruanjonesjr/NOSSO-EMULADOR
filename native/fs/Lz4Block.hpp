#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace nosso::fs {

// Decodes one raw LZ4 block. The caller supplies the exact expected output size.
bool decodeLz4Block(const uint8_t* input, size_t inputSize,
                    size_t outputSize, std::vector<uint8_t>& output);

} // namespace nosso::fs
