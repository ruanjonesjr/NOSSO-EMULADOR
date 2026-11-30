#pragma once

#include "KernelObject.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>

namespace nosso::hle {

class HandleTable final {
public:
    using Handle = uint32_t;

    Handle insert(std::shared_ptr<KernelObject> object);
    std::shared_ptr<KernelObject> get(Handle handle) const;

    template <typename T>
    std::shared_ptr<T> getAs(Handle handle) const {
        return std::dynamic_pointer_cast<T>(get(handle));
    }
    bool close(Handle handle);
    void clear() noexcept;
    size_t size() const noexcept;

private:
    mutable std::mutex mutex_;
    std::unordered_map<Handle, std::shared_ptr<KernelObject>> objects_;
    Handle nextHandle_{1};
};

} // namespace nosso::hle
