#include "Aarch64Cpu.hpp"

#include <array>
#include <cstring>
#include <cmath>

namespace nosso {
namespace {
uint64_t signExtend(uint64_t value, unsigned bits) {
    const uint64_t sign = uint64_t{1} << (bits - 1);
    return (value ^ sign) - sign;
}
}

void Aarch64Cpu::reset(uint64_t entryPoint, uint64_t stackPointer) noexcept {
    x.fill(0);
    fp.fill(0);
    pc = entryPoint;
    sp = stackPointer;
    n = z = c = v = false;
}

CpuContext Aarch64Cpu::saveContext() const noexcept {
    return CpuContext{x, fp, pc, sp, n, z, c, v};
}

void Aarch64Cpu::loadContext(const CpuContext& context) noexcept {
    x = context.x;
    fp = context.fp;
    pc = context.pc;
    sp = context.sp;
    n = context.n;
    z = context.z;
    c = context.c;
    v = context.v;
}

bool Aarch64Cpu::conditionPassed(uint8_t condition) const noexcept {
    switch (condition & 0xFU) {
    case 0x0: return z;
    case 0x1: return !z;
    case 0x2: return c;
    case 0x3: return !c;
    case 0x4: return n;
    case 0x5: return !n;
    case 0x6: return v;
    case 0x7: return !v;
    case 0x8: return c && !z;
    case 0x9: return !c || z;
    case 0xA: return n == v;
    case 0xB: return n != v;
    case 0xC: return !z && (n == v);
    case 0xD: return z || (n != v);
    case 0xE: case 0xF: return true;
    default: return false;
    }
}

bool Aarch64Cpu::execute(uint32_t ins, GuestMemory& memory, CpuRunResult& result,
                         const SupervisorCallHandler* supervisorCallHandler) {
    const uint64_t instructionPc = pc - 4;
    // Scalar floating-point arithmetic (S/D): FMUL, FDIV, FADD and FSUB.
    if ((ins & 0xFF200C00U) == 0x1E200800U) {
        const bool isDouble = ((ins >> 22) & 1U) != 0;
        const unsigned operation = (ins >> 12) & 0xFU;
        const uint8_t rm = static_cast<uint8_t>((ins >> 16) & 31U);
        const uint8_t rn = static_cast<uint8_t>((ins >> 5) & 31U);
        const uint8_t rd = static_cast<uint8_t>(ins & 31U);
        if (operation > 3U) {
            result.reason = CpuStopReason::InvalidInstruction;
            result.exceptionCode = ins;
            return false;
        }
        if (isDouble) {
            double left = 0.0, right = 0.0, value = 0.0;
            std::memcpy(&left, &fp[rn], sizeof(left));
            std::memcpy(&right, &fp[rm], sizeof(right));
            switch (operation) {
            case 0: value = left * right; break;
            case 1: value = left / right; break;
            case 2: value = left + right; break;
            case 3: value = left - right; break;
            }
            std::memcpy(&fp[rd], &value, sizeof(value));
        } else {
            const uint32_t leftBits = static_cast<uint32_t>(fp[rn]);
            const uint32_t rightBits = static_cast<uint32_t>(fp[rm]);
            float left = 0.0F, right = 0.0F, value = 0.0F;
            std::memcpy(&left, &leftBits, sizeof(left));
            std::memcpy(&right, &rightBits, sizeof(right));
            switch (operation) {
            case 0: value = left * right; break;
            case 1: value = left / right; break;
            case 2: value = left + right; break;
            case 3: value = left - right; break;
            }
            uint32_t valueBits = 0;
            std::memcpy(&valueBits, &value, sizeof(valueBits));
            fp[rd] = valueBits;
        }
        return true;
    }

    // FCMP scalar S/D: update NZCV for ordered and unordered comparisons.
    if ((ins & 0xFF20FC1FU) == 0x1E202000U) {
        const bool isDouble = ((ins >> 22) & 1U) != 0;
        const uint8_t rm = static_cast<uint8_t>((ins >> 16) & 31U);
        const uint8_t rn = static_cast<uint8_t>((ins >> 5) & 31U);
        bool less = false, equal = false, greater = false, unordered = false;
        if (isDouble) {
            double left = 0.0, right = 0.0;
            std::memcpy(&left, &fp[rn], sizeof(left));
            std::memcpy(&right, &fp[rm], sizeof(right));
            unordered = (left != left) || (right != right);
            less = left < right;
            equal = left == right;
            greater = left > right;
        } else {
            const uint32_t leftBits = static_cast<uint32_t>(fp[rn]);
            const uint32_t rightBits = static_cast<uint32_t>(fp[rm]);
            float left = 0.0F, right = 0.0F;
            std::memcpy(&left, &leftBits, sizeof(left));
            std::memcpy(&right, &rightBits, sizeof(right));
            unordered = (left != left) || (right != right);
            less = left < right;
            equal = left == right;
            greater = left > right;
        }
        n = less || unordered;
        z = equal;
        c = greater || equal || unordered;
        v = unordered;
        return true;
    }

    // FMOV between scalar FP and general-purpose registers (S/W and D/X).
    if ((ins & 0xFFFFFC00U) == 0x1E260000U ||
        (ins & 0xFFFFFC00U) == 0x1E270000U ||
        (ins & 0xFFFFFC00U) == 0x9E660000U ||
        (ins & 0xFFFFFC00U) == 0x9E670000U) {
        const bool toGeneral = (ins & 0x00010000U) == 0;
        const bool isDouble = (ins & 0x80000000U) != 0;
        const uint8_t rt = static_cast<uint8_t>(ins & 31U);
        const uint8_t rn = static_cast<uint8_t>((ins >> 5) & 31U);
        if (toGeneral) {
            const uint64_t value = isDouble ? fp[rn] : static_cast<uint32_t>(fp[rn]);
            if (rt != 31U) x[rt] = isDouble ? value : static_cast<uint32_t>(value);
        } else {
            fp[rt] = isDouble ? x[rn] : static_cast<uint32_t>(x[rn]);
        }
        return true;
    }

    // NOP
    if (ins == 0xD503201FU) return true;

    // SVC #imm16: offer the trap to HLE. A handled call restores the
    // possibly modified guest context and resumes at the instruction after SVC.
    if ((ins & 0xFFE0001FU) == 0xD4000001U) {
        const uint32_t svcId = (ins >> 5) & 0xFFFFU;
        if (supervisorCallHandler != nullptr && *supervisorCallHandler) {
            CpuContext context = saveContext();
            if ((*supervisorCallHandler)(svcId, context)) {
                loadContext(context);
                return true;
            }
        }
        result.reason = CpuStopReason::SupervisorCall;
        result.exceptionCode = svcId;
        return false;
    }

    // BRK #imm16
    if ((ins & 0xFFE0001FU) == 0xD4200000U) {
        result.reason = CpuStopReason::Breakpoint;
        result.exceptionCode = (ins >> 5) & 0xFFFFU;
        return false;
    }

    // BR / BLR / RET: indirect control flow used by AArch64 call stubs,
    // function pointers, virtual dispatch and ordinary function returns.
    if ((ins & 0xFFFFFC1FU) == 0xD61F0000U ||
        (ins & 0xFFFFFC1FU) == 0xD63F0000U ||
        (ins & 0xFFFFFC1FU) == 0xD65F0000U) {
        const uint8_t rn = static_cast<uint8_t>((ins >> 5U) & 31U);
        const uint64_t target = rn == 31U ? 0U : x[rn];
        if ((target & 3U) != 0U) {
            result.reason = CpuStopReason::InvalidInstruction;
            result.exceptionCode = ins;
            return false;
        }
        if ((ins & 0xFFFFFC1FU) == 0xD63F0000U) x[30] = pc;
        pc = target;
        return true;
    }

    // B / BL immediate
    if ((ins & 0x7C000000U) == 0x14000000U) {
        const bool link = (ins & 0x80000000U) != 0;
        const int64_t offset = static_cast<int64_t>(signExtend(ins & 0x03FFFFFFU, 26) << 2);
        if (link) x[30] = pc;
        pc = static_cast<uint64_t>(static_cast<int64_t>(instructionPc) + offset);
        return true;
    }

    // B.cond
    if ((ins & 0xFF000010U) == 0x54000000U) {
        if (conditionPassed(static_cast<uint8_t>(ins & 0xFU))) {
            const int64_t offset = static_cast<int64_t>(signExtend((ins >> 5) & 0x7FFFFU, 19) << 2);
            pc = static_cast<uint64_t>(static_cast<int64_t>(instructionPc) + offset);
        }
        return true;
    }

    // CBZ / CBNZ (32- and 64-bit)
    if ((ins & 0x7E000000U) == 0x34000000U) {
        const bool is64 = (ins >> 31) != 0;
        const bool nonzero = ((ins >> 24) & 1U) != 0;
        const uint8_t rt = static_cast<uint8_t>(ins & 31U);
        const uint64_t value = rt == 31 ? 0 : x[rt];
        const bool isZero = is64 ? value == 0 : static_cast<uint32_t>(value) == 0;
        if (isZero != nonzero) {
            const int64_t offset = static_cast<int64_t>(signExtend((ins >> 5) & 0x7FFFFU, 19) << 2);
            pc = static_cast<uint64_t>(static_cast<int64_t>(instructionPc) + offset);
        }
        return true;
    }

    // ADR / ADRP: PC-relative address generation.
    if ((ins & 0x9F000000U) == 0x10000000U ||
        (ins & 0x9F000000U) == 0x90000000U) {
        const bool pageRelative = (ins & 0x80000000U) != 0;
        const uint64_t immediateBits = (uint64_t{(ins >> 5) & 0x7FFFFU} << 2) |
                                       ((ins >> 29) & 3U);
        const int64_t immediate = static_cast<int64_t>(signExtend(immediateBits, 21));
        const uint64_t base = pageRelative ? (instructionPc & ~uint64_t{0xFFF}) : instructionPc;
        const uint64_t value = pageRelative
            ? static_cast<uint64_t>(static_cast<int64_t>(base) + (immediate * 4096))
            : static_cast<uint64_t>(static_cast<int64_t>(base) + immediate);
        const uint8_t rd = static_cast<uint8_t>(ins & 31U);
        if (rd != 31) x[rd] = value;
        return true;
    }

    // MOVN / MOVZ / MOVK (move wide immediate).
    const uint32_t moveWideOpcode = ins & 0x7F800000U;
    if (moveWideOpcode == 0x12800000U || moveWideOpcode == 0x52800000U ||
        moveWideOpcode == 0x72800000U) {
        const bool keep = moveWideOpcode == 0x72800000U;
        const bool invert = moveWideOpcode == 0x12800000U;
        const bool is64 = (ins >> 31) != 0;
        const unsigned shift = ((ins >> 21) & 3U) * 16U;
        if (!is64 && shift >= 32) {
            result.reason = CpuStopReason::InvalidInstruction;
            result.exceptionCode = ins;
            return false;
        }
        const uint8_t rd = static_cast<uint8_t>(ins & 31U);
        const uint64_t fieldMask = uint64_t{0xFFFF} << shift;
        const uint64_t immediate = uint64_t{(ins >> 5) & 0xFFFFU} << shift;
        uint64_t value = keep && rd != 31 ? (x[rd] & ~fieldMask) | immediate
                : (invert ? ~immediate : immediate);
        if (!is64) value = static_cast<uint32_t>(value);
        if (rd != 31) x[rd] = value;
        return true;
    }

    // ADD/SUB immediate, including flag-setting forms.
    if ((ins & 0x1F000000U) == 0x11000000U) {
        const bool is64 = (ins >> 31) != 0;
        const bool subtract = ((ins >> 30) & 1U) != 0;
        const bool setFlags = ((ins >> 29) & 1U) != 0;
        const unsigned shift = ((ins >> 22) & 1U) ? 12U : 0U;
        const uint64_t immediate = uint64_t{(ins >> 10) & 0xFFFU} << shift;
        const uint8_t rn = static_cast<uint8_t>((ins >> 5) & 31U);
        const uint8_t rd = static_cast<uint8_t>(ins & 31U);
        const uint64_t mask = is64 ? UINT64_MAX : UINT32_MAX;
        const uint64_t left = (rn == 31 ? sp : x[rn]) & mask;
        const uint64_t right = immediate & mask;
        const uint64_t value = (subtract ? left - right : left + right) & mask;

        if (setFlags) {
            const unsigned signBit = is64 ? 63U : 31U;
            n = ((value >> signBit) & 1U) != 0;
            z = value == 0;
            if (subtract) {
                c = left >= right;
                v = (((left ^ right) & (left ^ value)) >> signBit & 1U) != 0;
            } else {
                c = value < left;
                v = ((~(left ^ right) & (left ^ value)) >> signBit & 1U) != 0;
            }
            if (rd != 31) x[rd] = value;
        } else {
            if (rd == 31) sp = value;
            else x[rd] = value;
        }
        return true;
    }

    // Bitfield operations: SBFM, BFM and UBFM. These also implement the
    // common ASR, LSL and LSR aliases emitted by AArch64 compilers.
    if ((ins & 0x1F800000U) == 0x13000000U) {
        const bool is64 = (ins >> 31) != 0;
        const unsigned width = is64 ? 64U : 32U;
        const unsigned opc = (ins >> 29) & 3U;
        const unsigned n = (ins >> 22) & 1U;
        const unsigned immr = (ins >> 16) & 0x3FU;
        const unsigned imms = (ins >> 10) & 0x3FU;
        const uint8_t rn = static_cast<uint8_t>((ins >> 5) & 31U);
        const uint8_t rd = static_cast<uint8_t>(ins & 31U);
        const unsigned selector = (n << 6) | ((~imms) & 0x3FU);
        if (opc == 3U || n != (is64 ? 1U : 0U) || selector == 0U) {
            result.reason = CpuStopReason::InvalidInstruction;
            result.exceptionCode = ins;
            return false;
        }
        unsigned len = 0;
        for (unsigned value = selector; value >>= 1U;) ++len;
        if (len < 1U || len > 6U || (1U << len) != width) {
            result.reason = CpuStopReason::InvalidInstruction;
            result.exceptionCode = ins;
            return false;
        }
        const unsigned levels = width - 1U;
        const unsigned s = imms & levels;
        const unsigned r = immr & levels;
        const uint64_t mask = is64 ? UINT64_MAX : UINT32_MAX;
        const uint64_t source = (rn == 31 ? 0 : x[rn]) & mask;
        const uint64_t destination = (rd == 31 ? 0 : x[rd]) & mask;
        const uint64_t elementMask = s == 63U ? UINT64_MAX : ((uint64_t{1} << (s + 1U)) - 1U);
        const uint64_t rotated = r == 0U ? source :
                ((source >> r) | (source << (width - r))) & mask;
        const uint64_t writeMask = r == 0U ? elementMask :
                ((elementMask >> r) | (elementMask << (width - r))) & mask;
        const unsigned diff = (s - r) & levels;
        const uint64_t topMask = diff == 63U ? UINT64_MAX :
                ((uint64_t{1} << (diff + 1U)) - 1U);
        const uint64_t bottom = rotated & writeMask;
        uint64_t value = 0;
        if (opc == 2U) {
            value = bottom & topMask;
        } else if (opc == 0U) {
            const bool sign = ((bottom >> s) & 1U) != 0;
            value = (sign ? (~topMask & mask) : 0U) | (bottom & topMask);
        } else {
            value = (destination & ~topMask) | (bottom & topMask);
        }
        if (rd != 31) x[rd] = value & mask;
        return true;
    }

    // ADD/SUB extended register and flag-setting variants. The extension
    // is applied before the optional left shift, matching the architectural
    // W/X register and stack-pointer rules.
    if ((ins & 0x1F200000U) == 0x0B200000U) {
        const bool is64 = (ins >> 31) != 0;
        const bool subtract = ((ins >> 30) & 1U) != 0;
        const bool setFlags = ((ins >> 29) & 1U) != 0;
        const unsigned option = (ins >> 13) & 7U;
        const unsigned amount = (ins >> 10) & 7U;
        const uint8_t rm = static_cast<uint8_t>((ins >> 16) & 31U);
        const uint8_t rn = static_cast<uint8_t>((ins >> 5) & 31U);
        const uint8_t rd = static_cast<uint8_t>(ins & 31U);
        if (amount > 4U || (!is64 && option != 0U && option != 1U &&
                            option != 2U && option != 4U && option != 5U &&
                            option != 6U)) {
            result.reason = CpuStopReason::InvalidInstruction;
            result.exceptionCode = ins;
            return false;
        }
        const uint64_t raw = rm == 31 ? 0 : x[rm];
        uint64_t right = 0;
        switch (option) {
        case 0: right = static_cast<uint8_t>(raw); break; // UXTB
        case 1: right = static_cast<uint16_t>(raw); break; // UXTH
        case 2: right = static_cast<uint32_t>(raw); break; // UXTW
        case 3: right = raw; break; // UXTX
        case 4: right = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int8_t>(raw))); break;
        case 5: right = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(raw))); break;
        case 6: right = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(raw))); break;
        case 7: right = raw; break; // SXTX
        }
        const uint64_t mask = is64 ? UINT64_MAX : UINT32_MAX;
        right = (right << amount) & mask;
        const uint64_t left = (rn == 31 ? sp : x[rn]) & mask;
        const uint64_t value = (subtract ? left - right : left + right) & mask;
        if (setFlags) {
            const unsigned signBit = is64 ? 63U : 31U;
            n = ((value >> signBit) & 1U) != 0;
            z = value == 0;
            if (subtract) {
                c = left >= right;
                v = (((left ^ right) & (left ^ value)) >> signBit & 1U) != 0;
            } else {
                c = value < left;
                v = ((~(left ^ right) & (left ^ value)) >> signBit & 1U) != 0;
            }
            if (rd != 31) x[rd] = value;
        } else if (rd == 31) {
            sp = value;
        } else {
            x[rd] = value;
        }
        return true;
    }

    // Add/subtract with carry: ADC, ADCS, SBC and SBCS.
    if ((ins & 0x1FE0FC00U) == 0x1A000000U) {
        const bool is64 = (ins >> 31) != 0;
        const bool subtract = ((ins >> 30) & 1U) != 0;
        const bool setFlags = ((ins >> 29) & 1U) != 0;
        const uint8_t rm = static_cast<uint8_t>((ins >> 16) & 31U);
        const uint8_t rn = static_cast<uint8_t>((ins >> 5) & 31U);
        const uint8_t rd = static_cast<uint8_t>(ins & 31U);
        const unsigned width = is64 ? 64U : 32U;
        const uint64_t mask = is64 ? UINT64_MAX : UINT32_MAX;
        const uint64_t left = (rn == 31 ? 0 : x[rn]) & mask;
        const uint64_t right = (rm == 31 ? 0 : x[rm]) & mask;
        const uint64_t carryIn = c ? 1U : 0U;
        uint64_t value = 0;
        bool carryOut = false;
        bool overflow = false;
        if (!subtract) {
            const __uint128_t wide = static_cast<__uint128_t>(left) + right + carryIn;
            value = static_cast<uint64_t>(wide) & mask;
            carryOut = is64 ? (wide >> 64) != 0
                            : (wide >> 32) != 0;
            const __int128 signedLeft = is64 ? static_cast<__int128>(static_cast<int64_t>(left))
                                              : static_cast<__int128>(static_cast<int32_t>(left));
            const __int128 signedRight = is64 ? static_cast<__int128>(static_cast<int64_t>(right))
                                               : static_cast<__int128>(static_cast<int32_t>(right));
            const __int128 signedResult = signedLeft + signedRight + carryIn;
            const __int128 signedMin = -(static_cast<__int128>(1) << (width - 1U));
            const __int128 signedMax = (static_cast<__int128>(1) << (width - 1U)) - 1;
            overflow = signedResult < signedMin || signedResult > signedMax;
        } else {
            const uint64_t borrow = carryIn ? 0U : 1U;
            const __uint128_t subtrahend = static_cast<__uint128_t>(right) + borrow;
            value = (left - static_cast<uint64_t>(subtrahend)) & mask;
            carryOut = static_cast<__uint128_t>(left) >= subtrahend;
            const __int128 signedLeft = is64 ? static_cast<__int128>(static_cast<int64_t>(left))
                                              : static_cast<__int128>(static_cast<int32_t>(left));
            const __int128 signedRight = is64 ? static_cast<__int128>(static_cast<int64_t>(right))
                                               : static_cast<__int128>(static_cast<int32_t>(right));
            const __int128 signedResult = signedLeft - signedRight - borrow;
            const __int128 signedMin = -(__int128{1} << (width - 1U));
            const __int128 signedMax = (__int128{1} << (width - 1U)) - 1;
            overflow = signedResult < signedMin || signedResult > signedMax;
        }
        if (rd != 31) x[rd] = value;
        if (setFlags) {
            n = ((value >> (width - 1U)) & 1U) != 0;
            z = value == 0;
            c = carryOut;
            v = overflow;
        }
        return true;
    }

    // Logical immediate: AND, ORR, EOR and ANDS. Decode the ARM bitmask
    // immediate and replicate its rotated element across the destination width.
    if ((ins & 0x1F800000U) == 0x12000000U) {
        const bool is64 = (ins >> 31) != 0;
        const unsigned opc = (ins >> 29) & 3U;
        const unsigned nBit = (ins >> 22) & 1U;
        const unsigned immr = (ins >> 16) & 0x3FU;
        const unsigned imms = (ins >> 10) & 0x3FU;
        const uint8_t rn = static_cast<uint8_t>((ins >> 5) & 31U);
        const uint8_t rd = static_cast<uint8_t>(ins & 31U);
        const unsigned width = is64 ? 64U : 32U;
        const uint64_t widthMask = is64 ? UINT64_MAX : UINT32_MAX;
        const unsigned selector = (nBit << 6U) | ((~imms) & 0x3FU);
        unsigned len = 0;
        for (unsigned value = selector; value >>= 1U;) ++len;
        if (opc == 3U || (nBit != 0U && !is64) || len < 1U || len > 6U ||
            (1U << len) > width) {
            result.reason = CpuStopReason::InvalidInstruction;
            result.exceptionCode = ins;
            return false;
        }
        const unsigned levels = (1U << len) - 1U;
        const unsigned s = imms & levels;
        const unsigned r = immr & levels;
        if (s == levels) {
            result.reason = CpuStopReason::InvalidInstruction;
            result.exceptionCode = ins;
            return false;
        }
        const unsigned elementWidth = 1U << len;
        const uint64_t elementMask = elementWidth == 64U
                ? UINT64_MAX : ((uint64_t{1} << elementWidth) - 1U);
        const uint64_t ones = (uint64_t{1} << (s + 1U)) - 1U;
        const uint64_t rotated = r == 0U ? ones :
                ((ones >> r) | (ones << (elementWidth - r))) & elementMask;
        uint64_t immediate = 0;
        for (unsigned shift = 0; shift < width; shift += elementWidth)
            immediate |= rotated << shift;
        immediate &= widthMask;
        const uint64_t left = (rn == 31U ? 0U : x[rn]) & widthMask;
        uint64_t value = 0;
        if (opc == 0U || opc == 3U) value = left & immediate;
        else if (opc == 1U) value = left | immediate;
        else value = left ^ immediate;
        value &= widthMask;
        if (rd != 31U) x[rd] = value;
        if (opc == 3U) {
            n = ((value >> (width - 1U)) & 1U) != 0;
            z = value == 0;
            c = false;
            v = false;
        }
        return true;
    }

    // Logical shifted-register: AND, ORR, EOR and ANDS.
    if ((ins & 0x1F000000U) == 0x0A000000U) {
        const bool is64 = (ins >> 31) != 0;
        const unsigned opc = (ins >> 29) & 3U;
        const bool invert = ((ins >> 21) & 1U) != 0;
        const unsigned shiftType = (ins >> 22) & 3U;
        const unsigned amount = (ins >> 10) & 0x3FU;
        const uint8_t rm = static_cast<uint8_t>((ins >> 16) & 31U);
        const uint8_t rn = static_cast<uint8_t>((ins >> 5) & 31U);
        const uint8_t rd = static_cast<uint8_t>(ins & 31U);
        const uint64_t mask = is64 ? UINT64_MAX : UINT32_MAX;
        if (shiftType == 3U || (!is64 && amount >= 32)) {
            result.reason = CpuStopReason::InvalidInstruction;
            result.exceptionCode = ins;
            return false;
        }
        uint64_t right = (rm == 31 ? 0 : x[rm]) & mask;
        if (shiftType == 0U) right = (right << amount) & mask;
        else if (shiftType == 1U) right >>= amount;
        else if (amount != 0) {
            const unsigned width = is64 ? 64U : 32U;
            const bool sign = ((right >> (width - 1U)) & 1U) != 0;
            right = (right >> amount) | (sign ? (mask << (width - amount)) : 0);
        }
        // The N bit selects the inverted operand aliases: BIC, ORN, EON,
        // and BICS. Inversion happens after the selected shift operation.
        if (invert) right = (~right) & mask;
        const uint64_t left = (rn == 31 ? 0 : x[rn]) & mask;
        uint64_t value = 0;
        if (opc == 0U || opc == 3U) value = left & right;
        else if (opc == 1U) value = left | right;
        else value = left ^ right;
        value &= mask;
        if (rd != 31) x[rd] = value;
        if (opc == 3U) {
            n = ((value >> (is64 ? 63U : 31U)) & 1U) != 0;
            z = value == 0;
            c = false;
            v = false;
        }
        return true;
    }

    // Conditional select family: CSEL, CSINC, CSINV and CSNEG.
    if ((ins & 0x1FE00000U) == 0x1A800000U) {
        const bool is64 = (ins >> 31) != 0;
        const bool invert = ((ins >> 30) & 1U) != 0;
        const bool increment = ((ins >> 10) & 1U) != 0;
        const uint8_t rm = static_cast<uint8_t>((ins >> 16) & 31U);
        const uint8_t condition = static_cast<uint8_t>((ins >> 12) & 0xFU);
        const uint8_t rn = static_cast<uint8_t>((ins >> 5) & 31U);
        const uint8_t rd = static_cast<uint8_t>(ins & 31U);
        const uint64_t mask = is64 ? UINT64_MAX : UINT32_MAX;
        uint64_t value = conditionPassed(condition)
                ? (rn == 31 ? 0 : x[rn])
                : (rm == 31 ? 0 : x[rm]);
        if (!conditionPassed(condition)) {
            if (invert && increment) value = ~value + 1U; // CSNEG
            else if (invert) value = ~value;              // CSINV
            else if (increment) value = value + 1U;       // CSINC
        }
        value &= mask;
        if (rd != 31) x[rd] = value;
        return true;
    }

    // Variable shifts: LSLV, LSRV, ASRV and RORV.
    if ((ins & 0x1FE0FC00U) == 0x1AC02000U ||
        (ins & 0x1FE0FC00U) == 0x1AC02400U ||
        (ins & 0x1FE0FC00U) == 0x1AC02800U ||
        (ins & 0x1FE0FC00U) == 0x1AC02C00U) {
        const bool is64 = (ins >> 31) != 0;
        const unsigned operation = (ins >> 10) & 3U;
        const uint8_t rm = static_cast<uint8_t>((ins >> 16) & 31U);
        const uint8_t rn = static_cast<uint8_t>((ins >> 5) & 31U);
        const uint8_t rd = static_cast<uint8_t>(ins & 31U);
        const unsigned width = is64 ? 64U : 32U;
        const uint64_t mask = is64 ? UINT64_MAX : UINT32_MAX;
        const uint64_t value = (rn == 31 ? 0 : x[rn]) & mask;
        const unsigned amount = static_cast<unsigned>(
                (rm == 31 ? 0 : x[rm]) & (width - 1U));
        uint64_t shifted = value;
        if (operation == 0U) shifted = (value << amount) & mask;
        else if (operation == 1U) shifted = value >> amount;
        else if (operation == 2U) {
            const bool sign = ((value >> (width - 1U)) & 1U) != 0;
            shifted = amount == 0U ? value :
                    ((value >> amount) | (sign ? (mask << (width - amount)) : 0U));
        } else if (amount != 0U) {
            shifted = ((value >> amount) | (value << (width - amount))) & mask;
        }
        if (rd != 31) x[rd] = shifted & mask;
        return true;
    }

    // ADD/SUB shifted register (LSL, LSR or ASR; no flag update).
    if ((ins & 0x1F200000U) == 0x0B000000U) {
        const bool is64 = (ins >> 31) != 0;
        const bool subtract = ((ins >> 30) & 1U) != 0;
        const unsigned shiftType = (ins >> 22) & 3U;
        const unsigned amount = (ins >> 10) & 0x3FU;
        const uint8_t rm = static_cast<uint8_t>((ins >> 16) & 31U);
        const uint8_t rn = static_cast<uint8_t>((ins >> 5) & 31U);
        const uint8_t rd = static_cast<uint8_t>(ins & 31U);
        const uint64_t mask = is64 ? UINT64_MAX : UINT32_MAX;
        if ((!is64 && amount >= 32) || shiftType == 3U) { result.reason = CpuStopReason::InvalidInstruction; result.exceptionCode = ins; return false; }
        uint64_t right = (rm == 31 ? 0 : x[rm]) & mask;
        if (shiftType == 0U) right = (right << amount) & mask;
        else if (shiftType == 1U) right >>= amount;
        else if (amount != 0) {
            const unsigned width = is64 ? 64U : 32U;
            const uint64_t sign = (right >> (width - 1U)) & 1U;
            right = (right >> amount) | (sign ? (mask << (width - amount)) : 0);
        }
        const uint64_t left = (rn == 31 ? 0 : x[rn]) & mask;
        const uint64_t value = (subtract ? left - right : left + right) & mask;
        const bool setFlags = ((ins >> 29) & 1U) != 0;
        if (setFlags) {
            const unsigned signBit = is64 ? 63U : 31U;
            n = ((value >> signBit) & 1U) != 0;
            z = value == 0;
            if (subtract) {
                c = left >= right;
                v = (((left ^ right) & (left ^ value)) >> signBit & 1U) != 0;
            } else {
                c = value < left;
                v = ((~(left ^ right) & (left ^ value)) >> signBit & 1U) != 0;
            }
        }
        if (rd != 31) x[rd] = value;
        return true;
    }

    // One-source integer operations: RBIT, REV16/32/64, CLZ and CLS.
    if ((ins & 0x5FFFFC00U) == 0x5AC00000U ||
        (ins & 0x5FFFFC00U) == 0x5AC00400U ||
        (ins & 0x5FFFFC00U) == 0x5AC00800U ||
        (ins & 0x5FFFFC00U) == 0x5AC00C00U ||
        (ins & 0x5FFFFC00U) == 0x5AC01000U ||
        (ins & 0x5FFFFC00U) == 0x5AC01400U) {
        const bool is64 = (ins >> 31) != 0;
        const unsigned operation = (ins >> 10) & 0x3FU;
        const uint8_t rn = static_cast<uint8_t>((ins >> 5) & 31U);
        const uint8_t rd = static_cast<uint8_t>(ins & 31U);
        const unsigned width = is64 ? 64U : 32U;
        const uint64_t mask = is64 ? UINT64_MAX : UINT32_MAX;
        const uint64_t source = (rn == 31 ? 0 : x[rn]) & mask;
        uint64_t value = 0;
        if (operation == 0U) {
            for (unsigned bit = 0; bit < width; ++bit)
                value |= ((source >> bit) & 1U) << (width - 1U - bit);
        } else if (operation == 1U) {
            for (unsigned byte = 0; byte < width / 8U; ++byte) {
                const unsigned target = byte ^ 1U;
                if (target < width / 8U)
                    value |= ((source >> (byte * 8U)) & 0xFFU) << (target * 8U);
            }
        } else if (operation == 2U) {
            if (is64) {
                const uint32_t low = __builtin_bswap32(static_cast<uint32_t>(source));
                const uint32_t high = __builtin_bswap32(static_cast<uint32_t>(source >> 32));
                value = uint64_t{low} | (uint64_t{high} << 32);
            } else {
                value = __builtin_bswap32(static_cast<uint32_t>(source));
            }
        } else if (operation == 3U) {
            value = is64 ? __builtin_bswap64(source)
                         : __builtin_bswap32(static_cast<uint32_t>(source));
        } else if (operation == 4U) {
            value = source == 0 ? width :
                (is64 ? static_cast<unsigned>(__builtin_clzll(source))
                      : static_cast<unsigned>(__builtin_clz(static_cast<uint32_t>(source))));
        } else if (operation == 5U) {
            const bool negative = ((source >> (width - 1U)) & 1U) != 0;
            const uint64_t shifted = (negative ? ~source : source) & mask;
            value = shifted == 0 ? width - 1U :
                (is64 ? static_cast<unsigned>(__builtin_clzll(shifted)) - 1U
                      : static_cast<unsigned>(__builtin_clz(static_cast<uint32_t>(shifted))) - 1U);
        } else {
            result.reason = CpuStopReason::InvalidInstruction;
            result.exceptionCode = ins;
            return false;
        }
        if (rd != 31) x[rd] = value & mask;
        return true;
    }

    // High half of a 64x64-bit product: SMULH and UMULH.
    if ((ins & 0x7FE0FC00U) == 0x1B407C00U ||
        (ins & 0x7FE0FC00U) == 0x1BC07C00U) {
        const bool isUnsigned = ((ins >> 23) & 1U) != 0;
        const uint8_t rm = static_cast<uint8_t>((ins >> 16) & 31U);
        const uint8_t rn = static_cast<uint8_t>((ins >> 5) & 31U);
        const uint8_t rd = static_cast<uint8_t>(ins & 31U);
        const uint64_t left = rn == 31U ? 0U : x[rn];
        const uint64_t right = rm == 31U ? 0U : x[rm];
        uint64_t high;
        if (isUnsigned) {
            const unsigned __int128 product =
                static_cast<unsigned __int128>(left) * right;
            high = static_cast<uint64_t>(product >> 64U);
        } else {
            const __int128 product =
                static_cast<__int128>(static_cast<int64_t>(left)) *
                static_cast<__int128>(static_cast<int64_t>(right));
            high = static_cast<uint64_t>(product >> 64U);
        }
        if (rd != 31U) x[rd] = high;
        return true;
    }

    // Long integer multiply-add/subtract: SMADDL, SMSUBL, UMADDL and UMSUBL.
    // The 32-bit operands are extended to 64 bits before multiplication.
    if ((ins & 0x7F200000U) == 0x1B200000U) {
        const bool subtract = ((ins >> 15) & 1U) != 0;
        const bool isUnsigned = ((ins >> 23) & 1U) != 0;
        const uint8_t rm = static_cast<uint8_t>((ins >> 16) & 31U);
        const uint8_t ra = static_cast<uint8_t>((ins >> 10) & 31U);
        const uint8_t rn = static_cast<uint8_t>((ins >> 5) & 31U);
        const uint8_t rd = static_cast<uint8_t>(ins & 31U);
        const uint32_t leftBits = rn == 31U ? 0U : static_cast<uint32_t>(x[rn]);
        const uint32_t rightBits = rm == 31U ? 0U : static_cast<uint32_t>(x[rm]);
        const int64_t leftSigned = static_cast<int32_t>(leftBits);
        const int64_t rightSigned = static_cast<int32_t>(rightBits);
        const uint64_t product = isUnsigned
            ? static_cast<uint64_t>(leftBits) * static_cast<uint64_t>(rightBits)
            : static_cast<uint64_t>(leftSigned * rightSigned);
        const uint64_t addend = ra == 31U ? 0U : x[ra];
        const uint64_t value = subtract ? product - addend : product + addend;
        if (rd != 31U) x[rd] = value;
        return true;
    }

    // Integer multiply-add/subtract: MADD/MSUB (32- and 64-bit).
    if ((ins & 0x1F800000U) == 0x1B000000U) {
        const bool is64 = (ins >> 31) != 0;
        const bool subtract = ((ins >> 15) & 1U) != 0;
        const uint8_t rm = static_cast<uint8_t>((ins >> 16) & 31U);
        const uint8_t ra = static_cast<uint8_t>((ins >> 10) & 31U);
        const uint8_t rn = static_cast<uint8_t>((ins >> 5) & 31U);
        const uint8_t rd = static_cast<uint8_t>(ins & 31U);
        const uint64_t mask = is64 ? UINT64_MAX : UINT32_MAX;
        const uint64_t left = (rn == 31 ? 0 : x[rn]) & mask;
        const uint64_t right = (rm == 31 ? 0 : x[rm]) & mask;
        const uint64_t addend = (ra == 31 ? 0 : x[ra]) & mask;
        const uint64_t product = (left * right) & mask;
        const uint64_t value = (subtract ? product - addend : product + addend) & mask;
        if (rd != 31) x[rd] = value;
        return true;
    }

    // Integer division: UDIV and SDIV. Division by zero returns zero as
    // specified by AArch64; signed overflow returns the dividend.
    if ((ins & 0x7FE0FC00U) == 0x1AC00800U ||
        (ins & 0x7FE0FC00U) == 0x1AC00C00U) {
        const bool is64 = (ins >> 31) != 0;
        const bool isSigned = (ins & 0x400U) != 0;
        const uint8_t rm = static_cast<uint8_t>((ins >> 16) & 31U);
        const uint8_t rn = static_cast<uint8_t>((ins >> 5) & 31U);
        const uint8_t rd = static_cast<uint8_t>(ins & 31U);
        const uint64_t mask = is64 ? UINT64_MAX : UINT32_MAX;
        const uint64_t dividend = (rn == 31 ? 0 : x[rn]) & mask;
        const uint64_t divisor = (rm == 31 ? 0 : x[rm]) & mask;
        uint64_t value = 0;
        if (divisor != 0) {
            if (!isSigned) {
                value = dividend / divisor;
            } else if (is64) {
                const int64_t a = static_cast<int64_t>(dividend);
                const int64_t b = static_cast<int64_t>(divisor);
                value = (a == INT64_MIN && b == -1)
                    ? dividend : static_cast<uint64_t>(a / b);
            } else {
                const int32_t a = static_cast<int32_t>(dividend);
                const int32_t b = static_cast<int32_t>(divisor);
                value = (a == INT32_MIN && b == -1)
                    ? dividend : static_cast<uint32_t>(a / b);
            }
        }
        if (rd != 31) x[rd] = value & mask;
        return true;
    }

    // Variable shifts: LSLV, LSRV, ASRV and RORV.
    if ((ins & 0x1FE0FC00U) == 0x1AC02000U) {
        const bool is64 = (ins >> 31) != 0;
        const unsigned width = is64 ? 64U : 32U;
        const uint8_t rm = static_cast<uint8_t>((ins >> 16) & 31U);
        const uint8_t rn = static_cast<uint8_t>((ins >> 5) & 31U);
        const uint8_t rd = static_cast<uint8_t>(ins & 31U);
        const unsigned operation = (ins >> 10) & 3U;
        const uint64_t mask = is64 ? UINT64_MAX : UINT32_MAX;
        const uint64_t value = (rn == 31U ? 0U : x[rn]) & mask;
        const uint64_t shiftSource = rm == 31U ? 0U : x[rm];
        const unsigned amount = static_cast<unsigned>(shiftSource & (width - 1U));
        uint64_t shifted = value;
        switch (operation) {
        case 0U:
            shifted = (value << amount) & mask;
            break;
        case 1U:
            shifted = value >> amount;
            break;
        case 2U: {
            const bool sign = ((value >> (width - 1U)) & 1U) != 0;
            shifted = amount == 0U ? value :
                ((value >> amount) | (sign ? (mask << (width - amount)) : 0U));
            break;
        }
        case 3U:
            if (amount != 0U)
                shifted = (value >> amount) | (value << (width - amount));
            break;
        }
        if (rd != 31U) x[rd] = shifted & mask;
        return true;
    }

    // One-source integer operations: RBIT, REV16/32/64, CLZ and CLS.
    if ((ins & 0x5FE00000U) == 0x5AC00000U) {
        const bool is64 = (ins >> 31) != 0;
        const unsigned width = is64 ? 64U : 32U;
        const unsigned operation = (ins >> 10) & 0x3FU;
        const uint8_t rn = static_cast<uint8_t>((ins >> 5) & 31U);
        const uint8_t rd = static_cast<uint8_t>(ins & 31U);
        const uint64_t mask = is64 ? UINT64_MAX : UINT32_MAX;
        const uint64_t source = (rn == 31U ? 0U : x[rn]) & mask;
        uint64_t value = 0;
        if (operation == 0U) {
            for (unsigned bit = 0; bit < width; ++bit)
                value |= ((source >> bit) & 1U) << (width - 1U - bit);
        } else if (operation >= 1U && operation <= 3U) {
            const unsigned chunk = operation == 1U ? 2U :
                                   operation == 2U ? 4U : width / 8U;
            if (chunk > width / 8U) {
                result.reason = CpuStopReason::InvalidInstruction;
                result.exceptionCode = ins;
                return false;
            }
            const unsigned bytes = chunk;
            for (unsigned base = 0; base < width / 8U; base += bytes) {
                for (unsigned i = 0; i < bytes; ++i) {
                    const unsigned from = base + i;
                    const unsigned to = base + (bytes - 1U - i);
                    value |= ((source >> (from * 8U)) & 0xFFU) << (to * 8U);
                }
            }
        } else if (operation == 4U) {
            unsigned count = 0;
            while (count < width && ((source >> (width - 1U - count)) & 1U) == 0U)
                ++count;
            value = count;
        } else if (operation == 5U) {
            const bool sign = ((source >> (width - 1U)) & 1U) != 0;
            unsigned count = 0;
            while (count < width - 1U) {
                const bool bit = ((source >> (width - 2U - count)) & 1U) != 0;
                if (bit != sign) break;
                ++count;
            }
            value = count;
        } else {
            result.reason = CpuStopReason::InvalidInstruction;
            result.exceptionCode = ins;
            return false;
        }
        if (rd != 31U) x[rd] = value & mask;
        return true;
    }

    // Test bit and branch (TBZ/TBNZ), including bit 32..63.
    if ((ins & 0x7E000000U) == 0x36000000U) {
        const unsigned bit = (((ins >> 31) & 1U) << 5) | ((ins >> 19) & 0x1FU);
        const bool nonzero = ((ins >> 24) & 1U) != 0;
        const uint8_t rt = static_cast<uint8_t>(ins & 31U);
        const uint64_t value = rt == 31 ? 0 : x[rt];
        const bool set = ((value >> bit) & 1U) != 0;
        if (set == nonzero) {
            const int64_t offset = static_cast<int64_t>(
                    signExtend((ins >> 5) & 0x3FFFU, 14) << 2);
            pc = static_cast<uint64_t>(static_cast<int64_t>(instructionPc) + offset);
        }
        return true;
    }

    // Scalar integer LDR literal and LDRSW literal (PC-relative).
    if ((ins & 0x3B000000U) == 0x18000000U && (ins & 0x04000000U) == 0) {
        const unsigned opc = (ins >> 30) & 3U;
        if (opc == 3U) {
            result.reason = CpuStopReason::InvalidInstruction;
            result.exceptionCode = ins;
            return false;
        }
        const uint64_t address = static_cast<uint64_t>(
                static_cast<int64_t>(instructionPc) +
                static_cast<int64_t>(signExtend((ins >> 5) & 0x7FFFFU, 19) << 2));
        const uint8_t rt = static_cast<uint8_t>(ins & 31U);
        uint64_t value = 0;
        const size_t width = opc == 1U ? 8U : 4U;
        if (!memory.read(address, &value, width)) {
            result.reason = CpuStopReason::MemoryFault;
            result.exceptionCode = static_cast<uint32_t>(address);
            return false;
        }
        if (opc == 2U) value = static_cast<uint64_t>(static_cast<int64_t>(
                static_cast<int32_t>(static_cast<uint32_t>(value))));
        else if (opc == 0U) value = static_cast<uint32_t>(value);
        if (rt != 31) x[rt] = value;
        return true;
    }

    // Unscaled and pre/post-indexed integer loads/stores (LDUR/STUR, LDTR/STTR
    // encodings excluded). This covers byte, halfword, word and doubleword.
    if ((ins & 0x3B200000U) == 0x38000000U) {
        const unsigned sizeLog2 = (ins >> 30) & 3U;
        const unsigned width = 1U << sizeLog2;
        const unsigned mode = (ins >> 10) & 3U;
        const unsigned opc = (ins >> 22) & 3U;
        if (mode == 2U || (opc == 2U && width == 8U) ||
            (opc == 3U && width >= 4U)) {
            result.reason = CpuStopReason::InvalidInstruction;
            result.exceptionCode = ins;
            return false;
        }
        const bool load = opc != 0U;
        const uint8_t rn = static_cast<uint8_t>((ins >> 5) & 31U);
        const uint8_t rt = static_cast<uint8_t>(ins & 31U);
        const uint64_t base = rn == 31 ? sp : x[rn];
        const int64_t offset = static_cast<int64_t>(signExtend((ins >> 12) & 0x1FFU, 9));
        const uint64_t address = mode == 1U ? base :
                static_cast<uint64_t>(static_cast<int64_t>(base) + offset);
        uint64_t value = rt == 31 ? 0 : x[rt];
        if (load) {
            if (!memory.read(address, &value, width)) {
                result.reason = CpuStopReason::MemoryFault;
                result.exceptionCode = static_cast<uint32_t>(address);
                return false;
            }
            if (opc == 2U || opc == 3U) {
                value = signExtend(value, width * 8U);
                if (opc == 3U) value = static_cast<uint32_t>(value);
            } else if (width == 4U) {
                value = static_cast<uint32_t>(value);
            }
            if (rt != 31) x[rt] = value;
        } else if (!memory.write(address, &value, width)) {
            result.reason = CpuStopReason::MemoryFault;
            result.exceptionCode = static_cast<uint32_t>(address);
            return false;
        }
        if (mode == 1U || mode == 3U) {
            const uint64_t updated = static_cast<uint64_t>(static_cast<int64_t>(base) + offset);
            if (rn == 31) sp = updated;
            else x[rn] = updated;
        }
        return true;
    }

    // Register-offset integer loads/stores with UXTW, LSL, SXTW or SXTX.
    if ((ins & 0x3B200C00U) == 0x38200800U && (ins & 0x04000000U) == 0) {
        const unsigned sizeLog2 = (ins >> 30) & 3U;
        const unsigned width = 1U << sizeLog2;
        const unsigned opc = (ins >> 22) & 3U;
        const unsigned option = (ins >> 13) & 7U;
        const bool scaled = ((ins >> 12) & 1U) != 0;
        if ((option != 2U && option != 3U && option != 6U && option != 7U) ||
            (opc == 2U && width == 8U) || (opc == 3U && width >= 4U)) {
            result.reason = CpuStopReason::InvalidInstruction;
            result.exceptionCode = ins;
            return false;
        }
        const uint8_t rm = static_cast<uint8_t>((ins >> 16) & 31U);
        const uint8_t rn = static_cast<uint8_t>((ins >> 5) & 31U);
        const uint8_t rt = static_cast<uint8_t>(ins & 31U);
        const uint64_t base = rn == 31 ? sp : x[rn];
        const uint64_t index = rm == 31 ? 0 : x[rm];
        uint64_t offset = 0;
        if (option == 2U) offset = static_cast<uint32_t>(index);
        else if (option == 3U) offset = index;
        else if (option == 6U) offset = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(index)));
        else offset = index;
        if (scaled) offset <<= sizeLog2;
        const uint64_t address = base + offset;
        uint64_t value = rt == 31 ? 0 : x[rt];
        if (opc == 0U) {
            if (!memory.write(address, &value, width)) {
                result.reason = CpuStopReason::MemoryFault;
                result.exceptionCode = static_cast<uint32_t>(address);
                return false;
            }
        } else {
            if (!memory.read(address, &value, width)) {
                result.reason = CpuStopReason::MemoryFault;
                result.exceptionCode = static_cast<uint32_t>(address);
                return false;
            }
            if (opc == 2U || opc == 3U) {
                value = signExtend(value, width * 8U);
                if (opc == 3U) value = static_cast<uint32_t>(value);
            } else if (width == 4U) {
                value = static_cast<uint32_t>(value);
            }
            if (rt != 31) x[rt] = value;
        }
        return true;
    }

    // Unsigned-immediate scalar integer and FP LDR/STR.
    if ((ins & 0x3B000000U) == 0x39000000U) {
        const bool fpTransfer = (ins & 0x04000000U) != 0;
        const unsigned sizeLog2 = (ins >> 30) & 3U;
        const unsigned width = 1U << sizeLog2;
        const unsigned opc = (ins >> 22) & 3U;
        if (fpTransfer) {
            // Scalar S/D transfers use opc=0 for STR and opc=1 for LDR.
            if (opc > 1U || width < 4U) {
                result.reason = CpuStopReason::InvalidInstruction;
                result.exceptionCode = ins;
                return false;
            }
            const uint8_t rn = static_cast<uint8_t>((ins >> 5) & 31U);
            const uint8_t rt = static_cast<uint8_t>(ins & 31U);
            const uint64_t base = rn == 31 ? sp : x[rn];
            const uint64_t address = base + (uint64_t{(ins >> 10) & 0xFFFU} * width);
            if (opc == 0U) {
                if (!memory.write(address, &fp[rt], width)) {
                    result.reason = CpuStopReason::MemoryFault;
                    result.exceptionCode = static_cast<uint32_t>(address);
                    return false;
                }
            } else {
                uint64_t value = 0;
                if (!memory.read(address, &value, width)) {
                    result.reason = CpuStopReason::MemoryFault;
                    result.exceptionCode = static_cast<uint32_t>(address);
                    return false;
                }
                fp[rt] = value;
            }
            return true;
        }
        if ((opc == 2U && width == 8U) || (opc == 3U && width >= 4U)) {
            result.reason = CpuStopReason::InvalidInstruction;
            result.exceptionCode = ins;
            return false;
        }

        const uint8_t rn = static_cast<uint8_t>((ins >> 5) & 31U);
        const uint8_t rt = static_cast<uint8_t>(ins & 31U);
        const uint64_t base = rn == 31 ? sp : x[rn];
        const uint64_t address = base + (uint64_t{(ins >> 10) & 0xFFFU} * width);
        std::array<uint8_t, 8> bytes{};
        if (opc == 0U) {
            const uint64_t value = rt == 31 ? 0 : x[rt];
            std::memcpy(bytes.data(), &value, width);
            if (!memory.write(address, bytes.data(), width)) {
                result.reason = CpuStopReason::MemoryFault;
                result.exceptionCode = static_cast<uint32_t>(address);
                return false;
            }
        } else {
            if (!memory.read(address, bytes.data(), width)) {
                result.reason = CpuStopReason::MemoryFault;
                result.exceptionCode = static_cast<uint32_t>(address);
                return false;
            }
            uint64_t value = 0;
            std::memcpy(&value, bytes.data(), width);
            if (opc == 2U || opc == 3U) {
                const unsigned sourceBits = width * 8U;
                value = signExtend(value, sourceBits);
                if (opc == 3U) value = static_cast<uint32_t>(value);
            }
            if (rt != 31) x[rt] = value;
        }
        return true;
    }

    // SIMD/FP register-pair transfers: STP/LDP S and D registers.
    if ((ins & 0x3E000000U) == 0x2C000000U) {
        const unsigned opc = (ins >> 30) & 3U;
        const bool load = ((ins >> 22) & 1U) != 0;
        const unsigned mode = (ins >> 23) & 3U;
        if (opc > 1U || mode == 0U) {
            result.reason = CpuStopReason::InvalidInstruction;
            result.exceptionCode = ins;
            return false;
        }
        const unsigned width = opc == 0U ? 4U : 8U;
        const uint8_t rt = static_cast<uint8_t>(ins & 31U);
        const uint8_t rt2 = static_cast<uint8_t>((ins >> 10) & 31U);
        const uint8_t rn = static_cast<uint8_t>((ins >> 5) & 31U);
        const uint64_t base = rn == 31U ? sp : x[rn];
        const int64_t offset = static_cast<int64_t>(
                signExtend((ins >> 15) & 0x7FU, 7)) * static_cast<int64_t>(width);
        const uint64_t address = mode == 1U ? base :
                static_cast<uint64_t>(static_cast<int64_t>(base) + offset);
        std::array<uint8_t, 16> pairBytes{};
        if (load) {
            if (!memory.read(address, pairBytes.data(), width * 2U)) {
                result.reason = CpuStopReason::MemoryFault;
                result.exceptionCode = static_cast<uint32_t>(address);
                return false;
            }
            uint64_t first = 0, second = 0;
            std::memcpy(&first, pairBytes.data(), width);
            std::memcpy(&second, pairBytes.data() + width, width);
            fp[rt] = first;
            fp[rt2] = second;
        } else {
            std::memcpy(pairBytes.data(), &fp[rt], width);
            std::memcpy(pairBytes.data() + width, &fp[rt2], width);
            if (!memory.write(address, pairBytes.data(), width * 2U)) {
                result.reason = CpuStopReason::MemoryFault;
                result.exceptionCode = static_cast<uint32_t>(address);
                return false;
            }
        }
        if (mode == 1U || mode == 3U) {
            const uint64_t updated = static_cast<uint64_t>(
                    static_cast<int64_t>(base) + offset);
            if (rn == 31U) sp = updated;
            else x[rn] = updated;
        }
        return true;
    }

    // Load/store register pair: STP/LDP 32-bit and 64-bit, offset/pre/post-index.
    if ((ins & 0x3E000000U) == 0x28000000U) {
        const unsigned opc = (ins >> 30) & 3U;
        const bool load = ((ins >> 22) & 1U) != 0;
        const unsigned mode = (ins >> 23) & 3U;
        if ((opc != 0U && opc != 2U) || mode == 0U) {
            result.reason = CpuStopReason::InvalidInstruction;
            result.exceptionCode = ins;
            return false;
        }

        const unsigned width = opc == 2U ? 8U : 4U;
        const uint8_t rt = static_cast<uint8_t>(ins & 31U);
        const uint8_t rt2 = static_cast<uint8_t>((ins >> 10) & 31U);
        const uint8_t rn = static_cast<uint8_t>((ins >> 5) & 31U);
        const uint64_t base = rn == 31 ? sp : x[rn];
        const int64_t offset = static_cast<int64_t>(
                signExtend((ins >> 15) & 0x7FU, 7)) * static_cast<int64_t>(width);
        const uint64_t address = mode == 1U
                ? base : static_cast<uint64_t>(static_cast<int64_t>(base) + offset);
        std::array<uint8_t, 16> pairBytes{};
        if (load) {
            if (!memory.read(address, pairBytes.data(), width * 2U)) {
                result.reason = CpuStopReason::MemoryFault;
                result.exceptionCode = static_cast<uint32_t>(address);
                return false;
            }
            uint64_t first = 0, second = 0;
            std::memcpy(&first, pairBytes.data(), width);
            std::memcpy(&second, pairBytes.data() + width, width);
            if (rt != 31) x[rt] = first;
            if (rt2 != 31) x[rt2] = second;
        } else {
            const uint64_t first = rt == 31 ? 0 : x[rt];
            const uint64_t second = rt2 == 31 ? 0 : x[rt2];
            std::memcpy(pairBytes.data(), &first, width);
            std::memcpy(pairBytes.data() + width, &second, width);
            if (!memory.write(address, pairBytes.data(), width * 2U)) {
                result.reason = CpuStopReason::MemoryFault;
                result.exceptionCode = static_cast<uint32_t>(address);
                return false;
            }
        }
        if (mode == 1U || mode == 3U) {
            const uint64_t updated = static_cast<uint64_t>(static_cast<int64_t>(base) + offset);
            if (rn == 31) sp = updated;
            else x[rn] = updated;
        }
        return true;
    }

    // Conditional select family: CSEL, CSINC, CSINV and CSNEG.
    // These instructions are common in compiler-generated control flow and
    // preserve NZCV; the false arm applies the operation encoded by op/op2.
    if ((ins & 0x1FE00C00U) == 0x1A800000U) {
        const bool is64 = (ins >> 31) != 0;
        const bool invert = ((ins >> 30) & 1U) != 0;
        const unsigned operation = (ins >> 10) & 3U;
        const uint8_t rm = static_cast<uint8_t>((ins >> 16) & 31U);
        const uint8_t condition = static_cast<uint8_t>((ins >> 12) & 15U);
        const uint8_t rn = static_cast<uint8_t>((ins >> 5) & 31U);
        const uint8_t rd = static_cast<uint8_t>(ins & 31U);
        const uint64_t mask = is64 ? UINT64_MAX : UINT32_MAX;
        const uint64_t left = (rn == 31U ? 0U : x[rn]) & mask;
        const uint64_t right = (rm == 31U ? 0U : x[rm]) & mask;
        uint64_t value = left;
        if (!conditionPassed(condition)) {
            if (invert) {
                value = operation == 0U ? ~right : (uint64_t{0} - right);
            } else {
                value = operation == 0U ? right : (right + 1U);
            }
        }
        if (rd != 31U) x[rd] = value & mask;
        return true;
    }

    // RET (Xn), default X30
    if ((ins & 0xFFFFFC1FU) == 0xD65F0000U) {
        const uint8_t rn = static_cast<uint8_t>((ins >> 5) & 31U);
        pc = rn == 31 ? 0 : x[rn];
        return true;
    }

    // BR / BLR (Xn)
    if ((ins & 0xFFFFFC1FU) == 0xD61F0000U || (ins & 0xFFFFFC1FU) == 0xD63F0000U) {
        const bool link = (ins & 0x00200000U) != 0;
        const uint8_t rn = static_cast<uint8_t>((ins >> 5) & 31U);
        const uint64_t target = rn == 31 ? 0 : x[rn];
        if (link) x[30] = pc;
        pc = target;
        return true;
    }

    result.reason = CpuStopReason::InvalidInstruction;
    result.exceptionCode = ins;
    return false;
}

CpuRunResult Aarch64Cpu::run(GuestMemory& memory, uint64_t instructionBudget) {
    return run(memory, instructionBudget, SupervisorCallHandler{});
}

CpuRunResult Aarch64Cpu::run(GuestMemory& memory, uint64_t instructionBudget,
                             const SupervisorCallHandler& supervisorCallHandler) {
    CpuRunResult result{};
    while (result.instructions < instructionBudget) {
        uint32_t instruction = 0;
        if (!memory.fetch32(pc, instruction)) {
            result.reason = CpuStopReason::MemoryFault;
            result.exceptionCode = static_cast<uint32_t>(pc & 0xFFFFFFFFU);
            return result;
        }
        pc += 4;
        if (!execute(instruction, memory, result, &supervisorCallHandler)) {
            ++result.instructions;
            return result;
        }
        ++result.instructions;
    }
    result.reason = CpuStopReason::BudgetExhausted;
    return result;
}

} // namespace nosso
