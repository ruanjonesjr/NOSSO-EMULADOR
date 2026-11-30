#pragma once

#include "KernelObject.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

namespace nosso::hle {

struct IpcMessage {
    std::vector<uint8_t> payload;
    std::vector<std::shared_ptr<KernelObject>> objects;
};

// In-process, bounded message channel used as the foundation for HLE sessions.
// It deliberately does not encode Horizon IPC headers or claim ABI compatibility.
class KernelSession final : public KernelObject {
public:
    static constexpr size_t MaxPayloadSize = 1024U * 1024U;
    static constexpr size_t MaxTransferredObjects = 64;
    static constexpr size_t MaxQueuedMessages = 64;

    static std::pair<std::shared_ptr<KernelSession>, std::shared_ptr<KernelSession>> createPair();

    bool send(IpcMessage message);
    bool receive(IpcMessage& message);
    bool close() noexcept;
    bool isClosed() const noexcept;
    size_t pendingMessages() const noexcept;

private:
    struct Channel {
        mutable std::mutex mutex;
        std::array<std::deque<IpcMessage>, 2> inboxes;
        std::array<bool, 2> closed{{false, false}};
    };

    KernelSession(std::shared_ptr<Channel> channel, uint8_t side) noexcept;

    std::shared_ptr<Channel> channel_;
    uint8_t side_{0};
};

} // namespace nosso::hle
