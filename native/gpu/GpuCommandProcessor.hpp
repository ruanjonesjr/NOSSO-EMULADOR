#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace nosso {

// Decoder for the Tegra pushbuffer packet format used by the guest GPU.
// It deliberately stops at method dispatch: Maxwell register semantics and
// Vulkan command translation are implemented by later engine-specific layers.
class GpuCommandProcessor final {
public:
    static constexpr std::size_t SubchannelCount = 8;
    static constexpr std::size_t RegisterCount = 0x2000;

    enum class PacketKind : uint8_t {
        Incrementing = 0,
        NonIncrementing = 1,
        Immediate = 2
    };

    struct MethodWrite {
        uint8_t subchannel{0};
        uint16_t method{0};
        uint32_t value{0};
    };

    using MethodHandler = std::function<bool(const MethodWrite&)>;

    struct SubmitResult {
        std::size_t packets{0};
        std::size_t methods{0};
        bool success{false};
        uint32_t faultWord{0};
        const char* error{nullptr};
    };

    GpuCommandProcessor();

    void reset() noexcept;
    void setMethodHandler(MethodHandler handler);
    SubmitResult submit(const uint32_t* words, std::size_t wordCount);

    uint32_t registerValue(uint8_t subchannel, uint16_t method) const noexcept;
    uint64_t submittedWords() const noexcept { return submittedWords_; }
    uint64_t submittedMethods() const noexcept { return submittedMethods_; }

private:
    bool writeMethod(uint8_t subchannel, uint16_t method, uint32_t value);

    std::array<std::array<uint32_t, RegisterCount>, SubchannelCount> registers_{};
    MethodHandler handler_{};
    uint64_t submittedWords_{0};
    uint64_t submittedMethods_{0};
};

} // namespace nosso
