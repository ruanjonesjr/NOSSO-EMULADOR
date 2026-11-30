#pragma once

#include <cstdint>

namespace nosso::hle {

enum class KernelObjectType : uint8_t {
    Unknown,
    Event,
    Mutex,
    Thread,
    SharedMemory,
    TransferMemory,
    Session,
    Process
};

class KernelObject {
public:
    explicit KernelObject(KernelObjectType type) noexcept : type_(type) {}
    virtual ~KernelObject() = default;
    KernelObjectType type() const noexcept { return type_; }

private:
    KernelObjectType type_;
};

} // namespace nosso::hle
