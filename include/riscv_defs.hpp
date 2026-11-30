#pragma once

#include <cstdint>
#include <string>

namespace riscv {
constexpr std::uint32_t INSTRUCTION_SIZE = 4u;
inline std::int32_t sign_extend(std::uint32_t value, unsigned bits) { return static_cast<std::int32_t>((value ^ (1u << (bits - 1))) - (1u << (bits - 1))); }
inline unsigned reg(std::uint32_t instruction, unsigned shift) { return (instruction >> shift) & 0x1Fu; }
inline std::int32_t as_signed(std::uint32_t value) { return static_cast<std::int32_t>(value); }
} // namespace riscv
