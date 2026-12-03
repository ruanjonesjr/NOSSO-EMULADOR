#include "MaxwellGpu.hpp"
#include "MaxwellVertexDecoder.hpp"
#include "MaxwellDrawPacket.hpp"

#include <utility>
#include <limits>
#include <algorithm>

namespace nosso {
namespace {

// Converts Maxwell's strip/fan/loop modes into explicit list primitives.
// Incomplete trailing vertices are ignored, as required by list assembly.
bool assemblePrimitive(const Maxwell3DEngine::DrawCommand& command,
                       std::vector<uint32_t>& source,
                       Maxwell3DEngine::Primitive& outputPrimitive,
                       std::vector<uint32_t>& output) {
    source.clear();
    output.clear();
    const auto mode = command.primitive;
    if (command.indexed) {
        source = command.decodedIndices;
    } else {
        if (command.vertexCount > UINT32_MAX - command.firstVertex)
            return false;
        source.reserve(command.vertexCount);
        for (uint32_t i = 0; i < command.vertexCount; ++i)
            source.push_back(command.firstVertex + i);
    }
    if (source.empty()) return true;

    switch (mode) {
        case Maxwell3DEngine::Primitive::Points:
            outputPrimitive = Maxwell3DEngine::Primitive::Points;
            output = source;
            return true;
        case Maxwell3DEngine::Primitive::Lines:
            outputPrimitive = Maxwell3DEngine::Primitive::Lines;
            output.reserve((source.size() / 2U) * 2U);
            for (std::size_t i = 0; i + 1U < source.size(); i += 2U) {
                output.push_back(source[i]); output.push_back(source[i + 1U]);
            }
            return true;
        case Maxwell3DEngine::Primitive::LineStrip:
        case Maxwell3DEngine::Primitive::LineLoop:
            outputPrimitive = Maxwell3DEngine::Primitive::Lines;
            if (source.size() < 2U) return true;
            output.reserve((source.size() - 1U +
                (mode == Maxwell3DEngine::Primitive::LineLoop ? 1U : 0U)) * 2U);
            for (std::size_t i = 0; i + 1U < source.size(); ++i) {
                output.push_back(source[i]); output.push_back(source[i + 1U]);
            }
            if (mode == Maxwell3DEngine::Primitive::LineLoop) {
                output.push_back(source.back()); output.push_back(source.front());
            }
            return true;
        case Maxwell3DEngine::Primitive::Triangles:
            outputPrimitive = Maxwell3DEngine::Primitive::Triangles;
            output.reserve((source.size() / 3U) * 3U);
            for (std::size_t i = 0; i + 2U < source.size(); i += 3U) {
                output.push_back(source[i]); output.push_back(source[i + 1U]);
                output.push_back(source[i + 2U]);
            }
            return true;
        case Maxwell3DEngine::Primitive::TriangleStrip:
            outputPrimitive = Maxwell3DEngine::Primitive::Triangles;
            if (source.size() < 3U) return true;
            output.reserve((source.size() - 2U) * 3U);
            for (std::size_t i = 0; i + 2U < source.size(); ++i) {
                if ((i & 1U) == 0U) {
                    output.push_back(source[i]); output.push_back(source[i + 1U]);
                } else {
                    output.push_back(source[i + 1U]); output.push_back(source[i]);
                }
                output.push_back(source[i + 2U]);
            }
            return true;
        case Maxwell3DEngine::Primitive::TriangleFan:
            outputPrimitive = Maxwell3DEngine::Primitive::Triangles;
            if (source.size() < 3U) return true;
            output.reserve((source.size() - 2U) * 3U);
            for (std::size_t i = 1; i + 1U < source.size(); ++i) {
                output.push_back(source[0]); output.push_back(source[i]);
                output.push_back(source[i + 1U]);
            }
            return true;
    }
    return false;
}

} // namespace

MaxwellGpu::MaxwellGpu() noexcept
    : queue_(addressSpace_, processor_) {
    engine_.setDrawHandler([this](const Maxwell3DEngine::DrawCommand& source) {
        Maxwell3DEngine::DrawCommand command = source;
        if (command.indexed && command.indexByteSize != 0 &&
            command.indexByteSize <= static_cast<uint64_t>(SIZE_MAX) &&
            command.indexBuffer.address <= UINT64_MAX - command.indexByteOffset) {
            command.indexData.resize(static_cast<std::size_t>(command.indexByteSize));
            if (!addressSpace_.read(command.indexBuffer.address + command.indexByteOffset,
                                    command.indexData.data(), command.indexData.size())) {
                command.indexData.clear();
            } else {
                std::size_t elementSize = 0;
                switch (command.indexType) {
                    case Maxwell3DEngine::IndexType::UInt8: elementSize = 1; break;
                    case Maxwell3DEngine::IndexType::UInt16: elementSize = 2; break;
                    case Maxwell3DEngine::IndexType::UInt32: elementSize = 4; break;
                    case Maxwell3DEngine::IndexType::None: break;
                }
                if (elementSize != 0 &&
                    command.indexData.size() % elementSize == 0 &&
                    command.indexData.size() / elementSize <=
                        static_cast<std::size_t>(std::numeric_limits<uint32_t>::max())) {
                    const std::size_t count = command.indexData.size() / elementSize;
                    command.decodedIndices.reserve(count);
                    for (std::size_t i = 0; i < count; ++i) {
                        const std::size_t offset = i * elementSize;
                        uint32_t value = command.indexData[offset];
                        if (elementSize >= 2)
                            value |= static_cast<uint32_t>(command.indexData[offset + 1]) << 8U;
                        if (elementSize == 4) {
                            value |= static_cast<uint32_t>(command.indexData[offset + 2]) << 16U;
                            value |= static_cast<uint32_t>(command.indexData[offset + 3]) << 24U;
                        }
                        command.decodedIndices.push_back(value);
                    }
                }
            }
        }
        uint32_t firstVertex = command.firstVertex;
        uint64_t vertexCount = command.vertexCount;
        if (command.indexed && !command.decodedIndices.empty()) {
            const auto bounds = std::minmax_element(
                command.decodedIndices.begin(), command.decodedIndices.end());
            firstVertex = *bounds.first;
            vertexCount = static_cast<uint64_t>(*bounds.second) -
                          static_cast<uint64_t>(*bounds.first) + 1U;
        }

        if (vertexCount != 0 &&
            vertexCount <= static_cast<uint64_t>(std::numeric_limits<uint32_t>::max())) {
            if (!command.vertexStreamBindings.empty()) {
                for (const auto& binding : command.vertexStreamBindings) {
                    bool used = false;
                    for (const auto& attribute : command.vertexAttributes) {
                        if (attribute.active && attribute.stream == binding.slot) {
                            used = true;
                            if (attribute.byteSize == 0 ||
                                static_cast<uint64_t>(attribute.offset) +
                                    attribute.byteSize > binding.stride)
                                command.vertexFetchFault = true;
                        }
                    }
                    if (!used) continue;
                    if (!binding.enabled || binding.stride == 0) {
                        command.vertexFetchFault = true;
                        continue;
                    }
                    Maxwell3DEngine::VertexStream stream{};
                    stream.slot = binding.slot;
                    stream.firstVertex = firstVertex;
                    stream.stride = binding.stride;
                    if (!readVertexBuffer(binding.address, firstVertex,
                                          static_cast<uint32_t>(vertexCount),
                                          binding.stride, stream.data)) {
                        command.vertexFetchFault = true;
                        continue;
                    }
                    if (binding.limitValid && !stream.data.empty()) {
                        const uint64_t start = binding.address +
                            static_cast<uint64_t>(firstVertex) * binding.stride;
                        if (start > UINT64_MAX - stream.data.size() ||
                            start + stream.data.size() - 1U > binding.limitAddress) {
                            command.vertexFetchFault = true;
                            continue;
                        }
                    }
                    command.vertexStreams.push_back(std::move(stream));
                }
            } else {
            for (uint32_t slot = 0; slot < vertexBuffers_.size(); ++slot) {
                const VertexBufferBinding& binding = vertexBuffers_[slot];
                if (!binding.valid) continue;

                Maxwell3DEngine::VertexStream stream{};
                stream.slot = slot;
                stream.firstVertex = firstVertex;
                stream.stride = binding.stride;
                if (!readVertexBuffer(binding.address, firstVertex,
                                      static_cast<uint32_t>(vertexCount),
                                      binding.stride, stream.data)) {
                    command.vertexFetchFault = true;
                    continue;
                }
                command.vertexStreams.push_back(std::move(stream));
            }
            }
        }

        std::vector<uint32_t> sourcePrimitiveIndices;
        if (!assemblePrimitive(command, sourcePrimitiveIndices,
                               command.assembledPrimitive,
                               command.assembledIndices)) {
            command.assembledIndices.clear();
        }

        if (!MaxwellVertexDecoder::decode(command, command.decodedVertexAttributes))
            command.vertexDecodeFault = true;
        command.renderPacketValid = MaxwellDrawPacket::build(command,
            command.renderPrimitive, command.renderVertices);
        if (command.renderPacketValid) rasterizer_.draw(command);
        if (drawHandler_) drawHandler_(command);
    });
    processor_.setMethodHandler([this](const GpuCommandProcessor::MethodWrite& write) {
        return engine_.handle(write);
    });
}

void MaxwellGpu::setDrawHandler(DrawHandler handler) {
    drawHandler_ = std::move(handler);
}

void MaxwellGpu::setClearHandler(ClearHandler handler) {
    engine_.setClearHandler(std::move(handler));
}

bool MaxwellGpu::configureSoftwareFramebuffer(uint32_t width, uint32_t height) noexcept {
    return rasterizer_.resize(width, height);
}

void MaxwellGpu::clearSoftwareFramebuffer(uint32_t rgba, float depth) noexcept {
    rasterizer_.clear(rgba, depth);
}

void MaxwellGpu::reset() noexcept {
    vertexBuffers_.fill({});
    engine_.reset();
    rasterizer_.reset();
    processor_.reset();
    addressSpace_.clear();
}

bool MaxwellGpu::mapPushbuffer(uint64_t gpuAddress, std::size_t byteSize) {
    return byteSize != 0 && (byteSize % sizeof(uint32_t)) == 0 &&
        addressSpace_.map(gpuAddress, byteSize, GpuMemoryPermission::ReadWrite);
}

bool MaxwellGpu::writePushbuffer(uint64_t gpuAddress, const uint32_t* words,
                                 std::size_t wordCount) {
    if (words == nullptr || wordCount == 0 ||
        wordCount > GpuCommandQueue::MaxPushbufferWords)
        return false;
    return addressSpace_.write(gpuAddress, words, wordCount * sizeof(uint32_t));
}

bool MaxwellGpu::readVertexBuffer(uint64_t gpuAddress,
                                    uint32_t firstVertex,
                                    uint32_t vertexCount,
                                    uint32_t stride,
                                    std::vector<uint8_t>& output) const {
    output.clear();
    if (vertexCount == 0 || stride == 0) return false;

    const uint64_t first = firstVertex;
    const uint64_t count = vertexCount;
    const uint64_t step = stride;
    if (first > UINT64_MAX / step || count > UINT64_MAX / step)
        return false;

    const uint64_t offset = first * step;
    const uint64_t byteCount = count * step;
    if (gpuAddress > UINT64_MAX - offset ||
        byteCount > static_cast<uint64_t>(SIZE_MAX))
        return false;

    const uint64_t address = gpuAddress + offset;
    try {
        output.resize(static_cast<std::size_t>(byteCount));
    } catch (...) {
        output.clear();
        return false;
    }
    if (!addressSpace_.read(address, output.data(), output.size())) {
        output.clear();
        return false;
    }
    return true;
}

bool MaxwellGpu::bindVertexBuffer(uint32_t slot, uint64_t gpuAddress,
                                      uint32_t stride) noexcept {
    if (slot >= vertexBuffers_.size() || gpuAddress == 0 || stride == 0)
        return false;
    vertexBuffers_[slot] = {gpuAddress, stride, true};
    return true;
}

void MaxwellGpu::unbindVertexBuffer(uint32_t slot) noexcept {
    if (slot < vertexBuffers_.size())
        vertexBuffers_[slot] = {};
}

MaxwellGpu::SubmitResult MaxwellGpu::submit(uint64_t gpuAddress,
                                            std::size_t wordCount) {
    const auto result = queue_.submit(gpuAddress, wordCount);
    SubmitResult output{};
    output.success = result.success;
    output.memoryFault = result.memoryFault;
    output.packets = result.commandResult.packets;
    output.methods = result.commandResult.methods;
    output.drawCount = engine_.drawCount();
    output.clearCount = engine_.clearCount();
    output.error = result.error;
    return output;
}

} // namespace nosso
