#pragma once

#include "GuestMemory.hpp"

#include <array>
#include <cstdint>
#include <functional>

namespace nosso {

enum class CpuStopReason : uint8_t {
    BudgetExhausted,
    SupervisorCall,
    Breakpoint,
    InvalidInstruction,
    MemoryFault
};

struct CpuContext {
    std::array<uint64_t, 31> x{};
    std::array<uint64_t, 32> fp{};
    uint64_t pc{0};
    uint64_t sp{0};
    bool n{false};
    bool z{false};
    bool c{false};
    bool v{false};
};

struct CpuRunResult {
    CpuStopReason reason{CpuStopReason::BudgetExhausted};
    uint64_t instructions{0};
    uint32_t exceptionCode{0};
};

class Aarch64Cpu final {
public:
    using SupervisorCallHandler = std::function<bool(uint32_t, CpuContext&)>;
    std::array<uint64_t, 31> x{};
    std::array<uint64_t, 32> fp{};
    uint64_t pc{0};
    uint64_t sp{0};
    bool n{false}, z{false}, c{false}, v{false};

    CpuRunResult run(GuestMemory& memory, uint64_t instructionBudget);
    CpuRunResult run(GuestMemory& memory, uint64_t instructionBudget,
                     const SupervisorCallHandler& supervisorCallHandler);
    void reset(uint64_t entryPoint, uint64_t stackPointer = 0) noexcept;
    CpuContext saveContext() const noexcept;
    void loadContext(const CpuContext& context) noexcept;

private:
    bool execute(uint32_t instruction, GuestMemory& memory, CpuRunResult& result,
                 const SupervisorCallHandler* supervisorCallHandler);
    bool conditionPassed(uint8_t condition) const noexcept;
};

} // namespace nosso
