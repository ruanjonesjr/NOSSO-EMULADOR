#include "GpuCommandProcessor.hpp"

#include <array>
#include <cstdlib>
#include <iostream>
#include <vector>

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

void testIncrementingAndNonIncrementingMethods() {
    nosso::GpuCommandProcessor gpu;
    std::vector<nosso::GpuCommandProcessor::MethodWrite> writes;
    gpu.setMethodHandler([&](const auto& write) {
        writes.push_back(write);
        return true;
    });
    const std::array<uint32_t, 6> stream{{
        (2U << 16U) | (1U << 13U) | 0x20U, // two incrementing writes
        0x11111111U, 0x22222222U,
        (1U << 29U) | (2U << 16U) | (1U << 13U) | 0x30U,
        0xAAAAU, 0xBBBBU
    }};
    const auto result = gpu.submit(stream.data(), stream.size());
    require(result.success && result.methods == 4, "valid method stream accepted");
    require(gpu.registerValue(1, 0x20) == 0x11111111U, "first register written");
    require(gpu.registerValue(1, 0x21) == 0x22222222U, "incrementing register written");
    require(gpu.registerValue(1, 0x30) == 0xBBBBU, "non-incrementing register overwritten");
    require(writes.size() == 4, "method callback invoked for every write");
}

void testImmediateAndMalformedPackets() {
    nosso::GpuCommandProcessor gpu;
    const uint32_t immediate = (2U << 29U) | (0x123U << 16U) | 0x44U;
    auto result = gpu.submit(&immediate, 1);
    require(result.success && gpu.registerValue(0, 0x44) == 0x123U,
            "immediate packet writes embedded value");

    const std::array<uint32_t, 2> truncated{{(3U << 16U) | 0x10U, 0x1U}};
    result = gpu.submit(truncated.data(), truncated.size());
    require(!result.success && result.error != nullptr, "truncated packet rejected");

    const uint32_t reserved = (3U << 29U);
    result = gpu.submit(&reserved, 1);
    require(!result.success, "reserved packet opcode rejected");
}
}

int main() {
    testIncrementingAndNonIncrementingMethods();
    testImmediateAndMalformedPackets();
    std::cout << "GPU command processor tests passed\n";
    return 0;
}
