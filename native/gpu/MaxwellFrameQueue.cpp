#include "MaxwellFrameQueue.hpp"

#include <utility>

namespace nosso {

MaxwellFrameQueue::MaxwellFrameQueue(std::size_t maxVertices) noexcept
    : maxVertices_(maxVertices) {}

bool MaxwellFrameQueue::validPrimitive(
        Maxwell3DEngine::Primitive primitive, std::size_t count) noexcept {
    switch (primitive) {
        case Maxwell3DEngine::Primitive::Points:
            return count != 0;
        case Maxwell3DEngine::Primitive::Lines:
            return count >= 2 && (count % 2U) == 0;
        case Maxwell3DEngine::Primitive::Triangles:
            return count >= 3 && (count % 3U) == 0;
        default:
            return false;
    }
}

bool MaxwellFrameQueue::enqueue(
        const Maxwell3DEngine::DrawCommand& command) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!command.renderPacketValid ||
        !validPrimitive(command.renderPrimitive, command.renderVertices.size())) {
        ++droppedDraws_;
        return false;
    }
    if (queuedVertices_ > maxVertices_ ||
        command.renderVertices.size() > maxVertices_ - queuedVertices_) {
        ++droppedDraws_;
        return false;
    }
    try {
        Draw draw{};
        draw.vertices = command.renderVertices;
        draw.viewport = command.viewport;
        draw.scissor = command.scissor;
        draw.primitive = command.renderPrimitive;
        draw.depth = command.depth;
        draws_.push_back(std::move(draw));
    } catch (...) {
        ++droppedDraws_;
        return false;
    }
    queuedVertices_ += command.renderVertices.size();
    ++acceptedDraws_;
    return true;
}

MaxwellFrameQueue::Frame MaxwellFrameQueue::takeFrame() noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    Frame frame{};
    frame.draws.swap(draws_);
    frame.vertexCount = queuedVertices_;
    queuedVertices_ = 0;
    return frame;
}

MaxwellFrameQueue::Statistics MaxwellFrameQueue::statistics() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return {acceptedDraws_, droppedDraws_, queuedVertices_, draws_.size()};
}

void MaxwellFrameQueue::reset() noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    draws_.clear();
    queuedVertices_ = 0;
    acceptedDraws_ = 0;
    droppedDraws_ = 0;
}

} // namespace nosso
