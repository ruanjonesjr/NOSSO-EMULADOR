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

constexpr uint32_t packet(uint32_t opcode, uint32_t count,
                          uint32_t subchannel, uint32_t method) {
    return (opcode << 29U) | (count << 16U) |
           (subchannel << 13U) | method;
}

void testIncrementingAndNonIncrementingMethods() {
    nosso::GpuCommandProcessor gpu;
    std::vector<nosso::GpuCommandProcessor::MethodWrite> writes;
    gpu.setMethodHandler([&](const auto& write) {
        writes.push_back(write);
        return true;
    });
    const std::array<uint32_t, 6> stream{{
        packet(1, 2, 1, 0x20), // INC_METHOD
        0x11111111U, 0x22222222U,
        packet(3, 2, 1, 0x30), // NON_INC_METHOD
        0xAAAAU, 0xBBBBU
    }};
    const auto result = gpu.submit(stream.data(), stream.size());
    require(result.success && result.methods == 4, "valid FIFO_DMA method stream accepted");
    require(gpu.registerValue(1, 0x20) == 0x11111111U, "first register written");
    require(gpu.registerValue(1, 0x21) == 0x22222222U, "incrementing register written");
    require(gpu.registerValue(1, 0x30) == 0xBBBBU, "non-incrementing register overwritten");
    require(writes.size() == 4, "method callback invoked for every write");
}

void testImmediateOneIncrementAndControlPackets() {
    nosso::GpuCommandProcessor gpu;
    const uint32_t immediate = packet(4, 0x123, 0, 0x44);
    auto result = gpu.submit(&immediate, 1);
    require(result.success && gpu.registerValue(0, 0x44) == 0x123U,
            "IMMD_DATA_METHOD writes embedded value");

    const std::array<uint32_t, 4> oneIncrement{{
        packet(5, 3, 2, 0x40), 0x10U, 0x20U, 0x30U
    }};
    result = gpu.submit(oneIncrement.data(), oneIncrement.size());
    require(result.success && result.methods == 3, "ONE_INC packet accepted");
    require(gpu.registerValue(2, 0x40) == 0x10U, "ONE_INC first value uses base method");
    require(gpu.registerValue(2, 0x41) == 0x30U, "ONE_INC advances once for remaining values");

    const uint32_t nop = 0;
    result = gpu.submit(&nop, 1);
    require(result.success, "zero FIFO_DMA NOP accepted");

    const uint32_t endSegment = packet(7, 0, 0, 0);
    result = gpu.submit(&endSegment, 1);
    require(result.success, "END_PB_SEGMENT accepted");
}


void testSubchannelObjectBinding() {
    nosso::GpuCommandProcessor gpu;
    std::vector<nosso::GpuCommandProcessor::MethodWrite> writes;
    gpu.setMethodHandler([&](const auto& write) {
        writes.push_back(write);
        return true;
    });
    const std::array<uint32_t, 4> stream{{
        packet(1, 1, 3, 0), 0xB197U, // SET_OBJECT: bind Maxwell 3D class
        packet(1, 1, 3, 0x20), 0x12345678U
    }};
    const auto result = gpu.submit(stream.data(), stream.size());
    require(result.success && writes.size() == 2, "object binding stream accepted");
    require(gpu.boundClass(3) == 0xB197U, "SET_OBJECT binds class to subchannel");
    require(writes[0].classId == 0xB197U, "SET_OBJECT callback receives new class");
    require(writes[1].classId == 0xB197U, "engine method callback receives bound class");
    gpu.reset();
    require(gpu.boundClass(3) == 0, "reset clears subchannel object bindings");
}

void testMalformedPacketsAndUnsupportedControls() {
    nosso::GpuCommandProcessor gpu;
    const std::array<uint32_t, 2> truncated{{
        packet(1, 3, 0, 0x10), 0x1U
    }};
    auto result = gpu.submit(truncated.data(), truncated.size());
    require(!result.success && result.error != nullptr, "truncated packet rejected");

    const uint32_t reserved = packet(2, 0, 0, 0);
    result = gpu.submit(&reserved, 1);
    require(!result.success, "reserved FIFO_DMA opcode rejected");

    const uint32_t unsupportedControl = packet(0, 0, 0, 1);
    result = gpu.submit(&unsupportedControl, 1);
    require(!result.success, "unimplemented subdevice-mask control rejected");
}
}

int main() {
    testIncrementingAndNonIncrementingMethods();
    testImmediateOneIncrementAndControlPackets();
    testSubchannelObjectBinding();
    testMalformedPacketsAndUnsupportedControls();
    std::cout << "GPU FIFO_DMA command processor tests passed\n";
    return 0;
}
