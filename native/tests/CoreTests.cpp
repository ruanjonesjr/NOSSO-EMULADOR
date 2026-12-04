#include "Aarch64Cpu.hpp"
#include "GuestMemory.hpp"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

void testScalarFloatingPoint() {
    nosso::GuestMemory memory;
    require(memory.map(0xC000, nosso::GuestMemory::PageSize,
                       nosso::MemoryPermission::ReadWrite), "map scalar FP code");
    const std::array<uint32_t, 8> code{{
        0x1E270020U, // FMOV S0, W1
        0x1E270042U, // FMOV S2, W2
        0x1E222803U, // FADD S3, S0, S2
        0x1E220804U, // FMUL S4, S0, S2
        0x1E221805U, // FDIV S5, S0, S2
        0x1E223806U, // FSUB S6, S0, S2
        0x1E260067U, // FMOV W7, S3
        0xD503201FU  // NOP
    }};
    require(memory.write(0xC000, code.data(), sizeof(code)), "write scalar FP code");
    require(memory.protect(0xC000, nosso::GuestMemory::PageSize,
                           nosso::MemoryPermission::ReadExecute), "protect scalar FP code");
    nosso::Aarch64Cpu cpu;
    cpu.reset(0xC000);
    const float a = 6.0F, b = 2.0F;
    std::memcpy(&cpu.x[1], &a, sizeof(a));
    std::memcpy(&cpu.x[2], &b, sizeof(b));
    const auto run = cpu.run(memory, code.size());
    require(run.reason == nosso::CpuStopReason::BudgetExhausted,
            "scalar FP instruction slice completes");
    float add = 0.0F, mul = 0.0F, div = 0.0F, sub = 0.0F;
    std::memcpy(&add, &cpu.fp[3], sizeof(add));
    std::memcpy(&mul, &cpu.fp[4], sizeof(mul));
    std::memcpy(&div, &cpu.fp[5], sizeof(div));
    std::memcpy(&sub, &cpu.fp[6], sizeof(sub));
    require(add == 8.0F && mul == 12.0F && div == 3.0F && sub == 4.0F,
            "scalar FP arithmetic results");
    require(cpu.x[7] == 0x41000000U, "FMOV transfers scalar FP bit pattern to W register");
}

void testScalarFloatingPointLoadStore() {
    nosso::GuestMemory memory;
    require(memory.map(0xD000, nosso::GuestMemory::PageSize,
                       nosso::MemoryPermission::ReadWrite), "map FP load/store code");
    const std::array<uint32_t, 4> code{{
        0xBD000020U, // STR S0, [X1]
        0xBD400022U, // LDR S2, [X1]
        0xFD000024U, // STR D4, [X1]
        0xFD400026U  // LDR D6, [X1]
    }};
    require(memory.write(0xD000, code.data(), sizeof(code)), "write FP load/store code");
    require(memory.protect(0xD000, nosso::GuestMemory::PageSize,
                           nosso::MemoryPermission::ReadExecute), "protect FP load/store code");
    nosso::Aarch64Cpu cpu;
    cpu.reset(0xD000);
    const float single = 3.25F;
    const double dbl = 9.5;
    std::memcpy(&cpu.fp[0], &single, sizeof(single));
    std::memcpy(&cpu.fp[4], &dbl, sizeof(dbl));
    cpu.x[1] = 0xE000;
    require(memory.map(0xE000, nosso::GuestMemory::PageSize,
                       nosso::MemoryPermission::ReadWrite), "map FP data page");
    const auto run = cpu.run(memory, code.size());
    require(run.reason == nosso::CpuStopReason::BudgetExhausted,
            "FP load/store instruction slice completes");
    float loadedSingle = 0.0F;
    double loadedDouble = 0.0;
    std::memcpy(&loadedSingle, &cpu.fp[2], sizeof(loadedSingle));
    std::memcpy(&loadedDouble, &cpu.fp[6], sizeof(loadedDouble));
    require(loadedSingle == single, "scalar S STR/LDR round trip");
    require(loadedDouble == dbl, "scalar D STR/LDR round trip");
}

void testFloatingPointRegisterPairTransfers() {
    nosso::GuestMemory memory;
    require(memory.map(0xD000, nosso::GuestMemory::PageSize,
                       nosso::MemoryPermission::ReadWrite), "map FP pair code");
    require(memory.map(0xE000, nosso::GuestMemory::PageSize,
                       nosso::MemoryPermission::ReadWrite), "map FP pair data");
    const std::array<uint32_t, 2> code{{
        0x6D000440U, // STP D0, D1, [X2]
        0x6D400C44U  // LDP D4, D3, [X2]
    }};
    require(memory.write(0xD000, code.data(), sizeof(code)), "write FP pair code");
    require(memory.protect(0xD000, nosso::GuestMemory::PageSize,
                           nosso::MemoryPermission::ReadExecute), "protect FP pair code");
    nosso::Aarch64Cpu cpu;
    cpu.reset(0xD000);
    cpu.x[2] = 0xE000;
    cpu.fp[0] = 0x0123456789ABCDEFULL;
    cpu.fp[1] = 0xFEDCBA9876543210ULL;
    const auto run = cpu.run(memory, code.size());
    require(run.reason == nosso::CpuStopReason::BudgetExhausted,
            "FP pair transfer sequence completes");
    require(cpu.fp[4] == cpu.fp[0] && cpu.fp[3] == cpu.fp[1],
            "STP/LDP D pair preserves both FP registers");
}

void testScalarFloatingPointCompare() {
    const std::array<uint32_t, 3> code{{
        0x1E270020U, // FMOV S0, W1
        0x1E270042U, // FMOV S2, W2
        0x1E222000U  // FCMP S0, S2
    }};
    const auto runCompare = [&code](float left, float right) {
        nosso::GuestMemory memory;
        require(memory.map(0xF000, nosso::GuestMemory::PageSize,
                           nosso::MemoryPermission::ReadWrite), "map FCMP code");
        require(memory.write(0xF000, code.data(), sizeof(code)), "write FCMP code");
        require(memory.protect(0xF000, nosso::GuestMemory::PageSize,
                               nosso::MemoryPermission::ReadExecute), "protect FCMP code");
        nosso::Aarch64Cpu cpu;
        cpu.reset(0xF000);
        std::memcpy(&cpu.x[1], &left, sizeof(left));
        std::memcpy(&cpu.x[2], &right, sizeof(right));
        const auto result = cpu.run(memory, code.size());
        require(result.reason == nosso::CpuStopReason::BudgetExhausted, "FCMP sequence completes");
        return cpu.saveContext();
    };
    const auto less = runCompare(1.0F, 2.0F);
    require(less.n && !less.z && !less.c && !less.v, "FCMP less-than flags");
    const auto equal = runCompare(2.0F, 2.0F);
    require(!equal.n && equal.z && equal.c && !equal.v, "FCMP equal flags");
    const auto greater = runCompare(3.0F, 2.0F);
    require(!greater.n && !greater.z && greater.c && !greater.v, "FCMP greater-than flags");
}

void testFloatingPointContextPersistence() {
    nosso::Aarch64Cpu cpu;
    cpu.reset(0x12340000, 0xABC000);
    cpu.fp[0] = 0x0123456789ABCDEFULL;
    cpu.fp[31] = 0xFEDCBA9876543210ULL;
    const auto saved = cpu.saveContext();
    cpu.reset(0x2000, 0x3000);
    cpu.loadContext(saved);
    require(cpu.pc == 0x12340000 && cpu.sp == 0xABC000,
            "CPU context restores control registers");
    require(cpu.fp[0] == 0x0123456789ABCDEFULL &&
            cpu.fp[31] == 0xFEDCBA9876543210ULL,
            "CPU context restores scalar FP register bank");
}

void testGuestMemoryBudgetAndAtomicMapping() {
    nosso::GuestMemory memory;
    require(memory.setMemoryLimit(3 * nosso::GuestMemory::PageSize), "set guest memory budget");
    require(memory.availableBytes() == 3 * nosso::GuestMemory::PageSize, "initial guest budget");
    require(memory.map(0x20000, 2 * nosso::GuestMemory::PageSize,
                       nosso::MemoryPermission::ReadWrite), "map two guest budget pages");
    require(memory.pageCount() == 2 && memory.mappedBytes() == 2 * nosso::GuestMemory::PageSize,
            "guest memory page accounting");
    require(memory.availableBytes() == nosso::GuestMemory::PageSize, "remaining guest budget");
    require(!memory.map(0x22000, 2 * nosso::GuestMemory::PageSize,
                        nosso::MemoryPermission::ReadWrite), "reject mapping above guest budget");
    require(memory.pageCount() == 2, "failed budget mapping leaves no partial pages");
    require(!memory.setMemoryLimit(nosso::GuestMemory::PageSize), "cannot shrink below mapped bytes");
    require(memory.unmap(0x20000, 2 * nosso::GuestMemory::PageSize), "release guest pages");
    require(memory.availableBytes() == 3 * nosso::GuestMemory::PageSize, "released guest budget");
    require(memory.setMemoryLimit(4 * nosso::GuestMemory::PageSize), "raise guest memory budget");
}

void testMemoryPermissions() {
    nosso::GuestMemory memory;
    require(memory.map(0x1000, nosso::GuestMemory::PageSize,
                       nosso::MemoryPermission::ReadWrite), "map writable page");
    const uint32_t value = 0x12345678U;
    require(memory.write(0x1000, &value, sizeof(value)), "write writable page");
    require(memory.protect(0x1000, nosso::GuestMemory::PageSize,
                           nosso::MemoryPermission::ReadExecute), "protect code page");
    uint32_t fetched = 0;
    require(memory.fetch32(0x1000, fetched) && fetched == value, "fetch executable instruction");
    require(!memory.write(0x1000, &value, sizeof(value)), "reject write to read-execute page");
    require(!memory.fetch32(0x2000, fetched), "reject fetch outside mapped bytes");
}

void testIndirectBranchAndReturn() {
    nosso::GuestMemory memory;
    require(memory.map(0x13000, nosso::GuestMemory::PageSize,
                       nosso::MemoryPermission::ReadWrite), "map indirect-call site");
    require(memory.map(0x14000, nosso::GuestMemory::PageSize,
                       nosso::MemoryPermission::ReadWrite), "map indirect-call target");
    const std::array<uint32_t, 3> caller{{
        0xD63F0040U, // BLR X2
        0xD28000E1U, // MOVZ X1, #7
        0xD503201FU  // NOP
    }};
    const std::array<uint32_t, 2> callee{{
        0xD2800540U, // MOVZ X0, #42
        0xD65F03C0U  // RET X30
    }};
    require(memory.write(0x13000, caller.data(), sizeof(caller)), "write indirect caller");
    require(memory.write(0x14000, callee.data(), sizeof(callee)), "write indirect callee");
    require(memory.protect(0x13000, nosso::GuestMemory::PageSize,
                           nosso::MemoryPermission::ReadExecute), "protect caller code");
    require(memory.protect(0x14000, nosso::GuestMemory::PageSize,
                           nosso::MemoryPermission::ReadExecute), "protect callee code");

    nosso::Aarch64Cpu cpu;
    cpu.reset(0x13000);
    cpu.x[2] = 0x14000;
    const auto run = cpu.run(memory, 5);
    require(run.reason == nosso::CpuStopReason::BudgetExhausted,
            "BLR enters callee and RET returns to caller");
    require(cpu.x[0] == 42U && cpu.x[1] == 7U,
            "callee result and caller continuation are preserved");
    require(cpu.x[30] == 0x13004U, "BLR writes the return address to X30");
    require(cpu.pc == 0x1300CU, "return resumes after indirect call");

    const uint32_t badTarget = 0x14002U;
    cpu.reset(0x13000);
    cpu.x[2] = badTarget;
    const auto bad = cpu.run(memory, 1);
    require(bad.reason == nosso::CpuStopReason::InvalidInstruction,
            "reject misaligned indirect branch target");
}

void testIntegerExecution() {
    nosso::GuestMemory memory;
    require(memory.map(0x1000, nosso::GuestMemory::PageSize,
                       nosso::MemoryPermission::ReadWrite), "map code page");
    const std::array<uint32_t, 4> code{{
        0xD28000A0U, // MOVZ X0, #5
        0x91000C01U, // ADD X1, X0, #3
        0x92800025U, // MOVN X5, #1
        0xD503201FU  // NOP
    }};
    require(memory.write(0x1000, code.data(), sizeof(code)), "write arithmetic code");
    require(memory.protect(0x1000, nosso::GuestMemory::PageSize,
                           nosso::MemoryPermission::ReadExecute), "protect arithmetic code");

    nosso::Aarch64Cpu cpu;
    cpu.reset(0x1000);
    const auto run = cpu.run(memory, 4);
    require(run.reason == nosso::CpuStopReason::BudgetExhausted, "arithmetic slice completes");
    require(cpu.x[0] == 5 && cpu.x[1] == 8, "MOVZ and ADD results");
    require(cpu.x[5] == UINT64_MAX - 1U, "MOVN result");
    require(run.instructions == 4, "instruction accounting");
}

void testLongMultiplyAccumulate() {
    const std::array<uint32_t, 2> highCode{{
        0x9BC97D07U, // UMULH X7, X8, X9
        0x9B497D0AU  // SMULH X10, X8, X9
    }};
    nosso::GuestMemory highMemory;
    require(highMemory.map(0xA000, nosso::GuestMemory::PageSize,
                           nosso::MemoryPermission::ReadWrite), "map high multiply code");
    require(highMemory.write(0xA000, highCode.data(), sizeof(highCode)),
            "write high multiply code");
    require(highMemory.protect(0xA000, nosso::GuestMemory::PageSize,
                               nosso::MemoryPermission::ReadExecute),
            "protect high multiply code");
    nosso::Aarch64Cpu highCpu;
    highCpu.reset(0xA000);
    highCpu.x[8] = UINT64_MAX;
    highCpu.x[9] = 2U;
    const auto highRun = highCpu.run(highMemory, highCode.size());
    require(highRun.reason == nosso::CpuStopReason::BudgetExhausted,
            "high multiply slice completes");
    require(highCpu.x[7] == 1U, "UMULH returns unsigned high half");
    require(highCpu.x[10] == UINT64_MAX, "SMULH returns signed high half");

    nosso::GuestMemory memory;
    require(memory.map(0x1000, nosso::GuestMemory::PageSize,
                       nosso::MemoryPermission::ReadWrite), "map long multiply code");
    const std::array<uint32_t, 4> code{{
        0x9B210803U, // SMADDL X3, W0, W1, X2
        0x9BA10804U, // UMADDL X4, W0, W1, X2
        0x9B218805U, // SMSUBL X5, W0, W1, X2
        0x9BA18806U  // UMSUBL X6, W0, W1, X2
    }};
    require(memory.write(0x1000, code.data(), sizeof(code)), "write long multiply code");
    require(memory.protect(0x1000, nosso::GuestMemory::PageSize,
                           nosso::MemoryPermission::ReadExecute), "protect long multiply code");
    nosso::Aarch64Cpu cpu;
    cpu.reset(0x1000);
    cpu.x[0] = 0xFFFFFFFDU; // -3 as a W register
    cpu.x[1] = 4U;
    cpu.x[2] = 10U;
    const auto run = cpu.run(memory, code.size());
    require(run.reason == nosso::CpuStopReason::BudgetExhausted,
            "long multiply-accumulate slice completes");
    require(cpu.x[3] == static_cast<uint64_t>(-2LL), "SMADDL sign-extends operands");
    require(cpu.x[4] == 17179869182ULL, "UMADDL zero-extends operands");
    require(cpu.x[5] == static_cast<uint64_t>(-22LL), "SMSUBL subtracts accumulator");
    require(cpu.x[6] == 17179869162ULL, "UMSUBL subtracts accumulator");
}

void testBitfieldAndMultiplyDivide() {
    nosso::GuestMemory memory;
    require(memory.map(0x2000, nosso::GuestMemory::PageSize,
                       nosso::MemoryPermission::ReadWrite), "map bitfield code");
    const std::array<uint32_t, 3> code{{
        0xD341FC22U, // LSR X2, X1, #1 (UBFM alias)
        0x9B010803U, // MADD X3, X0, X1, X2
        0x9AC10864U  // UDIV X4, X3, X1
    }};
    require(memory.write(0x2000, code.data(), sizeof(code)), "write bitfield code");
    require(memory.protect(0x2000, nosso::GuestMemory::PageSize,
                           nosso::MemoryPermission::ReadExecute), "protect bitfield code");

    nosso::Aarch64Cpu cpu;
    cpu.reset(0x2000);
    cpu.x[0] = 7;
    cpu.x[1] = 16;
    const auto run = cpu.run(memory, 3);
    require(run.reason == nosso::CpuStopReason::BudgetExhausted, "bitfield/multiply/divide slice completes");
    require(cpu.x[2] == 8, "LSR alias result");
    require(cpu.x[3] == 120, "MADD result");
    require(cpu.x[4] == 7, "UDIV result");
}

void testLogicalImmediate() {
    nosso::GuestMemory memory;
    require(memory.map(0x7000, nosso::GuestMemory::PageSize,
                       nosso::MemoryPermission::ReadWrite), "map logical-immediate code");
    const std::array<uint32_t, 2> code{{
        0xB2401FE0U, // ORR X0, XZR, #0xFF
        0x92401C21U  // AND X1, X1, #0xFF
    }};
    require(memory.write(0x7000, code.data(), sizeof(code)), "write logical-immediate code");
    require(memory.protect(0x7000, nosso::GuestMemory::PageSize,
                           nosso::MemoryPermission::ReadExecute), "protect logical-immediate code");

    nosso::Aarch64Cpu cpu;
    cpu.reset(0x7000);
    cpu.x[1] = 0x1234U;
    const auto run = cpu.run(memory, code.size());
    require(run.reason == nosso::CpuStopReason::BudgetExhausted,
            "logical-immediate slice completes");
    require(cpu.x[0] == 0xFFU, "ORR logical immediate result");
    require(cpu.x[1] == 0x34U, "AND logical immediate result");
}

void testLogicalShiftedInvertedAliases() {
    nosso::GuestMemory memory;
    require(memory.map(0x8000, nosso::GuestMemory::PageSize,
                       nosso::MemoryPermission::ReadWrite), "map inverted-logical code");
    const std::array<uint32_t, 3> code{{
        0x8A210002U, // BIC X2, X0, X1
        0xCA210003U, // EON X3, X0, X1
        0xEA210004U  // BICS X4, X0, X1
    }};
    require(memory.write(0x8000, code.data(), sizeof(code)), "write inverted-logical code");
    require(memory.protect(0x8000, nosso::GuestMemory::PageSize,
                           nosso::MemoryPermission::ReadExecute), "protect inverted-logical code");

    nosso::Aarch64Cpu cpu;
    cpu.reset(0x8000);
    cpu.x[0] = 0xF0F0U;
    cpu.x[1] = 0x0FF0U;
    const auto run = cpu.run(memory, code.size());
    require(run.reason == nosso::CpuStopReason::BudgetExhausted,
            "inverted logical slice completes");
    require(cpu.x[2] == 0xF000U, "BIC clears selected bits");
    require(cpu.x[3] == ((~(cpu.x[0] ^ cpu.x[1]))), "EON complements XOR");
    require(cpu.x[4] == 0xF000U, "BICS writes AND-NOT result");
    require(cpu.z == false && cpu.n == false, "BICS updates N and Z flags");
}

void testVariableShifts() {
    nosso::GuestMemory memory;
    require(memory.map(0x9000, nosso::GuestMemory::PageSize,
                       nosso::MemoryPermission::ReadWrite), "map variable-shift code");
    const std::array<uint32_t, 4> code{{
        0x9AC12002U, // LSLV X2, X0, X1
        0x9AC12403U, // LSRV X3, X0, X1
        0x9AC12804U, // ASRV X4, X0, X1
        0x9AC12C05U  // RORV X5, X0, X1
    }};
    require(memory.write(0x9000, code.data(), sizeof(code)), "write variable-shift code");
    require(memory.protect(0x9000, nosso::GuestMemory::PageSize,
                           nosso::MemoryPermission::ReadExecute), "protect variable-shift code");

    nosso::Aarch64Cpu cpu;
    cpu.reset(0x9000);
    cpu.x[0] = 0x8000000000000003ULL;
    cpu.x[1] = 4;
    const auto run = cpu.run(memory, code.size());
    require(run.reason == nosso::CpuStopReason::BudgetExhausted,
            "variable-shift slice completes");
    require(cpu.x[2] == 0x30U, "LSLV shifts left by register amount");
    require(cpu.x[3] == 0x0800000000000000ULL, "LSRV shifts right by register amount");
    require(cpu.x[4] == 0xF800000000000000ULL, "ASRV preserves sign");
    require(cpu.x[5] == 0x3800000000000000ULL, "RORV rotates right by register amount");
}

void testOneSourceIntegerOperations() {
    nosso::GuestMemory memory;
    require(memory.map(0xA000, nosso::GuestMemory::PageSize,
                       nosso::MemoryPermission::ReadWrite), "map one-source code");
    const std::array<uint32_t, 6> code{{
        0xDAC00002U, // RBIT X2, X0
        0xDAC00403U, // REV16 X3, X0
        0xDAC00804U, // REV32 X4, X0
        0xDAC00C05U, // REV X5, X0
        0xDAC01006U, // CLZ X6, X0
        0xDAC01407U  // CLS X7, X0
    }};
    require(memory.write(0xA000, code.data(), sizeof(code)), "write one-source code");
    require(memory.protect(0xA000, nosso::GuestMemory::PageSize,
                           nosso::MemoryPermission::ReadExecute), "protect one-source code");
    nosso::Aarch64Cpu cpu;
    cpu.reset(0xA000);
    cpu.x[0] = 0x00000000000000F0ULL;
    const auto run = cpu.run(memory, code.size());
    require(run.reason == nosso::CpuStopReason::BudgetExhausted, "one-source slice completes");
    require(cpu.x[2] == 0x0F00000000000000ULL, "RBIT reverses all bits");
    require(cpu.x[3] == 0x000000000000F000ULL, "REV16 reverses bytes within halfwords");
    require(cpu.x[4] == 0x00000000F0000000ULL, "REV32 reverses bytes within words");
    require(cpu.x[5] == 0xF000000000000000ULL, "REV reverses all bytes");
    require(cpu.x[6] == 56U, "CLZ counts leading zeroes");
    require(cpu.x[7] == 55U, "CLS counts redundant sign bits excluding the sign bit");
}

void testConditionalSelectFamily() {
    nosso::GuestMemory memory;
    require(memory.map(0xB000, nosso::GuestMemory::PageSize,
                       nosso::MemoryPermission::ReadWrite), "map conditional-select code");
    const std::array<uint32_t, 4> code{{
        0x9A810002U, // CSEL X2, X0, X1, EQ
        0x9A810403U, // CSINC X3, X0, X1, EQ
        0xDA810004U, // CSINV X4, X0, X1, EQ
        0xDA810405U  // CSNEG X5, X0, X1, EQ
    }};
    require(memory.write(0xB000, code.data(), sizeof(code)), "write conditional-select code");
    require(memory.protect(0xB000, nosso::GuestMemory::PageSize,
                           nosso::MemoryPermission::ReadExecute), "protect conditional-select code");

    nosso::Aarch64Cpu cpu;
    cpu.reset(0xB000);
    cpu.x[0] = 0x22U;
    cpu.x[1] = 0x10U;
    cpu.z = false; // EQ fails, so each instruction selects its transformed second operand.
    const auto run = cpu.run(memory, code.size());
    require(run.reason == nosso::CpuStopReason::BudgetExhausted,
            "conditional-select slice completes");
    require(cpu.x[2] == 0x10U, "CSEL chooses second operand");
    require(cpu.x[3] == 0x11U, "CSINC increments second operand");
    require(cpu.x[4] == ~uint64_t{0x10U}, "CSINV inverts second operand");
    require(cpu.x[5] == uint64_t{0} - 0x10U, "CSNEG negates second operand");
    require(cpu.z == false, "conditional select preserves flags");
}

void testRegisterOffsetLoad() {
    nosso::GuestMemory memory;
    require(memory.map(0x5000, nosso::GuestMemory::PageSize,
                       nosso::MemoryPermission::ReadWrite), "map register-offset code");
    require(memory.map(0x6000, nosso::GuestMemory::PageSize,
                       nosso::MemoryPermission::ReadWrite), "map register-offset data");
    const uint32_t instruction = 0xF8627820U; // LDR X0, [X1, X2, LSL #3]
    const uint64_t expected = 0x1122334455667788ULL;
    require(memory.write(0x5000, &instruction, sizeof(instruction)), "write register-offset code");
    require(memory.write(0x6008, &expected, sizeof(expected)), "write register-offset data");
    require(memory.protect(0x5000, nosso::GuestMemory::PageSize,
                           nosso::MemoryPermission::ReadExecute), "protect register-offset code");

    nosso::Aarch64Cpu cpu;
    cpu.reset(0x5000);
    cpu.x[1] = 0x6000;
    cpu.x[2] = 1;
    const auto run = cpu.run(memory, 1);
    require(run.reason == nosso::CpuStopReason::BudgetExhausted, "register-offset load completes");
    require(cpu.x[0] == expected, "register-offset LDR result");
}

void testLiteralLoad() {
    nosso::GuestMemory memory;
    require(memory.map(0x3000, nosso::GuestMemory::PageSize,
                       nosso::MemoryPermission::ReadWrite), "map literal code");
    const std::array<uint32_t, 3> code{{
        0x18000045U, // LDR W5, literal at PC + 8
        0xD503201FU,
        0xA1B2C3D4U
    }};
    require(memory.write(0x3000, code.data(), sizeof(code)), "write literal code");
    require(memory.protect(0x3000, nosso::GuestMemory::PageSize,
                           nosso::MemoryPermission::ReadExecute), "protect literal code");

    nosso::Aarch64Cpu cpu;
    cpu.reset(0x3000);
    const auto run = cpu.run(memory, 1);
    require(run.reason == nosso::CpuStopReason::BudgetExhausted, "literal load completes");
    require(cpu.x[5] == 0xA1B2C3D4U, "LDR literal result");
}

void testSupervisorCallHleDispatchAndResume() {
    nosso::GuestMemory memory;
    require(memory.map(0x11000, nosso::GuestMemory::PageSize,
                       nosso::MemoryPermission::ReadWrite), "map SVC dispatch code");
    const std::array<uint32_t, 3> code{{
        0xD4000841U, // SVC #0x42
        0xD28000E0U, // MOVZ X0, #7
        0xD503201FU  // NOP
    }};
    require(memory.write(0x11000, code.data(), sizeof(code)), "write SVC dispatch code");
    require(memory.protect(0x11000, nosso::GuestMemory::PageSize,
                           nosso::MemoryPermission::ReadExecute), "protect SVC dispatch code");

    nosso::Aarch64Cpu cpu;
    cpu.reset(0x11000, 0x18000);
    cpu.x[0] = 0x111U;
    bool dispatched = false;
    uint32_t observedSvc = 0;
    const auto handler = [&dispatched, &observedSvc](uint32_t svcId,
                                                     nosso::CpuContext& context) {
        dispatched = true;
        observedSvc = svcId;
        context.x[0] = 0xABCDEFU;
        context.x[1] = 0x123456U;
        return true;
    };
    const auto run = cpu.run(memory, code.size(), handler);
    require(run.reason == nosso::CpuStopReason::BudgetExhausted,
            "handled SVC resumes guest execution");
    require(run.instructions == code.size(), "handled SVC counts as one guest instruction");
    require(dispatched && observedSvc == 0x42U, "SVC immediate reaches HLE handler");
    require(cpu.x[0] == 7U && cpu.x[1] == 0x123456U,
            "guest resumes with HLE context changes");
    require(cpu.pc == 0x11000U + sizeof(code), "SVC resume preserves next guest PC");
}

void testSupervisorCallFallbackRemainsVisible() {
    nosso::GuestMemory memory;
    require(memory.map(0x12000, nosso::GuestMemory::PageSize,
                       nosso::MemoryPermission::ReadWrite), "map unhandled SVC code");
    const uint32_t svc = 0xD4000001U | (0x123U << 5U);
    require(memory.write(0x12000, &svc, sizeof(svc)), "write unhandled SVC");
    require(memory.protect(0x12000, nosso::GuestMemory::PageSize,
                           nosso::MemoryPermission::ReadExecute), "protect unhandled SVC");
    nosso::Aarch64Cpu cpu;
    cpu.reset(0x12000);
    const auto run = cpu.run(memory, 1, [](uint32_t, nosso::CpuContext&) {
        return false;
    });
    require(run.reason == nosso::CpuStopReason::SupervisorCall,
            "unhandled SVC still exits to outer kernel loop");
    require(run.exceptionCode == 0x123U, "unhandled SVC preserves call identifier");
    require(run.instructions == 1U, "unhandled SVC instruction is accounted");
}

}

int main() {
    testMemoryPermissions();
    testGuestMemoryBudgetAndAtomicMapping();
    testSupervisorCallHleDispatchAndResume();
    testSupervisorCallFallbackRemainsVisible();
    testIndirectBranchAndReturn();
    testIntegerExecution();
    testLongMultiplyAccumulate();
    testBitfieldAndMultiplyDivide();
    testLiteralLoad();
    testLogicalImmediate();
    testLogicalShiftedInvertedAliases();
    testVariableShifts();
    testOneSourceIntegerOperations();
    testRegisterOffsetLoad();
    testConditionalSelectFamily();
    testScalarFloatingPoint();
    testFloatingPointContextPersistence();
    testScalarFloatingPointCompare();
    testFloatingPointRegisterPairTransfers();
    testScalarFloatingPointLoadStore();
    std::cout << "All native core tests passed\n";
    return 0;
}
