#include "riscv_cpu.hpp"
#include "riscv_defs.hpp"

#include <algorithm>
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

RiscvCpuRtl::RiscvCpuRtl(sc_core::sc_module_name name, std::uint32_t entry)
    : sc_core::sc_module(name), bus("bus"), clk("clk"), pc_(entry) {
    bht_.fill(1);
    SC_THREAD(run);
    sensitive << clk.pos();
}

std::uint32_t RiscvCpuRtl::access(std::uint32_t address, unsigned size, std::uint32_t value, bool write) {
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
        failed_ = halted_ = true;
        std::ostringstream message;
        message << "TLM access error at 0x" << std::hex << address;
        stop_reason_ = message.str();
        return 0;
    }
    std::uint32_t result = 0;
    if (!write) for (unsigned i = 0; i < size; ++i)
        result |= static_cast<std::uint32_t>(bytes[i]) << (8 * i);
    return result;
}

void RiscvCpuRtl::illegal(std::uint32_t instruction, std::uint32_t pc, const std::string& reason) {
    std::ostringstream message;
    message << reason << " instruction=0x" << std::hex << instruction << " pc=0x" << pc;
    failed_ = halted_ = true;
    stop_reason_ = message.str();
}

std::uint32_t RiscvCpuRtl::forward(unsigned reg, const ExMem& ex_mem,
                                   const MemWb& mem_wb, std::uint32_t fallback) const {
    if (reg == 0) return 0;
    if (ex_mem.valid && ex_mem.write && ex_mem.rd == reg) return ex_mem.rd_value;
    if (mem_wb.valid && mem_wb.write && mem_wb.rd == reg) return mem_wb.rd_value;
    return fallback;
}

void RiscvCpuRtl::run() {
    while (!halted_) {
        wait();
        if (halted_) break;
        ++trace_cycle_;
        if (instruction_count_ >= max_instructions_) {
            failed_ = halted_ = true;
            stop_reason_ = "instruction limit reached";
            break;
        }

        const bool halt_before_cycle = halted_;

        // WB
        if (mem_wb_.valid && mem_wb_.write && mem_wb_.rd != 0) {
            regs_[mem_wb_.rd] = mem_wb_.rd_value;
            regs_[0] = 0;
            if (trace_level_ >= 2) {
                std::cout << "TRACE WB x" << std::dec << mem_wb_.rd << "=0x"
                          << std::hex << std::setw(8) << std::setfill('0') << mem_wb_.rd_value << std::dec << '\n';
            }
        }
        // MEM
        ExMem mem_out = ex_mem_;
        if (ex_mem_.valid) {
            ++instruction_count_;
            if (ex_mem_.store) {
                const auto funct3 = (ex_mem_.insn >> 12) & 7u;
                const unsigned size = funct3 == 2 ? 4 : funct3 == 1 ? 2 : 1;
                if (ex_mem_.address % size) {
                    illegal(ex_mem_.insn, ex_mem_.pc, "misaligned store");
                } else {
                    access(ex_mem_.address, size, ex_mem_.store_value, true);
                }
            }
            if (ex_mem_.load) {
                const auto funct3 = (ex_mem_.insn >> 12) & 7u;
                unsigned size = funct3 == 2 ? 4 : funct3 == 1 || funct3 == 5 ? 2 : 1;
                if (ex_mem_.address % size) {
                    illegal(ex_mem_.insn, ex_mem_.pc, "misaligned load");
                } else {
                    mem_out.rd_value = access(ex_mem_.address, size, 0, false);
                    if (funct3 == 0) mem_out.rd_value = static_cast<std::uint32_t>(sign_extend(mem_out.rd_value, 8));
                    if (funct3 == 1) mem_out.rd_value = static_cast<std::uint32_t>(sign_extend(mem_out.rd_value, 16));
                }
            }
            if (ex_mem_.system) {
                const auto insn = ex_mem_.insn;
                if (insn == 0x00000073u) { halted_ = true; stop_reason_ = "ECALL"; coverage_.insert("ECALL"); }
                else if (insn == 0x00100073u) { halted_ = true; stop_reason_ = "EBREAK"; coverage_.insert("EBREAK"); }
                else illegal(insn, ex_mem_.pc, "unsupported SYSTEM instruction");
            }
            if (!halt_before_cycle && mem_out.mnemonic.empty() == false) coverage_.insert(mem_out.mnemonic);
        }

        MemWb wb_out;
        wb_out.valid = mem_out.valid;
        wb_out.write = mem_out.write;
        wb_out.rd = mem_out.rd;
        wb_out.rd_value = mem_out.rd_value;
        wb_out.pc = mem_out.pc;
        wb_out.insn = mem_out.insn;

        // EX
        ExMem ex_out;
        ex_out.valid = id_ex_.valid;
        bool flush = false;
        if (id_ex_.valid) {
            const auto insn = id_ex_.insn;
            const auto op = insn & 0x7fu;
            const auto f3 = (insn >> 12) & 7u;
            const auto f7 = insn >> 25;
            const auto rd = riscv::reg(insn, 7);
            const auto rs1 = riscv::reg(insn, 15);
            const auto rs2 = riscv::reg(insn, 20);
            const auto a = forward(rs1, ex_mem_, mem_wb_, id_ex_.rs1_value);
            const auto b = forward(rs2, ex_mem_, mem_wb_, id_ex_.rs2_value);
            ex_out.pc = id_ex_.pc;
            ex_out.insn = insn;
            ex_out.rd = rd;
            ex_out.write = id_ex_.write;
            ex_out.store = id_ex_.store;
            ex_out.load = id_ex_.load;
            ex_out.system = id_ex_.system;

            std::uint32_t actual_next = id_ex_.pc + 4;
            switch (op) {
            case 0x37: ex_out.rd_value = insn & 0xfffff000u; ex_out.mnemonic = "LUI"; break;
            case 0x17: ex_out.rd_value = id_ex_.pc + (insn & 0xfffff000u); ex_out.mnemonic = "AUIPC"; break;
            case 0x6f: {
                const auto imm = ((insn >> 31) & 1u) << 20 | ((insn >> 12) & 0xffu) << 12 |
                                 ((insn >> 20) & 1u) << 11 | ((insn >> 21) & 0x3ffu) << 1;
                ex_out.rd_value = id_ex_.pc + 4;
                actual_next = id_ex_.pc + static_cast<std::uint32_t>(sign_extend(imm, 21));
                ex_out.mnemonic = "JAL";
                flush = actual_next != id_ex_.predicted_next;
                break;
            }
            case 0x67: {
                if (f3 != 0) illegal(insn, id_ex_.pc, "invalid JALR");
                const auto imm = sign_extend(insn >> 20, 12);
                ex_out.rd_value = id_ex_.pc + 4;
                actual_next = (a + static_cast<std::uint32_t>(imm)) & ~1u;
                ex_out.mnemonic = "JALR";
                flush = actual_next != id_ex_.predicted_next;
                break;
            }
            case 0x63: {
                const auto imm = ((insn >> 31) & 1u) << 12 | ((insn >> 7) & 1u) << 11 |
                                 ((insn >> 25) & 0x3fu) << 5 | ((insn >> 8) & 0xfu) << 1;
                bool take = false;
                switch (f3) {
                case 0: take = a == b; ex_out.mnemonic = "BEQ"; break;
                case 1: take = a != b; ex_out.mnemonic = "BNE"; break;
                case 4: take = as_signed(a) < as_signed(b); ex_out.mnemonic = "BLT"; break;
                case 5: take = as_signed(a) >= as_signed(b); ex_out.mnemonic = "BGE"; break;
                case 6: take = a < b; ex_out.mnemonic = "BLTU"; break;
                case 7: take = a >= b; ex_out.mnemonic = "BGEU"; break;
                default: illegal(insn, id_ex_.pc, "invalid branch");
                }
                if (take) actual_next = id_ex_.pc + static_cast<std::uint32_t>(sign_extend(imm, 13));
                flush = actual_next != id_ex_.predicted_next;
                auto& state = bht_[((id_ex_.pc >> 2) & 1023u)];
                state = take ? (state < 3 ? state + 1 : 3) : (state > 0 ? state - 1 : 0);
                break;
            }
            case 0x03: {
                const auto imm = sign_extend(insn >> 20, 12);
                ex_out.address = a + static_cast<std::uint32_t>(imm);
                ex_out.rd_value = 0;
                switch (f3) {
                case 0: ex_out.mnemonic = "LB"; break;
                case 1: ex_out.mnemonic = "LH"; break;
                case 2: ex_out.mnemonic = "LW"; break;
                case 4: ex_out.mnemonic = "LBU"; break;
                case 5: ex_out.mnemonic = "LHU"; break;
                default: illegal(insn, id_ex_.pc, "invalid load");
                }
                break;
            }
            case 0x23: {
                const auto imm = ((insn >> 25) << 5) | ((insn >> 7) & 31u);
                ex_out.address = a + static_cast<std::uint32_t>(sign_extend(imm, 12));
                ex_out.store_value = b;
                switch (f3) {
                case 0: ex_out.mnemonic = "SB"; break;
                case 1: ex_out.mnemonic = "SH"; break;
                case 2: ex_out.mnemonic = "SW"; break;
                default: illegal(insn, id_ex_.pc, "invalid store");
                }
                break;
            }
            case 0x13: {
                const auto imm = static_cast<std::uint32_t>(sign_extend(insn >> 20, 12));
                switch (f3) {
                case 0: ex_out.rd_value = a + imm; ex_out.mnemonic = "ADDI"; break;
                case 1: if (f7 != 0) illegal(insn, id_ex_.pc, "invalid SLLI"); else { ex_out.rd_value = a << (rs2 & 31); ex_out.mnemonic = "SLLI"; } break;
                case 2: ex_out.rd_value = as_signed(a) < as_signed(imm); ex_out.mnemonic = "SLTI"; break;
                case 3: ex_out.rd_value = a < imm; ex_out.mnemonic = "SLTIU"; break;
                case 4: ex_out.rd_value = a ^ imm; ex_out.mnemonic = "XORI"; break;
                case 5:
                    if (f7 == 0) { ex_out.rd_value = a >> (rs2 & 31); ex_out.mnemonic = "SRLI"; }
                    else if (f7 == 0x20) { ex_out.rd_value = static_cast<std::uint32_t>(as_signed(a) >> (rs2 & 31)); ex_out.mnemonic = "SRAI"; }
                    else illegal(insn, id_ex_.pc, "invalid shift-immediate");
                    break;
                case 6: ex_out.rd_value = a | imm; ex_out.mnemonic = "ORI"; break;
                case 7: ex_out.rd_value = a & imm; ex_out.mnemonic = "ANDI"; break;
                }
                break;
            }
            case 0x33: {
                const auto sa = b & 31u;
                switch (f3) {
                case 0: if (f7 == 0) { ex_out.rd_value = a + b; ex_out.mnemonic = "ADD"; }
                        else if (f7 == 0x20) { ex_out.rd_value = a - b; ex_out.mnemonic = "SUB"; } else illegal(insn, id_ex_.pc, "invalid ADD/SUB"); break;
                case 1: if (f7 == 0) { ex_out.rd_value = a << sa; ex_out.mnemonic = "SLL"; } else illegal(insn, id_ex_.pc, "invalid SLL"); break;
                case 2: ex_out.rd_value = as_signed(a) < as_signed(b); ex_out.mnemonic = "SLT"; break;
                case 3: ex_out.rd_value = a < b; ex_out.mnemonic = "SLTU"; break;
                case 4: ex_out.rd_value = a ^ b; ex_out.mnemonic = "XOR"; break;
                case 5: if (f7 == 0) { ex_out.rd_value = a >> sa; ex_out.mnemonic = "SRL"; }
                        else if (f7 == 0x20) { ex_out.rd_value = static_cast<std::uint32_t>(as_signed(a) >> sa); ex_out.mnemonic = "SRA"; }
                        else illegal(insn, id_ex_.pc, "invalid shift"); break;
                case 6: ex_out.rd_value = a | b; ex_out.mnemonic = "OR"; break;
                case 7: ex_out.rd_value = a & b; ex_out.mnemonic = "AND"; break;
                }
                break;
            }
            case 0x0f:
                if (f3 == 0) ex_out.mnemonic = "FENCE";
                else if (f3 == 1) ex_out.mnemonic = "FENCE.I";
                else illegal(insn, id_ex_.pc, "invalid fence");
                break;
            case 0x73:
                ex_out.system = true;
                ex_out.write = false;
                break;
            default: illegal(insn, id_ex_.pc, "unknown opcode");
            }
            if (id_ex_.system) {
                pc_ = id_ex_.pc + 4;
                if_id_.valid = false;
                id_ex_.valid = false;
                ex_mem_.valid = false;
            }
            if (flush) {
                pc_ = actual_next;
                if_id_.valid = false;
                id_ex_.valid = false;
                ex_mem_.valid = false;
                ex_out.valid = false;
            }
        }

        // ID and load-use stall
        IfId if_out = if_id_;
        IdEx id_out;
        const bool load_hazard = id_ex_.valid && id_ex_.load && if_id_.valid &&
            (riscv::reg(if_id_.insn, 15) == id_ex_.rd || riscv::reg(if_id_.insn, 20) == id_ex_.rd);
        if (flush) {
            id_out.valid = false;
            if_out.valid = false;
        } else if (load_hazard) {
            id_out.valid = false;
        } else if (if_id_.valid) {
            const auto insn = if_id_.insn;
            const auto op = insn & 0x7fu;
            const auto f3 = (insn >> 12) & 7u;
            const auto rs1 = riscv::reg(insn, 15);
            const auto rs2 = riscv::reg(insn, 20);
            const auto rd = riscv::reg(insn, 7);
            id_out.valid = true;
            id_out.pc = if_id_.pc;
            id_out.insn = insn;
            id_out.rs1 = rs1; id_out.rs2 = rs2; id_out.rd = rd;
            id_out.rs1_value = forward(rs1, ex_mem_, mem_wb_, regs_[rs1]);
            id_out.rs2_value = forward(rs2, ex_mem_, mem_wb_, regs_[rs2]);
            id_out.predicted_next = if_id_.pc + 4;
            id_out.load = op == 0x03;
            id_out.store = op == 0x23;
            id_out.write = rd != 0 && (op == 0x37 || op == 0x17 || op == 0x6f || op == 0x67 ||
                                       op == 0x03 || op == 0x13 || op == 0x33);
            id_out.branch = op == 0x63;
            id_out.jump = op == 0x6f || op == 0x67;
            id_out.system = op == 0x73;

            if (op == 0x63) {
                const auto imm = ((insn >> 31) & 1u) << 12 | ((insn >> 7) & 1u) << 11 |
                                 ((insn >> 25) & 0x3fu) << 5 | ((insn >> 8) & 0xfu) << 1;
                const auto target = if_id_.pc + static_cast<std::uint32_t>(sign_extend(imm, 13));
                const auto predict_taken = bht_[((if_id_.pc >> 2) & 1023u)] >= 2;
                id_out.predicted_next = predict_taken ? target : if_id_.pc + 4;
                if (predict_taken) pc_ = target;
            } else if (op == 0x6f) {
                const auto imm = ((insn >> 31) & 1u) << 20 | ((insn >> 12) & 0xffu) << 12 |
                                 ((insn >> 20) & 1u) << 11 | ((insn >> 21) & 0x3ffu) << 1;
                id_out.predicted_next = if_id_.pc + static_cast<std::uint32_t>(sign_extend(imm, 21));
                pc_ = id_out.predicted_next;
            } else if (op == 0x67 && f3 == 0) {
                const auto imm = sign_extend(insn >> 20, 12);
                id_out.predicted_next = (id_out.rs1_value + static_cast<std::uint32_t>(imm)) & ~1u;
                pc_ = id_out.predicted_next;
            }
        }

        // IF
        IfId if_new;
        if (!flush && !load_hazard && !halted_) {
            if (pc_ & 3u) {
                illegal(0, pc_, "misaligned instruction address");
            } else {
                if_new.valid = true;
                if_new.pc = pc_;
                if_new.insn = access(pc_, 4, 0, false);
                if (trace_level_ >= 1) {
                    std::cout << "TRACE PC 0x" << std::hex << std::setw(8) << std::setfill('0')
                              << pc_ << " insn=0x" << std::setw(8) << if_new.insn
                              << " op=" << trace_mnemonic(if_new.insn) << std::dec << '\n';
                }
                pc_ += 4;
            }
        }

        // Commit pipeline outputs
        mem_wb_ = wb_out;
        ex_mem_ = ex_out;
        id_ex_ = id_out;
        if (!load_hazard && !flush) if_id_ = if_new;
        regs_[0] = 0;

        if (trace_level_ >= 3) {
            std::cout << "TRACE3 CYCLE " << std::dec << trace_cycle_ << '\n';
            std::cout << "  IF " << (if_new.valid ? "V" : "-")
                      << " pc=0x" << std::hex << std::setw(8) << std::setfill('0') << if_new.pc
                      << " insn=0x" << std::setw(8) << if_new.insn
                      << " op=" << trace_mnemonic(if_new.insn) << '\n';
            std::cout << "    ID " << (id_out.valid ? "V" : "-")
                      << " pc=0x" << std::setw(8) << id_out.pc
                      << " insn=0x" << std::setw(8) << id_out.insn
                      << " op=" << trace_mnemonic(id_out.insn) << '\n';
            std::cout << "      EX " << (ex_out.valid ? "V" : "-")
                      << " pc=0x" << std::setw(8) << ex_out.pc
                      << " insn=0x" << std::setw(8) << ex_out.insn
                      << " op=" << (ex_out.mnemonic.empty() ? trace_mnemonic(ex_out.insn) : ex_out.mnemonic)
                      << " rd=" << std::dec << ex_out.rd
                      << " value=0x" << std::hex << std::setw(8) << ex_out.rd_value << '\n';
            std::cout << "        MEM " << (mem_out.valid ? "V" : "-")
                      << " pc=0x" << std::setw(8) << mem_out.pc
                      << " insn=0x" << std::setw(8) << mem_out.insn
                      << " op=" << (mem_out.mnemonic.empty() ? trace_mnemonic(mem_out.insn) : mem_out.mnemonic) << '\n';
            std::cout << "          WB " << (wb_out.valid ? "V" : "-")
                      << " pc=0x" << std::setw(8) << wb_out.pc
                      << " insn=0x" << std::setw(8) << wb_out.insn
                      << " op=" << trace_mnemonic(wb_out.insn)
                      << " rd=" << std::dec << wb_out.rd
                      << " value=0x" << std::hex << std::setw(8) << wb_out.rd_value << '\n';
            if (load_hazard) std::cout << "  STALL load-use\n";
            if (flush) std::cout << "  FLUSH redirect=0x"
                                 << std::hex << std::setw(8) << pc_ << '\n';
        }
    }
    sc_core::sc_stop();
}
