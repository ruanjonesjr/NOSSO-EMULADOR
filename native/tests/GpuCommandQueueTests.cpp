#include "GpuCommandQueue.hpp"

#include <array>
#include <cstdlib>
#include <iostream>

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

void testExecuteFromGpuMemory() {
    nosso::GpuAddressSpace memory;
    nosso::GpuCommandProcessor processor;
    nosso::GpuCommandQueue queue(memory, processor);
    require(memory.map(0x80000, 0x1000,
                       nosso::GpuMemoryPermission::ReadWrite),
            "map GPU pushbuffer storage");
    const std::array<uint32_t, 3> pushbuffer{{
        (1U << 29U) | (2U << 16U) | 0x80U, 0x13572468U, 0x24681357U
    }};
    require(memory.write(0x80040, pushbuffer.data(), sizeof(pushbuffer)),
            "write pushbuffer to GPU memory");
    const auto result = queue.submit(0x80040, pushbuffer.size());
    require(result.success, "execute pushbuffer from GPU address");
    require(processor.registerValue(0, 0x80) == pushbuffer[1] &&
            processor.registerValue(0, 0x81) == pushbuffer[2],
            "commands reached method registers");
}

void testQueueFaultsAndLimits() {
    nosso::GpuAddressSpace memory;
    nosso::GpuCommandProcessor processor;
    nosso::GpuCommandQueue queue(memory, processor);
    auto result = queue.submit(0x90000, 1);
    require(!result.success && result.memoryFault,
            "unmapped pushbuffer produces memory fault");
    result = queue.submit(0x90000, 0);
    require(!result.success && !result.memoryFault,
            "empty pushbuffer rejected before memory access");
    result = queue.submit(0x90000,
        nosso::GpuCommandQueue::MaxPushbufferWords + 1);
    require(!result.success && !result.memoryFault,
            "oversized pushbuffer rejected");
}
}

int main() {
    testExecuteFromGpuMemory();
    testQueueFaultsAndLimits();
    std::cout << "GPU command queue tests passed\n";
    return 0;
}
