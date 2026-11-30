#include "KernelSession.hpp"

#include <utility>

namespace nosso::hle {

KernelSession::KernelSession(std::shared_ptr<Channel> channel, uint8_t side) noexcept
    : KernelObject(KernelObjectType::Session),
      channel_(std::move(channel)),
      side_(side) {}

std::pair<std::shared_ptr<KernelSession>, std::shared_ptr<KernelSession>>
KernelSession::createPair() {
    auto channel = std::make_shared<Channel>();
    return {
        std::shared_ptr<KernelSession>(new KernelSession(channel, 0)),
        std::shared_ptr<KernelSession>(new KernelSession(std::move(channel), 1))
    };
}

bool KernelSession::send(IpcMessage message) {
    if (message.payload.size() > MaxPayloadSize ||
        message.objects.size() > MaxTransferredObjects) return false;

    std::lock_guard<std::mutex> lock(channel_->mutex);
    const uint8_t peer = static_cast<uint8_t>(1U - side_);
    if (channel_->closed[side_] || channel_->closed[peer] ||
        channel_->inboxes[peer].size() >= MaxQueuedMessages) return false;
    channel_->inboxes[peer].push_back(std::move(message));
    return true;
}

bool KernelSession::receive(IpcMessage& message) {
    std::lock_guard<std::mutex> lock(channel_->mutex);
    auto& inbox = channel_->inboxes[side_];
    if (inbox.empty()) return false;
    message = std::move(inbox.front());
    inbox.pop_front();
    return true;
}

bool KernelSession::close() noexcept {
    std::lock_guard<std::mutex> lock(channel_->mutex);
    if (channel_->closed[side_]) return false;
    channel_->closed[side_] = true;
    return true;
}

bool KernelSession::isClosed() const noexcept {
    std::lock_guard<std::mutex> lock(channel_->mutex);
    return channel_->closed[side_];
}

size_t KernelSession::pendingMessages() const noexcept {
    std::lock_guard<std::mutex> lock(channel_->mutex);
    return channel_->inboxes[side_].size();
}

} // namespace nosso::hle
