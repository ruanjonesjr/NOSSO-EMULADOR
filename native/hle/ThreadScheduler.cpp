#include "ThreadScheduler.hpp"

#include <algorithm>
#include <iterator>

namespace nosso::hle {

KernelThread::KernelThread(uint64_t id, int32_t priority, const GuestCpuContext& context) noexcept
    : KernelObject(KernelObjectType::Thread), id_(id), priority_(priority), context_(context) {}

std::shared_ptr<KernelThread> ThreadScheduler::create(int32_t priority, const GuestCpuContext& context) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (nextId_ == 0) return {};
    const uint64_t id = nextId_++;
    auto thread = std::make_shared<KernelThread>(id, priority, context);
    thread->setState(GuestThreadState::Ready);
    threads_.emplace(id, thread);
    readyQueue_.push_back(id);
    return thread;
}

std::shared_ptr<KernelThread> ThreadScheduler::find(uint64_t id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = threads_.find(id);
    return it == threads_.end() ? std::shared_ptr<KernelThread>{} : it->second;
}

std::shared_ptr<KernelThread> ThreadScheduler::scheduleNext() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (runningId_ != 0) {
        const auto current = threads_.find(runningId_);
        if (current != threads_.end() && current->second->state() == GuestThreadState::Running) {
            current->second->setState(GuestThreadState::Ready);
            readyQueue_.push_back(runningId_);
        }
        runningId_ = 0;
    }

    readyQueue_.erase(
        std::remove_if(readyQueue_.begin(), readyQueue_.end(), [this](uint64_t id) {
            const auto it = threads_.find(id);
            return it == threads_.end() || it->second->state() != GuestThreadState::Ready;
        }),
        readyQueue_.end());

    if (readyQueue_.empty()) return {};

    auto best = readyQueue_.begin();
    for (auto it = std::next(readyQueue_.begin()); it != readyQueue_.end(); ++it) {
        if (threads_.at(*it)->priority() < threads_.at(*best)->priority()) best = it;
    }
    const uint64_t id = *best;
    readyQueue_.erase(best);
    auto selected = threads_.at(id);
    selected->setState(GuestThreadState::Running);
    runningId_ = id;
    return selected;
}

bool ThreadScheduler::yield(uint64_t id) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = threads_.find(id);
    if (it == threads_.end() || it->second->state() != GuestThreadState::Running || runningId_ != id) return false;
    it->second->setState(GuestThreadState::Ready);
    readyQueue_.push_back(id);
    runningId_ = 0;
    return true;
}

bool ThreadScheduler::setWaiting(uint64_t id) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = threads_.find(id);
    if (it == threads_.end() || it->second->state() == GuestThreadState::Terminated) return false;
    it->second->setState(GuestThreadState::Waiting);
    readyQueue_.erase(std::remove(readyQueue_.begin(), readyQueue_.end(), id), readyQueue_.end());
    if (runningId_ == id) runningId_ = 0;
    return true;
}

bool ThreadScheduler::wake(uint64_t id) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = threads_.find(id);
    if (it == threads_.end() || it->second->state() != GuestThreadState::Waiting) return false;
    it->second->setState(GuestThreadState::Ready);
    readyQueue_.push_back(id);
    return true;
}

bool ThreadScheduler::terminate(uint64_t id) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = threads_.find(id);
    if (it == threads_.end() || it->second->state() == GuestThreadState::Terminated) return false;
    it->second->setState(GuestThreadState::Terminated);
    readyQueue_.erase(std::remove(readyQueue_.begin(), readyQueue_.end(), id), readyQueue_.end());
    if (runningId_ == id) runningId_ = 0;
    return true;
}

void ThreadScheduler::reset() noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    threads_.clear();
    readyQueue_.clear();
    runningId_ = 0;
    nextId_ = 1;
}

size_t ThreadScheduler::threadCount() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return threads_.size();
}

} // namespace nosso::hle
