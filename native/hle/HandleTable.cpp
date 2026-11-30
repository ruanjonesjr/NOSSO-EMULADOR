#include "HandleTable.hpp"

#include <limits>

namespace nosso::hle {

HandleTable::Handle HandleTable::insert(std::shared_ptr<KernelObject> object) {
    if (!object) return 0;
    std::lock_guard<std::mutex> lock(mutex_);
    for (uint64_t attempts = 0; attempts < std::numeric_limits<Handle>::max() - 1ULL; ++attempts) {
        Handle candidate = nextHandle_++;
        if (nextHandle_ == 0) nextHandle_ = 1;
        if (candidate != 0 && objects_.find(candidate) == objects_.end()) {
            objects_.emplace(candidate, std::move(object));
            return candidate;
        }
    }
    return 0;
}

std::shared_ptr<KernelObject> HandleTable::get(Handle handle) const {
    if (handle == 0) return {};
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = objects_.find(handle);
    return it == objects_.end() ? std::shared_ptr<KernelObject>{} : it->second;
}

bool HandleTable::close(Handle handle) {
    if (handle == 0) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    return objects_.erase(handle) == 1;
}

void HandleTable::clear() noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    objects_.clear();
}

size_t HandleTable::size() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return objects_.size();
}

} // namespace nosso::hle
