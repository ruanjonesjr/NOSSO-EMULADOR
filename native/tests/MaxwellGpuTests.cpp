#include "MaxwellGpu.hpp"

#include <array>
#include <cstdlib>
#include <iostream>
#include <vector>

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
    constexpr uint64_t verticesAddress = 0x40000;
    require(gpu.mapPushbuffer(verticesAddress, 0x1000), "vertex storage mapped");
    const std::array<uint32_t, 64> vertexWords{{
        0x3F800000U, 0x40000000U, 0x40400000U
    }};
    require(gpu.writePushbuffer(verticesAddress, vertexWords.data(), vertexWords.size()),
            "vertex payload written to GPU memory");
    require(gpu.bindVertexBuffer(0, verticesAddress, 4),
            "vertex buffer bound to slot zero");
    nosso::Maxwell3DEngine::DrawCommand captured{};
    gpu.setDrawHandler([&](const auto& command) { captured = command; });
    const uint32_t draw = (4U << 28U) | (3U << 16U) | 5U;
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
            captured.firstVertex == 5 && captured.vertexCount == 3,
            "decoded draw event forwarded through integrated GPU runtime");
    require(captured.vertexStreams.size() == 1 &&
            captured.vertexStreams[0].slot == 0 &&
            captured.vertexStreams[0].firstVertex == 5 &&
            captured.vertexStreams[0].stride == 4 &&
            captured.vertexStreams[0].data.size() == 12,
            "draw fetches the bound vertex stream from GPU memory");
    require(gpu.processor().boundClass(2) == nosso::Maxwell3DEngine::ClassMaxwellB,
            "subchannel binding retained by integrated processor");
}

void testIndexedDrawFetchesGpuMemory() {
    nosso::MaxwellGpu gpu;
    constexpr uint64_t push = 0x10000;
    constexpr uint64_t indices = 0x20000;
    require(gpu.mapPushbuffer(push, 0x1000), "indexed pushbuffer mapped");
    require(gpu.mapPushbuffer(indices, 0x1000), "index storage mapped");
    const std::array<uint32_t, 2> indexWords{{0x00020001U, 0x00000000U}};
    require(gpu.writePushbuffer(indices, indexWords.data(), indexWords.size()),
            "index bytes written to GPU memory");

    nosso::Maxwell3DEngine::DrawCommand captured{};
    gpu.setDrawHandler([&](const auto& command) { captured = command; });
    const std::array<uint32_t, 12> words{{
        packet(1, 1, 0, 0), nosso::Maxwell3DEngine::ClassMaxwellB,
        packet(1, 6, 0, 0x17C8 / 4),
        0, static_cast<uint32_t>(indices), 0,
        static_cast<uint32_t>(indices + 16), 1, 0,
        packet(1, 1, 0, 0x17E8 / 4),
        (4U << 28U) | (3U << 16U)
    }};
    // The final packet has one header and one payload; keep the stream length exact.
    const std::array<uint32_t, 11> stream{{
        words[0], words[1], words[2], words[3], words[4], words[5],
        words[6], words[7], words[8], words[9], words[10]
    }};
    require(gpu.writePushbuffer(push, stream.data(), stream.size()),
            "indexed commands written");
    const auto result = gpu.submit(push, stream.size());
    require(result.success && result.drawCount == 1,
            "indexed Maxwell draw submitted");
    require(captured.indexed && captured.indexData.size() == 6,
            "index bytes fetched from GPU address space");
    require(captured.indexData[0] == 1 && captured.indexData[1] == 0 &&
            captured.indexData[2] == 2 && captured.indexData[3] == 0,
            "fetched index data preserves GPU memory byte order");
    require(captured.decodedIndices.size() == 3 &&
            captured.decodedIndices[0] == 1 &&
            captured.decodedIndices[1] == 2 &&
            captured.decodedIndices[2] == 0,
            "16-bit GPU indices decoded into host vertex indices");
}

void testVertexBufferRangeRead() {
    nosso::MaxwellGpu gpu;
    constexpr uint64_t base = 0x30000;
    require(gpu.mapPushbuffer(base, 0x1000), "vertex buffer mapping created");
    const std::array<uint32_t, 4> vertices{{0x11111111U, 0x22222222U,
                                            0x33333333U, 0x44444444U}};
    require(gpu.writePushbuffer(base, vertices.data(), vertices.size()),
            "vertex buffer bytes written");

    std::vector<uint8_t> bytes;
    require(gpu.readVertexBuffer(base, 1, 2, 4, bytes),
            "valid vertex range read");
    require(bytes.size() == 8 && bytes[0] == 0x22 && bytes[3] == 0x22 &&
            bytes[4] == 0x33 && bytes[7] == 0x33,
            "vertex range uses firstVertex and stride");

    require(!gpu.readVertexBuffer(base, 0, 0, 4, bytes) && bytes.empty(),
            "zero vertex count rejected");
    require(!gpu.readVertexBuffer(base, 1023, 2, 4, bytes) && bytes.empty(),
            "out-of-range vertex read rejected");
    require(!gpu.readVertexBuffer(UINT64_MAX - 3, 2, 2, 4, bytes) &&
            bytes.empty(), "overflowing GPU address rejected");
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
    testIndexedDrawFetchesGpuMemory();
    testVertexBufferRangeRead();
    testInvalidGpuAddressAndReset();
    std::cout << "Integrated Maxwell GPU tests passed\n";
    return 0;
}
