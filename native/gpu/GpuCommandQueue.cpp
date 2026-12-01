#include "GpuCommandQueue.hpp"

#include <vector>

namespace nosso {

GpuCommandQueue::GpuCommandQueue(GpuAddressSpace& addressSpace,
                                 GpuCommandProcessor& commandProcessor) noexcept
    : addressSpace_(addressSpace), commandProcessor_(commandProcessor) {}

GpuCommandQueue::QueueResult GpuCommandQueue::submit(
        uint64_t gpuAddress, std::size_t wordCount) {
    QueueResult result{};
    if (wordCount == 0 || wordCount > MaxPushbufferWords) {
        result.error = "pushbuffer word count out of range";
        return result;
    }

    std::vector<uint32_t> words;
    if (!addressSpace_.readWords(gpuAddress, words, wordCount)) {
        result.memoryFault = true;
        result.error = "GPU pushbuffer memory read failed";
        return result;
    }

    result.commandResult = commandProcessor_.submit(words.data(), words.size());
    if (!result.commandResult.success) {
        result.error = result.commandResult.error != nullptr
            ? result.commandResult.error : "GPU command processor rejected pushbuffer";
        return result;
    }

    result.success = true;
    return result;
}

} // namespace nosso
