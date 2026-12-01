#include "riscv_cpu.hpp"
#include "riscv_defs.hpp"

#include <cstring>
#include <iomanip>
#include <iostream>
#include <sstream>

using namespace riscv;

namespace {
const char* trace_mnemonic(std::uint32_t insn) {
    const auto op = insn & 0x7Fu;
    const auto f3 = (insn >> 12) & 7u;
    const auto f7 = insn >> 25;
    switch (op) {
    case 0x37: return "LUI";
    case 0x17: return "AUIPC";
    case 0x6f: return "JAL";
    case 0x67: return f3 == 0 ? "JALR" : "ILLEGAL";
    case 0x63:
        switch (f3) {
        case 0: return "BEQ";
        case 1: return "BNE";
        case 4: return "BLT";
        case 5: return "BGE";
        case 6: return "BLTU";
        case 7: return "BGEU";
        default: return "ILLEGAL";
        }
    case 0x03:
        switch (f3) {
        case 0: return "LB";
        case 1: return "LH";
        case 2: return "LW";
        case 4: return "LBU";
        case 5: return "LHU";
        default: return "ILLEGAL";
        }
    case 0x23:
        switch (f3) {
        case 0: return "SB";
        case 1: return "SH";
        case 2: return "SW";
        default: return "ILLEGAL";
        }
    case 0x13:
        switch (f3) {
        case 0: return "ADDI";
        case 1: return f7 == 0 ? "SLLI" : "ILLEGAL";
        case 2: return "SLTI";
        case 3: return "SLTIU";
        case 4: return "XORI";
        case 5: return f7 == 0 ? "SRLI" : f7 == 0x20 ? "SRAI" : "ILLEGAL";
        case 6: return "ORI";
        case 7: return "ANDI";
        default: return "ILLEGAL";
        }
    case 0x33:
        switch (f3) {
        case 0: return f7 == 0 ? "ADD" : f7 == 0x20 ? "SUB" : "ILLEGAL";
        case 1: return f7 == 0 ? "SLL" : "ILLEGAL";
        case 2: return f7 == 0 ? "SLT" : "ILLEGAL";
        case 3: return f7 == 0 ? "SLTU" : "ILLEGAL";
        case 4: return f7 == 0 ? "XOR" : "ILLEGAL";
        case 5: return f7 == 0 ? "SRL" : f7 == 0x20 ? "SRA" : "ILLEGAL";
        case 6: return f7 == 0 ? "OR" : "ILLEGAL";
        case 7: return f7 == 0 ? "AND" : "ILLEGAL";
        default: return "ILLEGAL";
        }
    case 0x0f: return f3 == 0 ? "FENCE" : f3 == 1 ? "FENCE.I" : "ILLEGAL";
    case 0x73: return insn == 0x00000073u ? "ECALL" : insn == 0x00100073u ? "EBREAK" : "SYSTEM";
    default: return "UNKNOWN";
    }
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
                      << " op=" << trace_mnemonic(insn) << std::dec << '\n';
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
