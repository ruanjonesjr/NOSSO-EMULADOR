#include "MaxwellFrameQueue.hpp"

#include <cstdlib>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

nosso::Maxwell3DEngine::DrawCommand makeDraw(
        nosso::Maxwell3DEngine::Primitive primitive,
        std::size_t count, float marker) {
    nosso::Maxwell3DEngine::DrawCommand command{};
    command.renderPacketValid = true;
    command.renderPrimitive = primitive;
    command.renderVertices.resize(count);
    for (auto& vertex : command.renderVertices) {
        vertex.position = {{marker, marker + 1.0f, 0.0f, 1.0f}};
        vertex.color = {{marker, 0.25f, 0.5f, 1.0f}};
    }
    command.viewport.valid = true;
    command.viewport.x = marker;
    command.scissor.valid = true;
    command.scissor.enabled = marker > 1.0f;
    command.depth.testEnabled = marker > 2.0f;
    command.depth.writeEnabled = marker > 3.0f;
    command.depth.compare = nosso::Maxwell3DEngine::CompareOp::Greater;
    return command;
}

void testMultipleDrawsPreserveOrderAndState() {
    nosso::MaxwellFrameQueue queue(64);
    const auto first = makeDraw(nosso::Maxwell3DEngine::Primitive::Triangles, 3, 1.0f);
    const auto second = makeDraw(nosso::Maxwell3DEngine::Primitive::Lines, 4, 2.0f);
    const auto third = makeDraw(nosso::Maxwell3DEngine::Primitive::Points, 2, 3.0f);
    require(queue.enqueue(first), "first draw queued");
    require(queue.enqueue(second), "second draw queued");
    require(queue.enqueue(third), "third draw queued");

    const auto stats = queue.statistics();
    require(stats.acceptedDraws == 3 && stats.queuedDraws == 3 &&
            stats.queuedVertices == 9, "queue accounts for all draw packets");

    auto frame = queue.takeFrame();
    require(frame.draws.size() == 3 && frame.vertexCount == 9,
            "frame returns every queued draw");
    require(frame.draws[0].vertices[0].position[0] == 1.0f &&
            frame.draws[1].vertices[0].position[0] == 2.0f &&
            frame.draws[2].vertices[0].position[0] == 3.0f,
            "draw order is stable");
    require(frame.draws[1].primitive == nosso::Maxwell3DEngine::Primitive::Lines &&
            frame.draws[1].scissor.enabled &&
            frame.draws[2].depth.testEnabled &&
            frame.draws[2].depth.compare == nosso::Maxwell3DEngine::CompareOp::Greater,
            "viewport scissor topology and depth state remain per draw");
    require(queue.statistics().queuedDraws == 0 &&
            queue.statistics().queuedVertices == 0,
            "taking a frame releases queue budget");
}

void testCapacityAndMalformedDrawRejection() {
    nosso::MaxwellFrameQueue queue(6);
    auto triangle = makeDraw(nosso::Maxwell3DEngine::Primitive::Triangles, 3, 1.0f);
    auto tooLarge = makeDraw(nosso::Maxwell3DEngine::Primitive::Triangles, 6, 2.0f);
    auto malformed = makeDraw(nosso::Maxwell3DEngine::Primitive::Lines, 3, 3.0f);
    require(queue.enqueue(triangle), "triangle fits frame budget");
    require(!queue.enqueue(tooLarge), "draw above remaining budget rejected");
    require(!queue.enqueue(malformed), "incomplete line list rejected");
    auto stats = queue.statistics();
    require(stats.acceptedDraws == 1 && stats.droppedDraws == 2 &&
            stats.queuedVertices == 3, "rejected submissions do not corrupt queued frame");
    auto frame = queue.takeFrame();
    require(frame.draws.size() == 1 && frame.vertexCount == 3,
            "valid draw survives rejected submissions");
}

void testQueueResetAndInvalidPacket() {
    nosso::MaxwellFrameQueue queue(8);
    auto invalid = makeDraw(nosso::Maxwell3DEngine::Primitive::Triangles, 3, 1.0f);
    invalid.renderPacketValid = false;
    require(!queue.enqueue(invalid), "invalid upstream packet rejected");
    require(queue.enqueue(makeDraw(nosso::Maxwell3DEngine::Primitive::Points, 1, 2.0f)),
            "valid point queued");
    queue.reset();
    const auto stats = queue.statistics();
    require(stats.acceptedDraws == 0 && stats.droppedDraws == 0 &&
            stats.queuedDraws == 0 && stats.queuedVertices == 0,
            "reset clears queued geometry and counters");
}

} // namespace

int main() {
    try {
        testMultipleDrawsPreserveOrderAndState();
        testCapacityAndMalformedDrawRejection();
        testQueueResetAndInvalidPacket();
    } catch (const std::exception& error) {
        std::cerr << "Maxwell frame queue test failed: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "Maxwell frame queue tests passed\n";
    return EXIT_SUCCESS;
}
