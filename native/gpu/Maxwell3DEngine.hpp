#pragma once

#include "GpuCommandProcessor.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

namespace nosso {

// First Maxwell 3D method interpreter. Method numbers are byte offsets / 4,
// as used by the NV9097/NVB197 class headers.
class Maxwell3DEngine final {
public:
    static constexpr uint32_t ClassFermi3D = 0x9097;
    static constexpr uint32_t ClassMaxwellB = 0xB197;

    enum class Primitive : uint8_t {
        Points, Lines, LineStrip, Triangles, TriangleStrip, TriangleFan, LineLoop
    };

    struct Viewport {
        float x{0}, y{0}, width{0}, height{0};
        float minDepth{0}, maxDepth{1};
        float scaleX{0}, scaleY{0}, scaleZ{0};
        float offsetX{0}, offsetY{0}, offsetZ{0};
        bool valid{false};
    };
    struct Scissor {
        int32_t x{0}, y{0};
        uint32_t width{0}, height{0};
        bool enabled{false};
        bool valid{false};
    };
    enum class CompareOp : uint8_t { Never, Less, Equal, LessOrEqual, Greater, NotEqual, GreaterOrEqual, Always };
    struct DepthState {
        bool testEnabled{false};
        bool writeEnabled{false};
        CompareOp compare{CompareOp::LessOrEqual};
    };
    enum class IndexType : uint8_t { None, UInt8, UInt16, UInt32 };
    struct IndexBuffer {
        uint64_t address{0};
        uint64_t limitAddress{0};
        uint32_t first{0};
        IndexType type{IndexType::None};
        bool valid{false};
    };
    struct VertexAttribute {
        uint32_t index{0};
        uint32_t stream{0};
        uint32_t offset{0};
        uint32_t format{0};
        uint32_t numericalType{0};
        uint32_t byteSize{0};
        bool active{false};
        bool swapRedBlue{false};
    };
    struct VertexStreamBinding {
        uint32_t slot{0};
        uint64_t address{0};
        uint64_t limitAddress{0};
        uint32_t stride{0};
        uint32_t frequency{0};
        bool enabled{false};
        bool limitValid{false};
    };
    struct VertexStream {
        uint32_t slot{0};
        uint32_t firstVertex{0};
        uint32_t stride{0};
        std::vector<uint8_t> data{};
    };
    struct RenderVertex {
        std::array<float, 4> position{{0, 0, 0, 1}};
        std::array<float, 4> color{{1, 1, 1, 1}};
        std::array<float, 4> normal{{0, 0, 1, 0}};
        std::array<float, 4> texcoord{{0, 0, 0, 1}};
    };
    struct DrawCommand {
        bool indexed{false};
        IndexType indexType{IndexType::None};
        Primitive primitive{Primitive::Triangles};
        uint32_t firstVertex{0};
        uint32_t firstIndex{0};
        uint32_t vertexCount{0};
        uint32_t instanceCount{1};
        Viewport viewport{};
        Scissor scissor{};
        DepthState depth{};
        IndexBuffer indexBuffer{};
        uint64_t indexByteOffset{0};
        uint64_t indexByteSize{0};
        std::vector<uint8_t> indexData{};
        // Host-side index values decoded from the fetched little-endian GPU bytes.
        std::vector<uint32_t> decodedIndices{};
        // Canonical list topology prepared from the Maxwell primitive mode.
        Primitive assembledPrimitive{Primitive::Triangles};
        std::vector<uint32_t> assembledIndices{};
        // Vertex bytes fetched by the GPU runtime for this draw.
        std::vector<VertexStream> vertexStreams{};
        std::vector<VertexAttribute> vertexAttributes{};
        std::vector<VertexStreamBinding> vertexStreamBindings{};
        bool vertexFetchFault{false};
        bool vertexDecodeFault{false};
        // Expanded draw-order attributes: [vertex][attribute][xyzw].
        std::vector<std::array<float, 4>> decodedVertexAttributes{};
        // Position plus optional attribute-1 color for the Vulkan bridge.
        std::vector<RenderVertex> renderVertices{};
        Primitive renderPrimitive{Primitive::Triangles};
        bool renderPacketValid{false};
    };
    struct ClearCommand {
        uint32_t mask{0};
        uint32_t colorTarget{0};
    };

    using DrawHandler = std::function<void(const DrawCommand&)>;
    using ClearHandler = std::function<void(const ClearCommand&)>;

    void reset() noexcept;
    void setDrawHandler(DrawHandler handler);
    void setClearHandler(ClearHandler handler);
    bool handle(const GpuCommandProcessor::MethodWrite& write);

    const Viewport& viewport(uint32_t index = 0) const noexcept;
    const Scissor& scissor(uint32_t index = 0) const noexcept;
    uint64_t drawCount() const noexcept { return drawCount_; }
    uint64_t clearCount() const noexcept { return clearCount_; }
    uint64_t ignoredMethodCount() const noexcept { return ignoredMethodCount_; }

private:
    static float asFloat(uint32_t bits) noexcept;
    void updateViewport(uint16_t method, uint32_t value);
    void updateScissor(uint16_t method, uint32_t value);
    void updateDepthState(uint16_t method, uint32_t value) noexcept;
    void updateIndexBuffer(uint16_t method, uint32_t value);
    bool resolveIndexRange(DrawCommand& command) const noexcept;
    void updateVertexAttribute(uint16_t method, uint32_t value) noexcept;
    void updateVertexStream(uint16_t method, uint32_t value) noexcept;
    void updateVertexStreamLimit(uint16_t method, uint32_t value) noexcept;
    void captureVertexState(DrawCommand& command) const;

    std::array<uint32_t, 0x2000> registers_{};
    std::array<Viewport, 16> viewports_{};
    std::array<Scissor, 16> scissors_{};
    std::array<VertexAttribute, 32> vertexAttributes_{};
    std::array<VertexStreamBinding, 32> vertexStreamBindings_{};
    IndexBuffer indexBuffer_{};
    DepthState depthState_{};
    DrawHandler drawHandler_{};
    ClearHandler clearHandler_{};
    uint64_t drawCount_{0};
    uint64_t clearCount_{0};
    uint64_t ignoredMethodCount_{0};
};

} // namespace nosso
