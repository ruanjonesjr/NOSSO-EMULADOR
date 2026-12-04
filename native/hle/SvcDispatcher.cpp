#include "SvcDispatcher.hpp"

#include <utility>

namespace nosso::hle {
namespace {
constexpr uint32_t SvcOpcodeMask = 0xFFE0001FU;
constexpr uint32_t SvcOpcode = 0xD4000001U;
constexpr uint32_t SvcImmediateMask = 0xFFFFU;
}

bool SvcDispatcher::registerHandler(uint32_t svcId, Handler handler) {
    if (!handler) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    if (handlers_.find(svcId) != handlers_.end()) return false;
    handlers_.emplace(svcId, std::move(handler));
    return true;
}

bool SvcDispatcher::unregisterHandler(uint32_t svcId) {
    std::lock_guard<std::mutex> lock(mutex_);
    return handlers_.erase(svcId) == 1;
}

SvcResult SvcDispatcher::dispatch(uint32_t svcId, SvcContext& context) const {
    Handler handler;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = handlers_.find(svcId);
        if (it == handlers_.end()) return SvcResult::NotImplemented;
        handler = it->second;
    }

    // Never execute host callbacks while holding the registry lock: an HLE
    // service may register or remove services as part of its own operation.
    try {
        return handler(context);
    } catch (...) {
        // Exceptions must not unwind through the emulated CPU execution loop.
        return SvcResult::InvalidCall;
    }
}

SvcResult SvcDispatcher::dispatchInstruction(uint32_t instruction, SvcContext& context) const {
    if ((instruction & SvcOpcodeMask) != SvcOpcode) return SvcResult::InvalidCall;
    const uint32_t svcId = (instruction >> 5U) & SvcImmediateMask;
    return dispatch(svcId, context);
}

void SvcDispatcher::clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    handlers_.clear();
}

size_t SvcDispatcher::handlerCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return handlers_.size();
}

} // namespace nosso::hle
