#include "MaxwellSoftwareRasterizer.hpp"

#include <cstdlib>
#include <iostream>

namespace {
void require(bool ok, const char* message) {
    if (!ok) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}

nosso::Maxwell3DEngine::DrawCommand triangle() {
    nosso::Maxwell3DEngine::DrawCommand command{};
    command.renderPacketValid = true;
    command.renderPrimitive = nosso::Maxwell3DEngine::Primitive::Triangles;
    command.renderVertices.resize(3);
    command.renderVertices[0].position = {{-0.8f, -0.8f, 0.2f, 1.0f}};
    command.renderVertices[1].position = {{ 0.8f, -0.8f, 0.2f, 1.0f}};
    command.renderVertices[2].position = {{ 0.0f,  0.8f, 0.2f, 1.0f}};
    for (auto& vertex : command.renderVertices)
        vertex.color = {{1.0f, 0.0f, 0.0f, 1.0f}};
    return command;
}

void testTriangleWritesColorAndDepth() {
    nosso::MaxwellSoftwareRasterizer rasterizer;
    require(rasterizer.resize(64, 64), "framebuffer allocation");
    auto command = triangle();
    command.depth.testEnabled = true;
    command.depth.writeEnabled = true;
    command.depth.compare = nosso::Maxwell3DEngine::CompareOp::Less;
    require(rasterizer.draw(command), "triangle accepted");
    const auto center = 32U * 64U + 32U;
    require(rasterizer.color()[center] == 0xFF0000FFU,
            "triangle interpolates red color into framebuffer");
    require(rasterizer.depth()[center] < 1.0f,
            "depth output is written for passing fragments");
    require(rasterizer.statistics().triangles == 1 &&
            rasterizer.statistics().fragmentsWritten != 0,
            "raster statistics account for generated fragments");
}

void testScissorAndDepthRejectFragments() {
    nosso::MaxwellSoftwareRasterizer rasterizer;
    require(rasterizer.resize(32, 32), "scissor framebuffer allocation");
    rasterizer.clear(0xFF000000U, 0.0f);
    auto command = triangle();
    command.scissor = {0, 0, 8, 8, true, true};
    command.depth.testEnabled = true;
    command.depth.compare = nosso::Maxwell3DEngine::CompareOp::Less;
    require(rasterizer.draw(command), "scissored triangle accepted");
    const auto center = 16U * 32U + 16U;
    require(rasterizer.color()[center] == 0xFF000000U,
            "scissor prevents writes outside its rectangle");
    require(rasterizer.statistics().fragmentsWritten == 0,
            "depth comparison rejects fragments behind stored depth");
}

void testInvalidTargetAndDegenerateGeometry() {
    nosso::MaxwellSoftwareRasterizer rasterizer;
    require(!rasterizer.resize(0, 32) && !rasterizer.resize(5000, 32),
            "invalid framebuffer dimensions rejected");
    require(rasterizer.resize(16, 16), "valid target created");
    auto command = triangle();
    command.renderVertices[1].position = command.renderVertices[0].position;
    require(rasterizer.draw(command), "degenerate triangle safely consumed");
    require(rasterizer.statistics().fragmentsWritten == 0,
            "degenerate triangle produces no fragments");
}
}

int main() {
    testTriangleWritesColorAndDepth();
    testScissorAndDepthRejectFragments();
    testInvalidTargetAndDegenerateGeometry();
    std::cout << "Maxwell software rasterizer tests passed\n";
    return 0;
}
