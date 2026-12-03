#include "MaxwellGpu.hpp"

#include <array>
#include <cstdlib>
#include <iostream>

namespace {
void require(bool ok, const char* message) {
    if (!ok) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}
constexpr uint32_t packet(uint32_t opcode, uint32_t count,
                          uint32_t subchannel, uint32_t method) {
    return (opcode << 29U) | (count << 16U) |
           (subchannel << 13U) | method;
}
void testPushbufferToMaxwellDraw() {
    nosso::MaxwellGpu gpu;
    constexpr uint64_t address = 0x10000;
    require(gpu.mapPushbuffer(address, 0x1000), "pushbuffer mapping created");
    nosso::Maxwell3DEngine::DrawCommand captured{};
    gpu.setDrawHandler([&](const auto& command) { captured = command; });
    const uint32_t draw = (4U << 28U) | (36U << 16U) | 5U;
    const std::array<uint32_t, 4> words{{
        packet(1, 1, 2, 0), nosso::Maxwell3DEngine::ClassMaxwellB,
        packet(1, 1, 2, 0x1214 / 4), draw
    }};
    require(gpu.writePushbuffer(address, words.data(), words.size()),
            "pushbuffer data written to GPU address space");
    const auto result = gpu.submit(address, words.size());
    require(result.success && result.packets == 2 && result.methods == 2,
            "FIFO queue submits object bind and draw methods");
    require(result.drawCount == 1, "Maxwell draw reached engine through queue");
    require(captured.primitive == nosso::Maxwell3DEngine::Primitive::Triangles &&
            captured.firstVertex == 5 && captured.vertexCount == 36,
            "decoded draw event forwarded through integrated GPU runtime");
    require(gpu.processor().boundClass(2) == nosso::Maxwell3DEngine::ClassMaxwellB,
            "subchannel binding retained by integrated processor");
}
void testInvalidGpuAddressAndReset() {
    nosso::MaxwellGpu gpu;
    const auto fault = gpu.submit(0xDEAD0000, 4);
    require(!fault.success && fault.memoryFault, "unmapped GPU pushbuffer faults safely");
    constexpr uint64_t address = 0x20000;
    require(gpu.mapPushbuffer(address, 0x1000), "second pushbuffer mapping created");
    const uint32_t nop = 0;
    require(gpu.writePushbuffer(address, &nop, 1), "NOP pushbuffer written");
    require(gpu.submit(address, 1).success, "mapped NOP submitted");
    gpu.reset();
    require(gpu.addressSpace().mappedBytes() == 0, "reset releases GPU mappings");
    require(gpu.engine().drawCount() == 0, "reset clears Maxwell engine state");
}
}
int main() {
    testPushbufferToMaxwellDraw();
    testInvalidGpuAddressAndReset();
    std::cout << "Integrated Maxwell GPU tests passed\n";
    return 0;
}
