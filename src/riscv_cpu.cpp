#include "riscv_cpu.hpp"
#include "riscv_defs.hpp"

#include <cstring>
#include <iomanip>
#include <iostream>
#include <sstream>

using namespace riscv;

namespace {
std::string reg_name(unsigned r) {
    return "x" + std::to_string(r);
}

std::int32_t b_imm(std::uint32_t insn) {
    const auto imm = ((insn >> 31) & 1u) << 12 | ((insn >> 7) & 1u) << 11 |
                     ((insn >> 25) & 0x3fu) << 5 | ((insn >> 8) & 0xfu) << 1;
    return sign_extend(imm, 13);
}

std::int32_t s_imm(std::uint32_t insn) {
    return sign_extend(((insn >> 25) << 5) | ((insn >> 7) & 0x1fu), 12);
}

std::int32_t j_imm(std::uint32_t insn) {
    const auto imm = ((insn >> 31) & 1u) << 20 | ((insn >> 12) & 0xffu) << 12 |
                     ((insn >> 20) & 1u) << 11 | ((insn >> 21) & 0x3ffu) << 1;
    return sign_extend(imm, 21);
}

std::string trace_assembly(std::uint32_t insn) {
    const auto op = insn & 0x7Fu;
    const auto rd = riscv::reg(insn, 7), rs1 = riscv::reg(insn, 15), rs2 = riscv::reg(insn, 20);
    const auto f3 = (insn >> 12) & 7u;
    const auto f7 = insn >> 25;
    std::ostringstream s;
    switch (op) {
    case 0x37: s << "lui " << reg_name(rd) << ", 0x" << std::hex << (insn & 0xfffff000u); break;
    case 0x17: s << "auipc " << reg_name(rd) << ", 0x" << std::hex << (insn & 0xfffff000u); break;
    case 0x6f: s << "jal " << reg_name(rd) << ", " << std::dec << j_imm(insn); break;
    case 0x67: s << (f3 == 0 ? "jalr " : "illegal ") << reg_name(rd) << ", "
                 << std::dec << sign_extend(insn >> 20, 12) << "(" << reg_name(rs1) << ")"; break;
    case 0x63: {
        const char* n = f3 == 0 ? "beq" : f3 == 1 ? "bne" : f3 == 4 ? "blt" :
                        f3 == 5 ? "bge" : f3 == 6 ? "bltu" : f3 == 7 ? "bgeu" : "illegal";
        s << n << " " << reg_name(rs1) << ", " << reg_name(rs2) << ", " << std::dec << b_imm(insn);
        break;
    }
    case 0x03: {
        const char* n = f3 == 0 ? "lb" : f3 == 1 ? "lh" : f3 == 2 ? "lw" :
                        f3 == 4 ? "lbu" : f3 == 5 ? "lhu" : "illegal";
        s << n << " " << reg_name(rd) << ", " << std::dec << sign_extend(insn >> 20, 12)
          << "(" << reg_name(rs1) << ")";
        break;
    }
    case 0x23: {
        const char* n = f3 == 0 ? "sb" : f3 == 1 ? "sh" : f3 == 2 ? "sw" : "illegal";
        s << n << " " << reg_name(rs2) << ", " << std::dec << s_imm(insn)
          << "(" << reg_name(rs1) << ")";
        break;
    }
    case 0x13:
        if (f3 == 1 || f3 == 5) {
            const char* n = f3 == 1 ? (f7 == 0 ? "slli" : "illegal") :
                            (f7 == 0 ? "srli" : f7 == 0x20 ? "srai" : "illegal");
            s << n << " " << reg_name(rd) << ", " << reg_name(rs1) << ", " << std::dec << (rs2 & 31);
        } else {
            const char* n = f3 == 0 ? "addi" : f3 == 2 ? "slti" : f3 == 3 ? "sltiu" :
                            f3 == 4 ? "xori" : f3 == 6 ? "ori" : f3 == 7 ? "andi" : "illegal";
            s << n << " " << reg_name(rd) << ", " << reg_name(rs1) << ", "
              << std::dec << sign_extend(insn >> 20, 12);
        }
        break;
    case 0x33: {
        const char* n = "illegal";
        if (f3 == 0) n = f7 == 0 ? "add" : f7 == 0x20 ? "sub" : "illegal";
        else if (f3 == 1) n = f7 == 0 ? "sll" : "illegal";
        else if (f3 == 2) n = f7 == 0 ? "slt" : "illegal";
        else if (f3 == 3) n = f7 == 0 ? "sltu" : "illegal";
        else if (f3 == 4) n = f7 == 0 ? "xor" : "illegal";
        else if (f3 == 5) n = f7 == 0 ? "srl" : f7 == 0x20 ? "sra" : "illegal";
        else if (f3 == 6) n = f7 == 0 ? "or" : "illegal";
        else if (f3 == 7) n = f7 == 0 ? "and" : "illegal";
        s << n << " " << reg_name(rd) << ", " << reg_name(rs1) << ", " << reg_name(rs2);
        break;
    }
    case 0x0f: s << (f3 == 0 ? "fence" : f3 == 1 ? "fence.i" : "illegal"); break;
    case 0x73: s << (insn == 0x00000073u ? "ecall" : insn == 0x00100073u ? "ebreak" : "system"); break;
    default: s << "unknown";
    }
    return s.str();
}
} // namespace

RiscvCpu::RiscvCpu(sc_core::sc_module_name name, std::uint32_t entry)
    : sc_core::sc_module(name), bus("bus"), clk("clk"), pc_(entry) {
    SC_THREAD(run);
    sensitive << clk.pos();
}

std::uint32_t RiscvCpu::access(std::uint32_t address, unsigned size, std::uint32_t value, bool write) {
    unsigned char bytes[4] = {};
    for (unsigned i = 0; i < size; ++i) bytes[i] = static_cast<unsigned char>(value >> (8 * i));
    tlm::tlm_generic_payload tx;
    sc_core::sc_time delay = sc_core::SC_ZERO_TIME;
    tx.set_command(write ? tlm::TLM_WRITE_COMMAND : tlm::TLM_READ_COMMAND);
    tx.set_address(address);
    tx.set_data_ptr(bytes);
    tx.set_data_length(size);
    tx.set_streaming_width(size);
    tx.set_byte_enable_ptr(nullptr);
    tx.set_dmi_allowed(false);
    tx.set_response_status(tlm::TLM_INCOMPLETE_RESPONSE);
    bus->b_transport(tx, delay);
    if (tx.is_response_error()) {
        failed_ = true;
        halted_ = true;
        stop_reason_ = "TLM access error at 0x" + [&] { std::ostringstream s; s << std::hex << address; return s.str(); }();
        return 0;
    }
    if (write) return 0;
    std::uint32_t result = 0;
    for (unsigned i = 0; i < size; ++i) result |= static_cast<std::uint32_t>(bytes[i]) << (8 * i);
    return result;
}

std::uint32_t RiscvCpu::fetch() {
    if (pc_ & 3u) { failed_ = halted_ = true; stop_reason_ = "misaligned instruction address"; return 0; }
    return access(pc_, 4, 0, false);
}

std::uint32_t RiscvCpu::load(std::uint32_t address, unsigned size, bool signed_value) {
    if (address % size) { failed_ = halted_ = true; stop_reason_ = "misaligned load"; return 0; }
    const auto value = access(address, size, 0, false);
    return signed_value ? static_cast<std::uint32_t>(sign_extend(value, size * 8)) : value;
}

void RiscvCpu::store(std::uint32_t address, unsigned size, std::uint32_t value) {
    if (address % size) { failed_ = halted_ = true; stop_reason_ = "misaligned store"; return; }
    access(address, size, value, true);
}

void RiscvCpu::mark(const std::string& name) { coverage_.insert(name); }

void RiscvCpu::illegal(std::uint32_t instruction, const std::string& reason) {
    std::ostringstream message;
    message << reason << " instruction=0x" << std::hex << instruction << " pc=0x" << pc_;
    failed_ = halted_ = true;
    stop_reason_ = message.str();
}

void RiscvCpu::execute(std::uint32_t insn) {
    const auto opcode = insn & 0x7Fu;
    const auto rd = riscv::reg(insn, 7), rs1 = riscv::reg(insn, 15), rs2 = riscv::reg(insn, 20);
    const auto funct3 = (insn >> 12) & 7u;
    const auto funct7 = insn >> 25;
    const auto old_pc = pc_;
    auto next_pc = pc_ + 4;

    switch (opcode) {
    case 0x37: // LUI
        regs_[rd] = insn & 0xfffff000u; mark("LUI"); break;
    case 0x17: // AUIPC
        regs_[rd] = old_pc + (insn & 0xfffff000u); mark("AUIPC"); break;
    case 0x6f: { // JAL
        const auto imm = ((insn >> 31) & 1u) << 20 | ((insn >> 12) & 0xffu) << 12 |
                         ((insn >> 20) & 1u) << 11 | ((insn >> 21) & 0x3ffu) << 1;
        if (rd) regs_[rd] = next_pc;
        next_pc = old_pc + static_cast<std::uint32_t>(sign_extend(imm, 21)); mark("JAL"); break;
    }
    case 0x67: { // JALR
        if (funct3 != 0) { illegal(insn, "invalid JALR"); break; }
        const auto imm = sign_extend(insn >> 20, 12);
        const auto target = (regs_[rs1] + imm) & ~1u;
        if (rd) regs_[rd] = next_pc;
        next_pc = target; mark("JALR"); break;
    }
    case 0x63: { // BRANCH
        const auto imm = ((insn >> 31) & 1u) << 12 | ((insn >> 7) & 1u) << 11 |
                         ((insn >> 25) & 0x3fu) << 5 | ((insn >> 8) & 0xfu) << 1;
        bool take = false;
        switch (funct3) {
        case 0: take = regs_[rs1] == regs_[rs2]; mark("BEQ"); break;
        case 1: take = regs_[rs1] != regs_[rs2]; mark("BNE"); break;
        case 4: take = as_signed(regs_[rs1]) < as_signed(regs_[rs2]); mark("BLT"); break;
        case 5: take = as_signed(regs_[rs1]) >= as_signed(regs_[rs2]); mark("BGE"); break;
        case 6: take = regs_[rs1] < regs_[rs2]; mark("BLTU"); break;
        case 7: take = regs_[rs1] >= regs_[rs2]; mark("BGEU"); break;
        default: illegal(insn, "invalid branch");
        }
        if (take) next_pc = old_pc + static_cast<std::uint32_t>(sign_extend(imm, 13)); break;
    }
    case 0x03: { // LOAD
        const auto imm = sign_extend(insn >> 20, 12);
        const auto address = regs_[rs1] + imm;
        std::uint32_t value = 0;
        switch (funct3) {
        case 0: value = load(address, 1, true); mark("LB"); break;
        case 1: value = load(address, 2, true); mark("LH"); break;
        case 2: value = load(address, 4, false); mark("LW"); break;
        case 4: value = load(address, 1, false); mark("LBU"); break;
        case 5: value = load(address, 2, false); mark("LHU"); break;
        default: illegal(insn, "invalid load");
        }
        if (rd && !halted_) regs_[rd] = value; break;
    }
    case 0x23: { // STORE
        const auto imm = ((insn >> 25) << 5) | ((insn >> 7) & 0x1fu);
        const auto address = regs_[rs1] + static_cast<std::uint32_t>(sign_extend(imm, 12));
        switch (funct3) {
        case 0: store(address, 1, regs_[rs2]); mark("SB"); break;
        case 1: store(address, 2, regs_[rs2]); mark("SH"); break;
        case 2: store(address, 4, regs_[rs2]); mark("SW"); break;
        default: illegal(insn, "invalid store");
        }
        break;
    }
    case 0x13: { // OP-IMM
        const auto imm = static_cast<std::uint32_t>(sign_extend(insn >> 20, 12));
        std::uint32_t value = 0;
        switch (funct3) {
        case 0: value = regs_[rs1] + imm; mark("ADDI"); break;
        case 1: if (funct7 != 0) illegal(insn, "invalid SLLI"); else { value = regs_[rs1] << (rs2 & 31); mark("SLLI"); } break;
        case 2: value = as_signed(regs_[rs1]) < as_signed(imm); mark("SLTI"); break;
        case 3: value = regs_[rs1] < imm; mark("SLTIU"); break;
        case 4: value = regs_[rs1] ^ imm; mark("XORI"); break;
        case 5:
            if (funct7 == 0) { value = regs_[rs1] >> (rs2 & 31); mark("SRLI"); }
            else if (funct7 == 0x20) { value = static_cast<std::uint32_t>(as_signed(regs_[rs1]) >> (rs2 & 31)); mark("SRAI"); }
            else illegal(insn, "invalid shift-immediate");
            break;
        case 6: value = regs_[rs1] | imm; mark("ORI"); break;
        case 7: value = regs_[rs1] & imm; mark("ANDI"); break;
        }
        if (rd && !halted_) regs_[rd] = value; break;
    }
    case 0x33: { // OP
        std::uint32_t value = 0;
        switch (funct3) {
        case 0: if (funct7 == 0) { value = regs_[rs1] + regs_[rs2]; mark("ADD"); }
                else if (funct7 == 0x20) { value = regs_[rs1] - regs_[rs2]; mark("SUB"); } else illegal(insn, "invalid ADD/SUB"); break;
        case 1: if (funct7 == 0) { value = regs_[rs1] << (regs_[rs2] & 31); mark("SLL"); } else illegal(insn, "invalid SLL"); break;
        case 2: if (funct7 == 0) { value = as_signed(regs_[rs1]) < as_signed(regs_[rs2]); mark("SLT"); } else illegal(insn, "invalid SLT"); break;
        case 3: if (funct7 == 0) { value = regs_[rs1] < regs_[rs2]; mark("SLTU"); } else illegal(insn, "invalid SLTU"); break;
        case 4: if (funct7 == 0) { value = regs_[rs1] ^ regs_[rs2]; mark("XOR"); } else illegal(insn, "invalid XOR"); break;
        case 5: if (funct7 == 0) { value = regs_[rs1] >> (regs_[rs2] & 31); mark("SRL"); }
                else if (funct7 == 0x20) { value = static_cast<std::uint32_t>(as_signed(regs_[rs1]) >> (regs_[rs2] & 31)); mark("SRA"); } else illegal(insn, "invalid SRL/SRA"); break;
        case 6: if (funct7 == 0) { value = regs_[rs1] | regs_[rs2]; mark("OR"); } else illegal(insn, "invalid OR"); break;
        case 7: if (funct7 == 0) { value = regs_[rs1] & regs_[rs2]; mark("AND"); } else illegal(insn, "invalid AND"); break;
        }
        if (rd && !halted_) regs_[rd] = value; break;
    }
    case 0x0f: // FENCE and FENCE.I (architecturally no-op in this single-core model)
        if (funct3 == 0) mark("FENCE");
        else if (funct3 == 1) mark("FENCE.I");
        else illegal(insn, "invalid fence");
        break;
    case 0x73: // SYSTEM base RV32I: ECALL and EBREAK
        if (insn == 0x00000073u) { mark("ECALL"); halted_ = true; stop_reason_ = "ECALL"; }
        else if (insn == 0x00100073u) { mark("EBREAK"); halted_ = true; stop_reason_ = "EBREAK"; }
        else illegal(insn, "unsupported SYSTEM instruction");
        break;
    default: illegal(insn, "unknown opcode");
    }
    regs_[0] = 0;
    pc_ = next_pc;
    if (halted_) pc_ = old_pc;
}

void RiscvCpu::run() {
    while (!halted_) {
        wait();
        if (instruction_count_ >= max_instructions_) {
            failed_ = halted_ = true;
            stop_reason_ = "instruction limit reached";
            break;
        }
        const auto trace_pc = pc_;
        std::array<std::uint32_t, 32> before{};
        if (trace_level_ >= 2) before = regs_;
        const auto insn = fetch();
        if (halted_) break;
        ++instruction_count_;
        if (trace_level_ >= 1) {
            std::cout << "TRACE PC 0x" << std::hex << std::setw(8) << std::setfill('0')
                      << trace_pc << " insn=0x" << std::setw(8) << insn
                      << " asm=\"" << trace_assembly(insn) << "\"" << std::dec << '\n';
        }
        execute(insn);
        if (trace_level_ >= 2) {
            for (unsigned index = 1; index < 32; ++index) {
                if (regs_[index] != before[index]) {
                    std::cout << "TRACE WB x" << std::dec << index << "=0x"
                              << std::hex << std::setw(8) << std::setfill('0') << regs_[index] << std::dec << '\n';
                }
            }
        }
    }
    sc_core::sc_stop();
}
