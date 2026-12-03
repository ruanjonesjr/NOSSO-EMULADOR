#include "Maxwell3DEngine.hpp"

#include <cstring>
#include <utility>

namespace nosso {
namespace {
constexpr uint16_t MethodViewportBase = 0x0A00 / 4;
constexpr uint16_t MethodScissorBase = 0x0E00 / 4;
constexpr uint16_t MethodDrawVertexArray = 0x0D78 / 4;
constexpr uint16_t MethodDrawVertexArrayBeginEnd = 0x1214 / 4;
constexpr uint16_t MethodIndexBufferA = 0x17C8 / 4;
constexpr uint16_t MethodDrawIndex32 = 0x17E4 / 4;
constexpr uint16_t MethodDrawIndex16 = 0x17E8 / 4;
constexpr uint16_t MethodDrawIndex8 = 0x17EC / 4;
constexpr uint16_t MethodClearSurface = 0x19D0 / 4;
constexpr uint16_t MethodSetDepthTest = 0x12CC / 4;
constexpr uint16_t MethodSetDepthWrite = 0x12E8 / 4;
constexpr uint16_t MethodSetDepthFunc = 0x130C / 4;
constexpr uint16_t MethodNoOperation = 0x0100 / 4;
constexpr uint16_t MethodWaitForIdle = 0x0110 / 4;
constexpr uint16_t MethodVertexAttributeABase = 0x1160 / 4;
constexpr uint16_t MethodVertexAttributeBBase = 0x11A0 / 4;
constexpr uint16_t MethodVertexStreamABase = 0x1C00 / 4;
constexpr uint16_t MethodVertexStreamBBase = 0x1D00 / 4;
constexpr uint16_t MethodVertexStreamLimitABase = 0x1F00 / 4;
constexpr uint16_t MethodVertexStreamLimitBBase = 0x1F80 / 4;

uint32_t vertexFormatByteSize(uint32_t format) noexcept {
    switch (format) {
        case 0x01: return 16; // R32G32B32A32
        case 0x02: return 12; // R32G32B32
        case 0x03: return 8;  // R16G16B16A16
        case 0x04: return 8;  // R32G32
        case 0x05: return 6;  // R16G16B16
        case 0x0A: return 4;  // R8G8B8A8
        case 0x0F: return 4;  // R16G16
        case 0x12: return 4;  // R32
        case 0x13: return 3;  // R8G8B8
        case 0x18: return 2;  // R8G8
        case 0x1B: return 2;  // R16
        case 0x1D: return 1;  // R8
        case 0x2F: return 4;  // A8B8G8R8
        case 0x30: return 4;  // A2B10G10R10
        case 0x31: return 4;  // B10G11R11
        case 0x32: return 2;  // G8R8
        case 0x33: return 4;  // X8B8G8R8
        case 0x34: return 1;  // A8
        default: return 0;
    }
}
}

void Maxwell3DEngine::reset() noexcept {
    registers_.fill(0);
    viewports_.fill({});
    scissors_.fill({});
    indexBuffer_ = {};
    depthState_ = {};
    vertexAttributes_.fill({});
    vertexStreamBindings_.fill({});
    drawCount_ = 0;
    clearCount_ = 0;
    ignoredMethodCount_ = 0;
}

void Maxwell3DEngine::setDrawHandler(DrawHandler handler) {
    drawHandler_ = std::move(handler);
}

void Maxwell3DEngine::setClearHandler(ClearHandler handler) {
    clearHandler_ = std::move(handler);
}

float Maxwell3DEngine::asFloat(uint32_t bits) noexcept {
    float value = 0.0f;
    static_assert(sizeof(value) == sizeof(bits), "32-bit float required");
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

void Maxwell3DEngine::updateViewport(uint16_t method, uint32_t value) {
    if (method < MethodViewportBase) return;
    const uint16_t relative = method - MethodViewportBase;
    const uint32_t index = relative / 8;
    const uint32_t field = relative % 8;
    if (index >= viewports_.size() || field > 5) return;

    Viewport& vp = viewports_[index];
    const float f = asFloat(value);
    switch (field) {
        case 0: vp.scaleX = f; break;
        case 1: vp.scaleY = f; break;
        case 2: vp.scaleZ = f; break;
        case 3: vp.offsetX = f; break;
        case 4: vp.offsetY = f; break;
        case 5: vp.offsetZ = f; break;
        default: break;
    }
    // Maxwell stores viewport half-extents as SCALE and center as OFFSET.
    vp.width = 2.0f * (vp.scaleX < 0.0f ? -vp.scaleX : vp.scaleX);
    vp.height = 2.0f * (vp.scaleY < 0.0f ? -vp.scaleY : vp.scaleY);
    vp.x = vp.offsetX - (vp.scaleX < 0.0f ? -vp.scaleX : vp.scaleX);
    vp.y = vp.offsetY - (vp.scaleY < 0.0f ? -vp.scaleY : vp.scaleY);
    vp.minDepth = vp.offsetZ - (vp.scaleZ < 0.0f ? -vp.scaleZ : vp.scaleZ);
    vp.maxDepth = vp.offsetZ + (vp.scaleZ < 0.0f ? -vp.scaleZ : vp.scaleZ);
    vp.valid = true;
}

void Maxwell3DEngine::updateIndexBuffer(uint16_t method, uint32_t value) {
    if (method < MethodIndexBufferA || method > (0x17DC / 4)) return;
    switch (method - MethodIndexBufferA) {
        case 0:
            indexBuffer_.address = (indexBuffer_.address & 0xFFFFFFFFULL) |
                (static_cast<uint64_t>(value & 0xFFU) << 32U);
            break;
        case 1:
            indexBuffer_.address = (indexBuffer_.address & 0xFF00000000ULL) | value;
            break;
        case 2:
            indexBuffer_.limitAddress = (indexBuffer_.limitAddress & 0xFFFFFFFFULL) |
                (static_cast<uint64_t>(value & 0xFFU) << 32U);
            break;
        case 3:
            indexBuffer_.limitAddress = (indexBuffer_.limitAddress & 0xFF00000000ULL) | value;
            break;
        case 4:
            if ((value & 3U) == 0) indexBuffer_.type = IndexType::UInt8;
            else if ((value & 3U) == 1) indexBuffer_.type = IndexType::UInt16;
            else if ((value & 3U) == 2) indexBuffer_.type = IndexType::UInt32;
            else indexBuffer_.type = IndexType::None;
            break;
        case 5:
            indexBuffer_.first = value;
            break;
        default: break;
    }
    indexBuffer_.valid = indexBuffer_.type != IndexType::None &&
        indexBuffer_.address != 0 && indexBuffer_.limitAddress >= indexBuffer_.address;
}

bool Maxwell3DEngine::resolveIndexRange(DrawCommand& command) const noexcept {
    if (!command.indexed || !command.indexBuffer.valid)
        return false;

    uint64_t elementSize = 0;
    switch (command.indexType) {
        case IndexType::UInt8: elementSize = 1; break;
        case IndexType::UInt16: elementSize = 2; break;
        case IndexType::UInt32: elementSize = 4; break;
        case IndexType::None: return false;
    }

    const uint64_t bufferSize =
        command.indexBuffer.limitAddress - command.indexBuffer.address;
    const uint64_t first = command.firstIndex;
    const uint64_t count = command.vertexCount;
    if (first > UINT64_MAX / elementSize ||
        count > UINT64_MAX / elementSize)
        return false;

    command.indexByteOffset = first * elementSize;
    command.indexByteSize = count * elementSize;
    if (command.indexByteOffset > bufferSize ||
        command.indexByteSize > bufferSize - command.indexByteOffset)
        return false;
    return true;
}

void Maxwell3DEngine::updateScissor(uint16_t method, uint32_t value) {
    if (method < MethodScissorBase) return;
    const uint16_t relative = method - MethodScissorBase;
    const uint32_t index = relative / 4;
    const uint32_t field = relative % 4;
    if (index >= scissors_.size()) return;

    Scissor& sc = scissors_[index];
    switch (field) {
        case 0: sc.enabled = (value & 1U) != 0; break;
        case 1: {
            const uint32_t minX = value & 0xFFFFU;
            const uint32_t maxX = value >> 16U;
            sc.x = static_cast<int32_t>(minX);
            sc.width = maxX >= minX ? maxX - minX : 0;
            break;
        }
        case 2: {
            const uint32_t minY = value & 0xFFFFU;
            const uint32_t maxY = value >> 16U;
            sc.y = static_cast<int32_t>(minY);
            sc.height = maxY >= minY ? maxY - minY : 0;
            break;
        }
        default: break;
    }
    sc.valid = true;
}


bool Maxwell3DEngine::updateDepthState(uint16_t method,
                                               uint32_t value) noexcept {
    if (method == MethodSetDepthTest) {
        depthState_.testEnabled = (value & 1U) != 0;
        return true;
    }
    if (method == MethodSetDepthWrite) {
        depthState_.writeEnabled = (value & 1U) != 0;
        return true;
    }
    if (method != MethodSetDepthFunc) return false;
    uint32_t operation = value;
    if (operation >= 0x200U && operation <= 0x207U)
        operation -= 0x200U;
    else if (operation >= 1U && operation <= 8U)
        operation -= 1U;
    else {
        ++ignoredMethodCount_;
        return false;
    }
    depthState_.compare = static_cast<CompareOp>(operation);
    return true;
}

void Maxwell3DEngine::updateVertexAttribute(uint16_t method,
                                             uint32_t value) noexcept {
    uint32_t index = 0;
    if (method >= MethodVertexAttributeABase &&
        method < MethodVertexAttributeABase + 16) {
        index = method - MethodVertexAttributeABase;
    } else if (method >= MethodVertexAttributeBBase &&
               method < MethodVertexAttributeBBase + 16) {
        index = 16U + method - MethodVertexAttributeBBase;
    } else {
        return;
    }

    VertexAttribute attribute{};
    attribute.index = index;
    attribute.stream = value & 0x1FU;
    attribute.active = ((value >> 6U) & 1U) == 0;
    attribute.offset = (value >> 7U) & 0x3FFFU;
    attribute.format = (value >> 21U) & 0x3FU;
    attribute.numericalType = (value >> 27U) & 0x7U;
    attribute.swapRedBlue = (value >> 31U) != 0;
    attribute.byteSize = vertexFormatByteSize(attribute.format);
    vertexAttributes_[index] = attribute;
}

void Maxwell3DEngine::updateVertexStream(uint16_t method,
                                         uint32_t value) noexcept {
    uint32_t bank = 0;
    uint16_t relative = 0;
    if (method >= MethodVertexStreamABase &&
        method < MethodVertexStreamABase + 16 * 4) {
        relative = method - MethodVertexStreamABase;
    } else if (method >= MethodVertexStreamBBase &&
               method < MethodVertexStreamBBase + 16 * 4) {
        bank = 16;
        relative = method - MethodVertexStreamBBase;
    } else {
        return;
    }

    const uint32_t slot = bank + relative / 4U;
    const uint32_t field = relative % 4U;
    VertexStreamBinding& stream = vertexStreamBindings_[slot];
    stream.slot = slot;
    switch (field) {
        case 0:
            stream.stride = value & 0xFFFU;
            stream.enabled = ((value >> 12U) & 1U) != 0;
            break;
        case 1:
            stream.address = (stream.address & 0xFFFFFFFFULL) |
                (static_cast<uint64_t>(value & 0xFFU) << 32U);
            break;
        case 2:
            stream.address = (stream.address & 0xFF00000000ULL) | value;
            break;
        case 3:
            stream.frequency = value;
            break;
        default: break;
    }
}

void Maxwell3DEngine::updateVertexStreamLimit(uint16_t method,
                                               uint32_t value) noexcept {
    uint32_t bank = 0;
    uint16_t relative = 0;
    if (method >= MethodVertexStreamLimitABase &&
        method < MethodVertexStreamLimitABase + 16 * 2) {
        relative = method - MethodVertexStreamLimitABase;
    } else if (method >= MethodVertexStreamLimitBBase &&
               method < MethodVertexStreamLimitBBase + 16 * 2) {
        bank = 16;
        relative = method - MethodVertexStreamLimitBBase;
    } else {
        return;
    }

    VertexStreamBinding& stream = vertexStreamBindings_[bank + relative / 2U];
    if ((relative % 2U) == 0) {
        stream.limitAddress = (stream.limitAddress & 0xFFFFFFFFULL) |
            (static_cast<uint64_t>(value & 0xFFU) << 32U);
    } else {
        stream.limitAddress = (stream.limitAddress & 0xFF00000000ULL) | value;
    }
    stream.limitValid = stream.limitAddress != 0;
}

void Maxwell3DEngine::captureVertexState(DrawCommand& command) const {
    command.vertexAttributes.clear();
    command.vertexStreamBindings.clear();
    for (const VertexAttribute& attribute : vertexAttributes_) {
        if (attribute.active)
            command.vertexAttributes.push_back(attribute);
    }
    for (const VertexStreamBinding& stream : vertexStreamBindings_) {
        if (stream.enabled)
            command.vertexStreamBindings.push_back(stream);
    }
}

bool Maxwell3DEngine::handle(const GpuCommandProcessor::MethodWrite& write) {
    if (write.classId != ClassFermi3D && write.classId != ClassMaxwellB)
        return true;

    if (write.method < registers_.size())
        registers_[write.method] = write.value;

    if (write.method == MethodNoOperation || write.method == MethodWaitForIdle)
        return true;

    if ((write.method >= MethodVertexAttributeABase &&
         write.method < MethodVertexAttributeABase + 16) ||
        (write.method >= MethodVertexAttributeBBase &&
         write.method < MethodVertexAttributeBBase + 16)) {
        updateVertexAttribute(write.method, write.value);
        return true;
    }
    if ((write.method >= MethodVertexStreamABase &&
         write.method < MethodVertexStreamABase + 16 * 4) ||
        (write.method >= MethodVertexStreamBBase &&
         write.method < MethodVertexStreamBBase + 16 * 4)) {
        updateVertexStream(write.method, write.value);
        return true;
    }
    if ((write.method >= MethodVertexStreamLimitABase &&
         write.method < MethodVertexStreamLimitABase + 16 * 2) ||
        (write.method >= MethodVertexStreamLimitBBase &&
         write.method < MethodVertexStreamLimitBBase + 16 * 2)) {
        updateVertexStreamLimit(write.method, write.value);
        return true;
    }

    if (write.method >= MethodViewportBase &&
        write.method < MethodViewportBase + 16 * 8) {
        updateViewport(write.method, write.value);
        return true;
    }

    if (write.method >= MethodIndexBufferA && write.method <= (0x17DC / 4)) {
        updateIndexBuffer(write.method, write.value);
        return true;
    }

    if (write.method >= MethodScissorBase &&
        write.method < MethodScissorBase + 16 * 4) {
        updateScissor(write.method, write.value);
        return true;
    }
    if (write.method == MethodSetDepthTest ||
        write.method == MethodSetDepthWrite ||
        write.method == MethodSetDepthFunc) {
        return updateDepthState(write.method, write.value);
    }

    if (write.method == MethodDrawIndex32 ||
        write.method == MethodDrawIndex16 ||
        write.method == MethodDrawIndex8) {
        DrawCommand command{};
        command.indexed = true;
        command.indexType = write.method == MethodDrawIndex32 ? IndexType::UInt32 :
            write.method == MethodDrawIndex16 ? IndexType::UInt16 : IndexType::UInt8;
        command.firstIndex = write.value & 0xFFFFU;
        command.vertexCount = (write.value >> 16U) & 0x0FFFU;
        const uint32_t topology = write.value >> 28U;
        switch (topology) {
            case 0: command.primitive = Primitive::Points; break;
            case 1: command.primitive = Primitive::Lines; break;
            case 2: command.primitive = Primitive::LineLoop; break;
            case 3: command.primitive = Primitive::LineStrip; break;
            case 4: command.primitive = Primitive::Triangles; break;
            case 5: command.primitive = Primitive::TriangleStrip; break;
            case 6: command.primitive = Primitive::TriangleFan; break;
            default:
                ++ignoredMethodCount_;
                return false;
        }
        if (command.vertexCount == 0) return true;
        command.viewport = viewports_[0];
        command.scissor = scissors_[0];
        command.depth = depthState_;
        command.indexBuffer = indexBuffer_;
        captureVertexState(command);
        if (!resolveIndexRange(command)) {
            ++ignoredMethodCount_;
            return false;
        }
        ++drawCount_;
        if (drawHandler_) drawHandler_(command);
        return true;
    }

    if (write.method == MethodDrawVertexArrayBeginEnd) {
        DrawCommand command{};
        command.firstVertex = write.value & 0xFFFFU;
        command.vertexCount = (write.value >> 16U) & 0x0FFFU;
        const uint32_t topology = write.value >> 28U;
        switch (topology) {
            case 0: command.primitive = Primitive::Points; break;
            case 1: command.primitive = Primitive::Lines; break;
            case 2: command.primitive = Primitive::LineLoop; break;
            case 3: command.primitive = Primitive::LineStrip; break;
            case 4: command.primitive = Primitive::Triangles; break;
            case 5: command.primitive = Primitive::TriangleStrip; break;
            case 6: command.primitive = Primitive::TriangleFan; break;
            default:
                ++ignoredMethodCount_;
                return false;
        }
        if (command.vertexCount == 0) return true;
        command.viewport = viewports_[0];
        command.scissor = scissors_[0];
        command.depth = depthState_;
        command.indexBuffer = indexBuffer_;
        captureVertexState(command);
        ++drawCount_;
        if (drawHandler_) drawHandler_(command);
        return true;
    }

    if (write.method == MethodDrawVertexArray) {
        if (write.value == 0) return true;
        DrawCommand command{};
        command.vertexCount = write.value;
        if (command.vertexCount == 0) return true;
        command.viewport = viewports_[0];
        command.scissor = scissors_[0];
        command.depth = depthState_;
        command.indexBuffer = indexBuffer_;
        captureVertexState(command);
        ++drawCount_;
        if (drawHandler_) drawHandler_(command);
        return true;
    }

    if (write.method == MethodClearSurface) {
        ClearCommand command{};
        command.mask = write.value & 0x3FU;
        command.colorTarget = (write.value >> 6U) & 0xFU;
        if (command.mask != 0) {
            ++clearCount_;
            if (clearHandler_) clearHandler_(command);
        }
        return true;
    }

    ++ignoredMethodCount_;
    return true;
}

const Maxwell3DEngine::Viewport& Maxwell3DEngine::viewport(uint32_t index) const noexcept {
    static const Viewport invalid{};
    return index < viewports_.size() ? viewports_[index] : invalid;
}

const Maxwell3DEngine::Scissor& Maxwell3DEngine::scissor(uint32_t index) const noexcept {
    static const Scissor invalid{};
    return index < scissors_.size() ? scissors_[index] : invalid;
}

} // namespace nosso
