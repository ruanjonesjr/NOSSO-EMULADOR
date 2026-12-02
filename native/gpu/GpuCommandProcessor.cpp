#include "GpuCommandProcessor.hpp"

#include <utility>

namespace nosso {

GpuCommandProcessor::GpuCommandProcessor() = default;

void GpuCommandProcessor::reset() noexcept {
    for (auto& channel : registers_) channel.fill(0);
    boundClasses_.fill(0);
    submittedWords_ = 0;
    submittedMethods_ = 0;
}

void GpuCommandProcessor::setMethodHandler(MethodHandler handler) {
    handler_ = std::move(handler);
}

uint32_t GpuCommandProcessor::registerValue(uint8_t subchannel,
                                             uint16_t method) const noexcept {
    if (subchannel >= SubchannelCount || method >= RegisterCount) return 0;
    return registers_[subchannel][method];
}

uint32_t GpuCommandProcessor::boundClass(uint8_t subchannel) const noexcept {
    return subchannel < SubchannelCount ? boundClasses_[subchannel] : 0;
}

bool GpuCommandProcessor::writeMethod(uint8_t subchannel, uint16_t method,
                                      uint32_t value) {
    if (subchannel >= SubchannelCount || method >= RegisterCount) return false;
    const uint32_t classId = method == 0 ? value : boundClasses_[subchannel];
    const MethodWrite write{subchannel, method, value, classId};
    if (handler_ && !handler_(write)) return false;
    registers_[subchannel][method] = value;
    if (method == 0) boundClasses_[subchannel] = value;
    ++submittedMethods_;
    return true;
}

GpuCommandProcessor::SubmitResult GpuCommandProcessor::submit(
        const uint32_t* words, std::size_t wordCount) {
    SubmitResult result{};
    if (wordCount != 0 && words == nullptr) {
        result.error = "null pushbuffer";
        return result;
    }

    std::size_t cursor = 0;
    while (cursor < wordCount) {
        const uint32_t header = words[cursor++];
        ++submittedWords_;

        // FIFO_DMA headers use SEC_OP in bits 31:29, a dword method
        // address in bits 12:0, subchannel in bits 15:13, and count/data
        // in bits 28:16. A zero word is the universal NOP.
        if (header == 0) continue;

        const uint32_t opcode = header >> 29U;
        const uint16_t method = static_cast<uint16_t>(header & 0x1FFFU);
        const uint8_t subchannel = static_cast<uint8_t>((header >> 13U) & 7U);
        const uint32_t count = (header >> 16U) & 0x1FFFU;
        ++result.packets;

        if (opcode == static_cast<uint32_t>(PacketKind::EndSegment)) {
            result.success = true;
            return result;
        }

        if (opcode == static_cast<uint32_t>(PacketKind::Immediate)) {
            const uint32_t value = count;
            if (!writeMethod(subchannel, method, value)) {
                result.faultWord = header;
                result.error = "immediate method rejected";
                return result;
            }
            ++result.methods;
            continue;
        }

        const bool incrementing =
                opcode == static_cast<uint32_t>(PacketKind::Incrementing);
        const bool nonIncrementing =
                opcode == static_cast<uint32_t>(PacketKind::NonIncrementing);
        const bool incrementOnce =
                opcode == static_cast<uint32_t>(PacketKind::IncrementOnce);
        if (!incrementing && !nonIncrementing && !incrementOnce) {
            result.faultWord = header;
            result.error = "unsupported FIFO_DMA control opcode";
            return result;
        }
        if (count > wordCount - cursor) {
            result.faultWord = header;
            result.error = "truncated pushbuffer packet";
            return result;
        }

        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t value = words[cursor++];
            ++submittedWords_;

            // ONE_INC advances from the initial method to the next method
            // once; the rest of the payload is streamed to that next method.
            const uint32_t target = incrementing
                    ? static_cast<uint32_t>(method) + i
                    : incrementOnce
                        ? static_cast<uint32_t>(method) + (i == 0 ? 0U : 1U)
                        : static_cast<uint32_t>(method);
            if (target >= RegisterCount ||
                !writeMethod(subchannel, static_cast<uint16_t>(target), value)) {
                result.faultWord = header;
                result.error = "method write rejected";
                return result;
            }
            ++result.methods;
        }
    }

    result.success = true;
    return result;
}

} // namespace nosso
