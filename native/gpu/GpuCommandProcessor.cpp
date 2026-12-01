#include "GpuCommandProcessor.hpp"

#include <utility>

namespace nosso {

GpuCommandProcessor::GpuCommandProcessor() = default;

void GpuCommandProcessor::reset() noexcept {
    for (auto& channel : registers_) channel.fill(0);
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

bool GpuCommandProcessor::writeMethod(uint8_t subchannel, uint16_t method,
                                      uint32_t value) {
    if (subchannel >= SubchannelCount || method >= RegisterCount) return false;
    const MethodWrite write{subchannel, method, value};
    if (handler_ && !handler_(write)) return false;
    registers_[subchannel][method] = value;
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
        const uint32_t opcode = header >> 29U;
        const uint16_t method = static_cast<uint16_t>(header & 0x1FFFU);
        const uint8_t subchannel = static_cast<uint8_t>((header >> 13U) & 7U);
        const uint32_t count = (header >> 16U) & 0x1FFFU;
        ++result.packets;

        if (opcode == static_cast<uint32_t>(PacketKind::Immediate)) {
            const uint32_t value = (header >> 16U) & 0x1FFFU;
            if (!writeMethod(subchannel, method, value)) {
                result.faultWord = header;
                result.error = "immediate method rejected";
                return result;
            }
            ++result.methods;
            continue;
        }

        if (opcode != static_cast<uint32_t>(PacketKind::Incrementing) &&
            opcode != static_cast<uint32_t>(PacketKind::NonIncrementing)) {
            result.faultWord = header;
            result.error = "unsupported pushbuffer opcode";
            return result;
        }
        if (count > wordCount - cursor) {
            result.faultWord = header;
            result.error = "truncated pushbuffer packet";
            return result;
        }
        if (count != 0 && method >= RegisterCount) {
            result.faultWord = header;
            result.error = "method address out of range";
            return result;
        }

        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t value = words[cursor++];
            ++submittedWords_;
            const uint32_t target = opcode ==
                    static_cast<uint32_t>(PacketKind::Incrementing)
                    ? static_cast<uint32_t>(method) + i : method;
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
