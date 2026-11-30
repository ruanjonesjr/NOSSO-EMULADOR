#include "SvcDispatcher.hpp"

#include <utility>

namespace nosso::hle {

bool SvcDispatcher::registerHandler(uint32_t svcId, Handler handler) {
    if (!handler || handlers_.find(svcId) != handlers_.end()) return false;
    handlers_.emplace(svcId, std::move(handler));
    return true;
}

bool SvcDispatcher::unregisterHandler(uint32_t svcId) {
    return handlers_.erase(svcId) == 1;
}

SvcResult SvcDispatcher::dispatch(uint32_t svcId, SvcContext& context) const {
    const auto it = handlers_.find(svcId);
    if (it == handlers_.end()) return SvcResult::NotImplemented;
    return it->second(context);
}

void SvcDispatcher::clear() noexcept {
    handlers_.clear();
}

size_t SvcDispatcher::handlerCount() const noexcept {
    return handlers_.size();
}

} // namespace nosso::hle
