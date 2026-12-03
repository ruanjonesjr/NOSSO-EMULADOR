#include "Maxwell3DEngine.hpp"

#include <cstdlib>
#include <cstring>
#include <iostream>

namespace {
void require(bool value, const char* message) {
    if (!value) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}
uint32_t bits(float value) {
    uint32_t result = 0;
    std::memcpy(&result, &value, sizeof(result));
    return result;
}
void testViewportAndScissor() {
    nosso::Maxwell3DEngine engine;
    const uint32_t cls = nosso::Maxwell3DEngine::ClassMaxwellB;
    require(engine.handle({0, 0x0A00 / 4, bits(640.0f), cls}), "viewport scale X accepted");
    require(engine.handle({0, 0x0A04 / 4, bits(360.0f), cls}), "viewport scale Y accepted");
    require(engine.handle({0, 0x0A0C / 4, bits(640.0f), cls}), "viewport translate X accepted");
    require(engine.handle({0, 0x0A10 / 4, bits(360.0f), cls}), "viewport translate Y accepted");
    const auto& vp = engine.viewport();
    require(vp.valid && vp.width == 1280.0f && vp.height == 720.0f,
            "viewport scale converted to dimensions");
    require(vp.x == 0.0f && vp.y == 0.0f, "viewport origin derived from center and half extent");

    require(engine.handle({0, 0x0E00 / 4, 1, cls}), "scissor enable accepted");
    require(engine.handle({0, 0x0E04 / 4, (600U << 16U) | 10U, cls}),
            "scissor horizontal accepted");
    require(engine.handle({0, 0x0E08 / 4, (340U << 16U) | 20U, cls}),
            "scissor vertical accepted");
    const auto& sc = engine.scissor();
    require(sc.valid && sc.enabled, "scissor enabled");
    require(sc.x == 10 && sc.y == 20 && sc.width == 590 && sc.height == 320,
            "scissor bounds decoded");
}


void testDepthStateRegisterDecodeAndReset() {
    nosso::Maxwell3DEngine engine;
    nosso::Maxwell3DEngine::DrawCommand captured{};
    engine.setDrawHandler([&](const auto& draw) { captured = draw; });
    const uint32_t cls = nosso::Maxwell3DEngine::ClassMaxwellB;
    require(engine.handle({0, 0x12CC / 4, 1U, cls}), "depth test enable accepted");
    require(engine.handle({0, 0x12E8 / 4, 1U, cls}), "depth write enable accepted");
    require(engine.handle({0, 0x130C / 4, 0x203U, cls}), "OpenGL LEQUAL accepted");
    require(engine.handle({0, 0x1214 / 4, (4U << 28U) | (3U << 16U), cls}), "depth draw dispatched");
    require(captured.depth.testEnabled && captured.depth.writeEnabled &&
            captured.depth.compare == nosso::Maxwell3DEngine::CompareOp::LessOrEqual,
            "depth state snapshotted into draw");
    require(engine.handle({0, 0x130C / 4, 4U, cls}), "D3D LEQUAL accepted");
    require(engine.handle({0, 0x1214 / 4, (4U << 28U) | (3U << 16U), cls}), "second depth draw dispatched");
    require(captured.depth.compare == nosso::Maxwell3DEngine::CompareOp::LessOrEqual,
            "D3D and OpenGL compare encodings normalize identically");
    require(!engine.handle({0, 0x130C / 4, 0x99U, cls}), "invalid depth compare rejected");
    engine.reset();
    require(engine.handle({0, 0x1214 / 4, (4U << 28U) | (3U << 16U), cls}), "draw accepted after reset");
    require(!captured.depth.testEnabled && !captured.depth.writeEnabled, "reset disables depth test and writes");
}

void testIndexedDrawDecoding() {
    nosso::Maxwell3DEngine engine;
    nosso::Maxwell3DEngine::DrawCommand captured{};
    engine.setDrawHandler([&](const auto& draw) { captured = draw; });
    engine.handle({0, 0x17C8 / 4, 0x12, nosso::Maxwell3DEngine::ClassMaxwellB});
    engine.handle({0, 0x17CC / 4, 0x34567890, nosso::Maxwell3DEngine::ClassMaxwellB});
    engine.handle({0, 0x17D0 / 4, 0x12, nosso::Maxwell3DEngine::ClassMaxwellB});
    engine.handle({0, 0x17D4 / 4, 0x34567B00, nosso::Maxwell3DEngine::ClassMaxwellB});
    engine.handle({0, 0x17D8 / 4, 2, nosso::Maxwell3DEngine::ClassMaxwellB});
    engine.handle({0, 0x17DC / 4, 4, nosso::Maxwell3DEngine::ClassMaxwellB});
    const uint32_t triangle = (4U << 28U) | (72U << 16U) | 11U;
    require(engine.handle({0, 0x17E4 / 4, triangle,
            nosso::Maxwell3DEngine::ClassMaxwellB}), "32-bit indexed draw accepted");
    require(captured.indexed && captured.indexType ==
            nosso::Maxwell3DEngine::IndexType::UInt32,
            "32-bit index type decoded");
    require(captured.firstIndex == 11 && captured.vertexCount == 72 &&
            captured.primitive == nosso::Maxwell3DEngine::Primitive::Triangles,
            "indexed draw range and topology decoded");
    require(captured.indexBuffer.valid && captured.indexBuffer.address == 0x1234567890ULL &&
            captured.indexBuffer.limitAddress == 0x1234567B00ULL &&
            captured.indexBuffer.first == 4 &&
            captured.indexBuffer.type == nosso::Maxwell3DEngine::IndexType::UInt32,
            "index buffer address limit and format captured");
    require(captured.indexByteOffset == 44 && captured.indexByteSize == 288,
            "indexed draw resolves byte range using 32-bit indices");

    const uint32_t draw16 = (5U << 28U) | (24U << 16U) | 3U;
    engine.handle({0, 0x17E8 / 4, draw16,
            nosso::Maxwell3DEngine::ClassMaxwellB});
    require(captured.indexType == nosso::Maxwell3DEngine::IndexType::UInt16 &&
            captured.firstIndex == 3 && captured.vertexCount == 24,
            "16-bit indexed draw decoded");

    const uint32_t draw8 = (4U << 28U) | (9U << 16U) | 2U;
    engine.handle({0, 0x17EC / 4, draw8,
            nosso::Maxwell3DEngine::ClassMaxwellB});
    require(captured.indexType == nosso::Maxwell3DEngine::IndexType::UInt8 &&
            captured.firstIndex == 2 && captured.vertexCount == 9,
            "8-bit indexed draw decoded");

    const uint32_t outOfRange = (4U << 28U) | (200U << 16U) | 0U;
    require(!engine.handle({0, 0x17E4 / 4, outOfRange,
            nosso::Maxwell3DEngine::ClassMaxwellB}),
            "indexed draw exceeding the buffer limit is rejected");
}

void testDrawBeginEndDecoding() {
    nosso::Maxwell3DEngine engine;
    nosso::Maxwell3DEngine::DrawCommand captured{};
    engine.setDrawHandler([&](const auto& draw) { captured = draw; });
    const uint32_t command = (4U << 28U) | (36U << 16U) | 7U;
    require(engine.handle({0, 0x1214 / 4, command,
            nosso::Maxwell3DEngine::ClassMaxwellB}), "draw begin/end method accepted");
    require(captured.primitive == nosso::Maxwell3DEngine::Primitive::Triangles,
            "topology field maps to triangle list");
    require(captured.firstVertex == 7 && captured.vertexCount == 36,
            "first vertex and count decoded from their bit fields");
    const uint32_t lines = (1U << 28U) | (12U << 16U) | 3U;
    engine.handle({0, 0x1214 / 4, lines, nosso::Maxwell3DEngine::ClassMaxwellB});
    require(captured.primitive == nosso::Maxwell3DEngine::Primitive::Lines &&
            captured.firstVertex == 3 && captured.vertexCount == 12,
            "line topology decoded");
    const uint32_t reserved = (15U << 28U) | (3U << 16U);
    require(!engine.handle({0, 0x1214 / 4, reserved,
            nosso::Maxwell3DEngine::ClassMaxwellB}),
            "unsupported topology rejected");
}

void testDrawClearAndClassFilter() {
    nosso::Maxwell3DEngine engine;
    uint32_t drawVertices = 0;
    nosso::Maxwell3DEngine::DrawCommand captured{};
    uint32_t clearMask = 0;
    uint32_t clearTarget = 0;
    engine.setDrawHandler([&](const auto& draw) { drawVertices = draw.vertexCount; captured = draw; });
    engine.setClearHandler([&](const auto& clear) {
        clearMask = clear.mask;
        clearTarget = clear.colorTarget;
    });

    require(engine.handle({0, 0x0D78 / 4, 36, nosso::Maxwell3DEngine::ClassMaxwellB}),
            "draw method accepted");
    require(drawVertices == 36 && engine.drawCount() == 1,
            "draw call emitted with exact vertex count");

    const uint32_t clear = (2U << 6U) | 0x3FU;
    require(engine.handle({0, 0x19D0 / 4, clear, nosso::Maxwell3DEngine::ClassMaxwellB}),
            "clear method accepted");
    require(clearMask == 0x3FU && clearTarget == 2 && engine.clearCount() == 1,
            "clear flags and target decoded");

    engine.handle({0, 0x0D78 / 4, 99, 0xA140});
    require(drawVertices == 36, "non-3D class does not dispatch 3D draw");
    engine.reset();
    require(engine.drawCount() == 0 && engine.clearCount() == 0,
            "reset clears engine counters");
}
}
int main() {
    testViewportAndScissor();
    testDepthStateRegisterDecodeAndReset();
    testDrawClearAndClassFilter();
    testDrawBeginEndDecoding();
    testIndexedDrawDecoding();
    std::cout << "Maxwell 3D engine tests passed\n";
    return 0;
}
