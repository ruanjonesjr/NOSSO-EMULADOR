#include "MaxwellGpu.hpp"
#include "MaxwellDrawPacket.hpp"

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


void testMaxwellRegistersDriveVertexFetch() {
    nosso::MaxwellGpu gpu;
    constexpr uint64_t push = 0x10000;
    constexpr uint64_t vertices = 0x40000;
    require(gpu.mapPushbuffer(push, 0x1000), "register pushbuffer mapped");
    require(gpu.mapPushbuffer(vertices, 0x1000), "register vertex storage mapped");
    const std::array<uint32_t, 12> vertexWords{{
        0x11111111U, 0x22222222U, 0x33333333U, 0x44444444U,
        0x55555555U, 0x66666666U, 0x77777777U, 0x88888888U,
        0x99999999U, 0xAAAAAAAAU, 0xBBBBBBBBU, 0xCCCCCCCCU
    }};
    require(gpu.writePushbuffer(vertices, vertexWords.data(), vertexWords.size()),
            "register vertex bytes initialized");

    nosso::Maxwell3DEngine::DrawCommand captured{};
    gpu.setDrawHandler([&](const auto& command) { captured = command; });
    const auto method = [](uint32_t offset) { return offset / 4U; };
    std::vector<uint32_t> words{
        packet(1, 1, 2, 0), nosso::Maxwell3DEngine::ClassMaxwellB,
        packet(1, 1, 2, method(0x1C00)), 16U | (1U << 12U),
        packet(1, 1, 2, method(0x1C04)), 0U,
        packet(1, 1, 2, method(0x1C08)), static_cast<uint32_t>(vertices),
        packet(1, 1, 2, method(0x1C0C)), 0U,
        packet(1, 1, 2, method(0x1160)), (1U << 21U) | (7U << 27U),
        packet(1, 1, 2, method(0x1214)), (4U << 28U) | (2U << 16U) | 1U
    };
    require(gpu.writePushbuffer(push, words.data(), words.size()),
            "Maxwell register command stream written");
    const auto result = gpu.submit(push, words.size());
    require(result.success && result.drawCount == 1,
            "register-configured Maxwell draw reaches GPU runtime");
    require(captured.vertexAttributes.size() == 1 &&
            captured.vertexAttributes[0].index == 0 &&
            captured.vertexAttributes[0].stream == 0 &&
            captured.vertexAttributes[0].format == 1 &&
            captured.vertexAttributes[0].numericalType == 7 &&
            captured.vertexAttributes[0].byteSize == 16,
            "attribute A register decoded into a 4x32-bit float descriptor");
    require(captured.vertexStreamBindings.size() == 1 &&
            captured.vertexStreamBindings[0].slot == 0 &&
            captured.vertexStreamBindings[0].address == vertices &&
            captured.vertexStreamBindings[0].stride == 16 &&
            captured.vertexStreamBindings[0].enabled,
            "vertex stream A registers decoded into an enabled GPU stream");
    require(captured.vertexStreams.size() == 1 &&
            captured.vertexStreams[0].firstVertex == 1 &&
            captured.vertexStreams[0].stride == 16 &&
            captured.vertexStreams[0].data.size() == 32 &&
            captured.vertexStreams[0].data[0] == 0x55 &&
            captured.vertexStreams[0].data[4] == 0x66,
            "draw fetches the requested vertex range from register-defined stream");
    require(!captured.vertexFetchFault,
            "valid register-defined vertex layout does not fault");
}

void testScissorRejectsInvertedBoundsWithoutUnsignedWrap() {
    nosso::MaxwellGpu gpu;
    constexpr uint64_t push = 0x2B000;
    require(gpu.mapPushbuffer(push, 0x1000), "inverted scissor pushbuffer mapped");
    nosso::Maxwell3DEngine::DrawCommand captured{};
    gpu.setDrawHandler([&](const auto& command) { captured = command; });
    const std::array<uint32_t, 8> words{{
        packet(1, 1, 2, 0), nosso::Maxwell3DEngine::ClassMaxwellB,
        packet(1, 3, 2, 0x0E00 / 4),
        1U,
        (8U << 16U) | 12U,
        (4U << 16U) | 9U,
        packet(1, 1, 2, 0x1214 / 4),
        (4U << 28U) | (3U << 16U)
    }};
    require(gpu.writePushbuffer(push, words.data(), words.size()),
            "inverted scissor commands written");
    const auto result = gpu.submit(push, words.size());
    require(result.success && result.drawCount == 1,
            "draw still captures malformed empty scissor bounds safely");
    require(captured.scissor.x == 12 && captured.scissor.y == 9 &&
            captured.scissor.width == 0 && captured.scissor.height == 0,
            "inverted maximum bounds become empty extents rather than wrapping");
}

void testDepthStateFlowsThroughGpuCommandQueue() {
    nosso::MaxwellGpu gpu;
    constexpr uint64_t push = 0x2C000;
    require(gpu.mapPushbuffer(push, 0x1000), "depth state pushbuffer mapped");
    nosso::Maxwell3DEngine::DrawCommand captured{};
    gpu.setDrawHandler([&](const auto& command) { captured = command; });
    const std::array<uint32_t, 10> words{{
        packet(1, 1, 2, 0), nosso::Maxwell3DEngine::ClassMaxwellB,
        packet(1, 1, 2, 0x12CC / 4), 1U,
        packet(1, 1, 2, 0x12E8 / 4), 1U,
        packet(1, 1, 2, 0x130C / 4), 2U,
        packet(1, 1, 2, 0x1214 / 4), (4U << 28U) | (3U << 16U)
    }};
    require(gpu.writePushbuffer(push, words.data(), words.size()), "depth commands written");
    const auto result = gpu.submit(push, words.size());
    require(result.success && result.drawCount == 1, "depth draw traverses GPU queue");
    require(captured.depth.testEnabled && captured.depth.writeEnabled &&
            captured.depth.compare == nosso::Maxwell3DEngine::CompareOp::Less,
            "D3D LESS survives FIFO decode and draw snapshot");
}

void testScissorOffsetAndExtentFlowThroughMaxwellQueue() {
    nosso::MaxwellGpu gpu;
    constexpr uint64_t push = 0x2A000;
    require(gpu.mapPushbuffer(push, 0x1000), "scissor pushbuffer mapped");

    nosso::Maxwell3DEngine::DrawCommand captured{};
    gpu.setDrawHandler([&](const auto& command) { captured = command; });
    const std::array<uint32_t, 8> words{{
        packet(1, 1, 2, 0), nosso::Maxwell3DEngine::ClassMaxwellB,
        packet(1, 3, 2, 0x0E00 / 4),
        1U,
        (100U << 16U) | 10U,
        (50U << 16U) | 20U,
        packet(1, 1, 2, 0x1214 / 4),
        (4U << 28U) | (3U << 16U)
    }};
    require(gpu.writePushbuffer(push, words.data(), words.size()),
            "scissor and draw methods written to FIFO");
    const auto result = gpu.submit(push, words.size());
    require(result.success && result.drawCount == 1,
            "scissor-configured draw traverses the integrated Maxwell queue");
    require(captured.scissor.valid && captured.scissor.enabled,
            "draw captures an enabled valid scissor rectangle");
    require(captured.scissor.x == 10 && captured.scissor.y == 20 &&
            captured.scissor.width == 90 && captured.scissor.height == 30,
            "scissor registers decode minimum and maximum bounds into extents");
}

void testPrimitiveAssembly() {
    nosso::MaxwellGpu gpu;
    constexpr uint64_t push = 0x18000;
    require(gpu.mapPushbuffer(push, 0x1000), "primitive pushbuffer mapped");
    nosso::Maxwell3DEngine::DrawCommand captured{};
    gpu.setDrawHandler([&](const auto& command) { captured = command; });

    const auto run = [&](uint32_t topology, uint32_t count) {
        const std::array<uint32_t, 4> words{{
            packet(1, 1, 2, 0), nosso::Maxwell3DEngine::ClassMaxwellB,
            packet(1, 1, 2, 0x1214 / 4), (topology << 28U) | (count << 16U)
        }};
        require(gpu.writePushbuffer(push, words.data(), words.size()),
                "primitive command written");
        const auto result = gpu.submit(push, words.size());
        require(result.success && result.drawCount != 0,
                "primitive draw submitted");
    };

    run(5, 4);
    const std::vector<uint32_t> stripExpected{0,1,2, 2,1,3};
    require(captured.assembledPrimitive == nosso::Maxwell3DEngine::Primitive::Triangles &&
            captured.assembledIndices == stripExpected,
            "triangle strip expands with alternating winding");

    run(6, 4);
    const std::vector<uint32_t> fanExpected{0,1,2, 0,2,3};
    require(captured.assembledIndices == fanExpected,
            "triangle fan expands around its first vertex");

    run(2, 4);
    const std::vector<uint32_t> loopExpected{0,1, 1,2, 2,3, 3,0};
    require(captured.assembledPrimitive == nosso::Maxwell3DEngine::Primitive::Lines &&
            captured.assembledIndices == loopExpected,
            "line loop closes by adding the final-to-first edge");

    run(4, 5);
    const std::vector<uint32_t> listExpected{0,1,2};
    require(captured.assembledIndices == listExpected,
            "triangle list discards incomplete trailing vertices");
}

void testMaxwellFloatVertexDecode() {
    nosso::MaxwellGpu gpu;
    constexpr uint64_t push = 0x50000, vertices = 0x60000;
    require(gpu.mapPushbuffer(push, 0x1000), "decode pushbuffer mapped");
    require(gpu.mapPushbuffer(vertices, 0x1000), "decode vertex memory mapped");
    const std::array<uint32_t, 12> payload{{
        0x3F800000U,0x40000000U,0x40400000U,0x40800000U,
        0x40A00000U,0x40C00000U,0x40E00000U,0x41000000U,
        0x41100000U,0x41200000U,0x41300000U,0x41400000U
    }};
    require(gpu.writePushbuffer(vertices, payload.data(), payload.size()), "float payload stored");
    nosso::Maxwell3DEngine::DrawCommand captured{};
    gpu.setDrawHandler([&](const auto& command) { captured = command; });
    const auto m=[](uint32_t offset){return offset/4U;};
    const std::vector<uint32_t> words{
        packet(1,1,2,0),nosso::Maxwell3DEngine::ClassMaxwellB,
        packet(1,1,2,m(0x1C00)),16U|(1U<<12U),
        packet(1,1,2,m(0x1C04)),0U,
        packet(1,1,2,m(0x1C08)),static_cast<uint32_t>(vertices),
        packet(1,1,2,m(0x1C0C)),0U,
        packet(1,1,2,m(0x1160)),(1U<<21U)|(7U<<27U),
        packet(1,1,2,m(0x1214)),(4U<<28U)|(3U<<16U)
    };
    require(gpu.writePushbuffer(push,words.data(),words.size()),"float decode commands written");
    const auto result=gpu.submit(push,words.size());
    require(result.success && result.drawCount==1,"float vertex draw submitted");
    require(!captured.vertexDecodeFault && captured.decodedVertexAttributes.size()==96,
            "three vertices expanded into 32 attribute slots");
    require(captured.decodedVertexAttributes[0][0]==1.0f &&
            captured.decodedVertexAttributes[0][1]==2.0f &&
            captured.decodedVertexAttributes[0][2]==3.0f &&
            captured.decodedVertexAttributes[0][3]==4.0f,
            "first float32 attribute decoded as xyzw");
    require(captured.decodedVertexAttributes[32][0]==5.0f &&
            captured.decodedVertexAttributes[64][2]==11.0f,
            "decoded vertices preserve assembled draw order");
    require(captured.renderPacketValid && captured.renderVertices.size() == 3 &&
            captured.renderVertices[0].position[0] == 1.0f &&
            captured.renderVertices[2].position[2] == 11.0f &&
            captured.renderPrimitive == nosso::Maxwell3DEngine::Primitive::Triangles,
            "decoded position attribute is packed into a draw-ready geometry packet");
}

void testDrawPacketForwardsColorNormalAndTexcoord() {
    nosso::Maxwell3DEngine::DrawCommand command{};
    command.assembledPrimitive = nosso::Maxwell3DEngine::Primitive::Triangles;
    command.assembledIndices = {0, 1, 2};
    command.decodedVertexAttributes.resize(96);
    for (uint32_t attribute = 0; attribute < 4; ++attribute)
        command.vertexAttributes.push_back({attribute, 0, 0, 1, 7, 16, true, false});
    for (std::size_t vertex = 0; vertex < 3; ++vertex) {
        command.decodedVertexAttributes[vertex * 32U + 0U] = {{float(vertex), 1, 2, 1}};
        command.decodedVertexAttributes[vertex * 32U + 1U] = {{0.1f, 0.2f, 0.3f, 1}};
        command.decodedVertexAttributes[vertex * 32U + 2U] = {{0, 0, 1, 0}};
        command.decodedVertexAttributes[vertex * 32U + 3U] = {{0.25f, 0.75f, 0, 1}};
    }
    std::vector<nosso::Maxwell3DEngine::RenderVertex> vertices;
    nosso::Maxwell3DEngine::Primitive primitive{};
    require(nosso::MaxwellDrawPacket::build(command, primitive, vertices) &&
            vertices.size() == 3, "four-attribute draw packet built");
    require(vertices[1].position[0] == 1.0f &&
            vertices[1].color[2] == 0.3f &&
            vertices[1].normal[2] == 1.0f &&
            vertices[1].texcoord[1] == 0.75f,
            "position, color, normal and texture coordinate survive packet packing");
}

void testDrawPacketBuildsPointLineAndTriangleLists() {
    const auto build = [](nosso::Maxwell3DEngine::Primitive source,
                          std::vector<uint32_t> indices,
                          nosso::Maxwell3DEngine::Primitive expected,
                          std::size_t expectedCount) {
        nosso::Maxwell3DEngine::DrawCommand command{};
        command.assembledPrimitive = source;
        command.assembledIndices = std::move(indices);
        command.vertexAttributes.push_back({0, 0, 0, 1, 7, 16, true, false});
        command.decodedVertexAttributes.resize(command.assembledIndices.size() * 32U);
        for (std::size_t i = 0; i < command.assembledIndices.size(); ++i)
            command.decodedVertexAttributes[i * 32U] = {{float(i), 0, 0, 1}};
        std::vector<nosso::Maxwell3DEngine::RenderVertex> vertices;
        nosso::Maxwell3DEngine::Primitive primitive{};
        require(nosso::MaxwellDrawPacket::build(command, primitive, vertices),
                "supported Maxwell list topology packed");
        require(primitive == expected && vertices.size() == expectedCount,
                "draw packet preserves point, line or triangle list topology");
    };
    build(nosso::Maxwell3DEngine::Primitive::Points, {0, 1}, nosso::Maxwell3DEngine::Primitive::Points, 2);
    build(nosso::Maxwell3DEngine::Primitive::Lines, {0, 1, 2, 3}, nosso::Maxwell3DEngine::Primitive::Lines, 4);
    build(nosso::Maxwell3DEngine::Primitive::Triangles, {0, 1, 2}, nosso::Maxwell3DEngine::Primitive::Triangles, 3);
}

void testDrawPacketRejectsMissingOrMalformedPosition() {
    nosso::Maxwell3DEngine::DrawCommand command{};
    command.assembledPrimitive = nosso::Maxwell3DEngine::Primitive::Triangles;
    command.assembledIndices = {0, 1, 2};
    command.decodedVertexAttributes.resize(64);
    std::vector<nosso::Maxwell3DEngine::RenderVertex> vertices;
    nosso::Maxwell3DEngine::Primitive primitive{};
    require(!nosso::MaxwellDrawPacket::build(command, primitive, vertices) && vertices.empty(),
            "draw packet rejects geometry without an active position attribute");
    command.vertexAttributes.push_back({0, 0, 0, 1, 7, 16, true, false});
    require(!nosso::MaxwellDrawPacket::build(command, primitive, vertices) && vertices.empty(),
            "draw packet rejects decoded attribute storage with a mismatched vertex count");
    command.decodedVertexAttributes.resize(96);
    command.vertexDecodeFault = true;
    require(!nosso::MaxwellDrawPacket::build(command, primitive, vertices),
            "draw packet rejects upstream vertex decode faults");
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
    testMaxwellRegistersDriveVertexFetch();
    testDepthStateFlowsThroughGpuCommandQueue();
    testScissorOffsetAndExtentFlowThroughMaxwellQueue();
    testScissorRejectsInvertedBoundsWithoutUnsignedWrap();
    testPrimitiveAssembly();
    testMaxwellFloatVertexDecode();
    testDrawPacketForwardsColorNormalAndTexcoord();
    testDrawPacketBuildsPointLineAndTriangleLists();
    testDrawPacketRejectsMissingOrMalformedPosition();
    testVertexBufferRangeRead();
    testInvalidGpuAddressAndReset();
    std::cout << "Integrated Maxwell GPU tests passed\n";
    return 0;
}

    nosso::MaxwellGpu gpu;
    constexpr uint64_t push = 0x2A000;
    require(gpu.mapPushbuffer(push, 0x1000), "scissor pushbuffer mapped");

    nosso::Maxwell3DEngine::DrawCommand captured{};
    gpu.setDrawHandler([&](const auto& command) { captured = command; });
    const std::array<uint32_t, 8> words{{
        packet(1, 1, 2, 0), nosso::Maxwell3DEngine::ClassMaxwellB,
        packet(1, 3, 2, 0x0E00 / 4),
        1U,
        (100U << 16U) | 10U,
        (50U << 16U) | 20U,
        packet(1, 1, 2, 0x1214 / 4),
        (4U << 28U) | (3U << 16U)
    }};
    require(gpu.writePushbuffer(push, words.data(), words.size()),
            "scissor and draw methods written to FIFO");
    const auto result = gpu.submit(push, words.size());
    require(result.success && result.drawCount == 1,
            "scissor-configured draw traverses the integrated Maxwell queue");
    require(captured.scissor.valid && captured.scissor.enabled,
            "draw captures an enabled valid scissor rectangle");
    require(captured.scissor.x == 10 && captured.scissor.y == 20 &&
            captured.scissor.width == 90 && captured.scissor.height == 30,
            "scissor registers decode minimum and maximum bounds into extents");
}

void testPrimitiveAssembly() {
    nosso::MaxwellGpu gpu;
    constexpr uint64_t push = 0x18000;
    require(gpu.mapPushbuffer(push, 0x1000), "primitive pushbuffer mapped");
    nosso::Maxwell3DEngine::DrawCommand captured{};
    gpu.setDrawHandler([&](const auto& command) { captured = command; });

    const auto run = [&](uint32_t topology, uint32_t count) {
        const std::array<uint32_t, 4> words{{
            packet(1, 1, 2, 0), nosso::Maxwell3DEngine::ClassMaxwellB,
            packet(1, 1, 2, 0x1214 / 4), (topology << 28U) | (count << 16U)
        }};
        require(gpu.writePushbuffer(push, words.data(), words.size()),
                "primitive command written");
        const auto result = gpu.submit(push, words.size());
        require(result.success && result.drawCount != 0,
                "primitive draw submitted");
    };

    run(5, 4);
    const std::vector<uint32_t> stripExpected{0,1,2, 2,1,3};
    require(captured.assembledPrimitive == nosso::Maxwell3DEngine::Primitive::Triangles &&
            captured.assembledIndices == stripExpected,
            "triangle strip expands with alternating winding");

    run(6, 4);
    const std::vector<uint32_t> fanExpected{0,1,2, 0,2,3};
    require(captured.assembledIndices == fanExpected,
            "triangle fan expands around its first vertex");

    run(2, 4);
    const std::vector<uint32_t> loopExpected{0,1, 1,2, 2,3, 3,0};
    require(captured.assembledPrimitive == nosso::Maxwell3DEngine::Primitive::Lines &&
            captured.assembledIndices == loopExpected,
            "line loop closes by adding the final-to-first edge");

    run(4, 5);
    const std::vector<uint32_t> listExpected{0,1,2};
    require(captured.assembledIndices == listExpected,
            "triangle list discards incomplete trailing vertices");
}

void testMaxwellFloatVertexDecode() {
    nosso::MaxwellGpu gpu;
    constexpr uint64_t push = 0x50000, vertices = 0x60000;
    require(gpu.mapPushbuffer(push, 0x1000), "decode pushbuffer mapped");
    require(gpu.mapPushbuffer(vertices, 0x1000), "decode vertex memory mapped");
    const std::array<uint32_t, 12> payload{{
        0x3F800000U,0x40000000U,0x40400000U,0x40800000U,
        0x40A00000U,0x40C00000U,0x40E00000U,0x41000000U,
        0x41100000U,0x41200000U,0x41300000U,0x41400000U
    }};
    require(gpu.writePushbuffer(vertices, payload.data(), payload.size()), "float payload stored");
    nosso::Maxwell3DEngine::DrawCommand captured{};
    gpu.setDrawHandler([&](const auto& command) { captured = command; });
    const auto m=[](uint32_t offset){return offset/4U;};
    const std::vector<uint32_t> words{
        packet(1,1,2,0),nosso::Maxwell3DEngine::ClassMaxwellB,
        packet(1,1,2,m(0x1C00)),16U|(1U<<12U),
        packet(1,1,2,m(0x1C04)),0U,
        packet(1,1,2,m(0x1C08)),static_cast<uint32_t>(vertices),
        packet(1,1,2,m(0x1C0C)),0U,
        packet(1,1,2,m(0x1160)),(1U<<21U)|(7U<<27U),
        packet(1,1,2,m(0x1214)),(4U<<28U)|(3U<<16U)
    };
    require(gpu.writePushbuffer(push,words.data(),words.size()),"float decode commands written");
    const auto result=gpu.submit(push,words.size());
    require(result.success && result.drawCount==1,"float vertex draw submitted");
    require(!captured.vertexDecodeFault && captured.decodedVertexAttributes.size()==96,
            "three vertices expanded into 32 attribute slots");
    require(captured.decodedVertexAttributes[0][0]==1.0f &&
            captured.decodedVertexAttributes[0][1]==2.0f &&
            captured.decodedVertexAttributes[0][2]==3.0f &&
            captured.decodedVertexAttributes[0][3]==4.0f,
            "first float32 attribute decoded as xyzw");
    require(captured.decodedVertexAttributes[32][0]==5.0f &&
            captured.decodedVertexAttributes[64][2]==11.0f,
            "decoded vertices preserve assembled draw order");
    require(captured.renderPacketValid && captured.renderVertices.size() == 3 &&
            captured.renderVertices[0].position[0] == 1.0f &&
            captured.renderVertices[2].position[2] == 11.0f &&
            captured.renderPrimitive == nosso::Maxwell3DEngine::Primitive::Triangles,
            "decoded position attribute is packed into a draw-ready geometry packet");
}

void testDrawPacketForwardsColorNormalAndTexcoord() {
    nosso::Maxwell3DEngine::DrawCommand command{};
    command.assembledPrimitive = nosso::Maxwell3DEngine::Primitive::Triangles;
    command.assembledIndices = {0, 1, 2};
    command.decodedVertexAttributes.resize(96);
    for (uint32_t attribute = 0; attribute < 4; ++attribute)
        command.vertexAttributes.push_back({attribute, 0, 0, 1, 7, 16, true, false});
    for (std::size_t vertex = 0; vertex < 3; ++vertex) {
        command.decodedVertexAttributes[vertex * 32U + 0U] = {{float(vertex), 1, 2, 1}};
        command.decodedVertexAttributes[vertex * 32U + 1U] = {{0.1f, 0.2f, 0.3f, 1}};
        command.decodedVertexAttributes[vertex * 32U + 2U] = {{0, 0, 1, 0}};
        command.decodedVertexAttributes[vertex * 32U + 3U] = {{0.25f, 0.75f, 0, 1}};
    }
    std::vector<nosso::Maxwell3DEngine::RenderVertex> vertices;
    nosso::Maxwell3DEngine::Primitive primitive{};
    require(nosso::MaxwellDrawPacket::build(command, primitive, vertices) &&
            vertices.size() == 3, "four-attribute draw packet built");
    require(vertices[1].position[0] == 1.0f &&
            vertices[1].color[2] == 0.3f &&
            vertices[1].normal[2] == 1.0f &&
            vertices[1].texcoord[1] == 0.75f,
            "position, color, normal and texture coordinate survive packet packing");
}

void testDrawPacketBuildsPointLineAndTriangleLists() {
    const auto build = [](nosso::Maxwell3DEngine::Primitive source,
                          std::vector<uint32_t> indices,
                          nosso::Maxwell3DEngine::Primitive expected,
                          std::size_t expectedCount) {
        nosso::Maxwell3DEngine::DrawCommand command{};
        command.assembledPrimitive = source;
        command.assembledIndices = std::move(indices);
        command.vertexAttributes.push_back({0, 0, 0, 1, 7, 16, true, false});
        command.decodedVertexAttributes.resize(command.assembledIndices.size() * 32U);
        for (std::size_t i = 0; i < command.assembledIndices.size(); ++i)
            command.decodedVertexAttributes[i * 32U] = {{float(i), 0, 0, 1}};
        std::vector<nosso::Maxwell3DEngine::RenderVertex> vertices;
        nosso::Maxwell3DEngine::Primitive primitive{};
        require(nosso::MaxwellDrawPacket::build(command, primitive, vertices),
                "supported Maxwell list topology packed");
        require(primitive == expected && vertices.size() == expectedCount,
                "draw packet preserves point, line or triangle list topology");
    };
    build(nosso::Maxwell3DEngine::Primitive::Points, {0, 1}, nosso::Maxwell3DEngine::Primitive::Points, 2);
    build(nosso::Maxwell3DEngine::Primitive::Lines, {0, 1, 2, 3}, nosso::Maxwell3DEngine::Primitive::Lines, 4);
    build(nosso::Maxwell3DEngine::Primitive::Triangles, {0, 1, 2}, nosso::Maxwell3DEngine::Primitive::Triangles, 3);
}

void testDrawPacketRejectsMissingOrMalformedPosition() {
    nosso::Maxwell3DEngine::DrawCommand command{};
    command.assembledPrimitive = nosso::Maxwell3DEngine::Primitive::Triangles;
    command.assembledIndices = {0, 1, 2};
    command.decodedVertexAttributes.resize(64);
    std::vector<nosso::Maxwell3DEngine::RenderVertex> vertices;
    nosso::Maxwell3DEngine::Primitive primitive{};
    require(!nosso::MaxwellDrawPacket::build(command, primitive, vertices) && vertices.empty(),
            "draw packet rejects geometry without an active position attribute");
    command.vertexAttributes.push_back({0, 0, 0, 1, 7, 16, true, false});
    require(!nosso::MaxwellDrawPacket::build(command, primitive, vertices) && vertices.empty(),
            "draw packet rejects decoded attribute storage with a mismatched vertex count");
    command.decodedVertexAttributes.resize(96);
    command.vertexDecodeFault = true;
    require(!nosso::MaxwellDrawPacket::build(command, primitive, vertices),
            "draw packet rejects upstream vertex decode faults");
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
    testMaxwellRegistersDriveVertexFetch();
    testScissorOffsetAndExtentFlowThroughMaxwellQueue();
    testPrimitiveAssembly();
    testMaxwellFloatVertexDecode();
    testDrawPacketForwardsColorNormalAndTexcoord();
    testDrawPacketBuildsPointLineAndTriangleLists();
    testDrawPacketRejectsMissingOrMalformedPosition();
    testVertexBufferRangeRead();
    testInvalidGpuAddressAndReset();
    std::cout << "Integrated Maxwell GPU tests passed\n";
    return 0;
}
