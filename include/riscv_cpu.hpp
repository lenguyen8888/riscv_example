#pragma once

#include <array>
#include <cstdint>
#include <set>
#include <string>
#include <systemc>
#include <tlm>
#include <tlm_utils/simple_initiator_socket.h>

constexpr std::uint32_t RISCV_NOP_INSN = 0x00000013u;

class RiscvCpu : public sc_core::sc_module {
public:
    tlm_utils::simple_initiator_socket<RiscvCpu> bus;
    sc_core::sc_in<bool> clk;
    SC_HAS_PROCESS(RiscvCpu);
    RiscvCpu(sc_core::sc_module_name name, std::uint32_t entry = 0);
    void set_max_instructions(std::uint64_t value) { max_instructions_ = value; }
    void set_trace(unsigned level) { trace_level_ = level; }
    bool halted() const { return halted_; }
    bool failed() const { return failed_; }
    std::uint32_t pc() const { return pc_; }
    std::uint32_t reg(unsigned index) const { return regs_.at(index); }
    std::uint64_t instructions() const { return instruction_count_; }
    const std::string& stop_reason() const { return stop_reason_; }
    const std::set<std::string>& coverage() const { return coverage_; }
private:
    void run();
    std::uint32_t access(std::uint32_t address, unsigned size, std::uint32_t value, bool write);
    std::uint32_t fetch();
    std::uint32_t load(std::uint32_t address, unsigned size, bool byte_signed);
    void store(std::uint32_t address, unsigned size, std::uint32_t value);
    void execute(std::uint32_t instruction);
    void illegal(std::uint32_t instruction, const std::string& reason);
    void mark(const std::string& name);
    std::array<std::uint32_t, 32> regs_{};
    std::uint32_t pc_ = 0;
    std::uint64_t instruction_count_ = 0;
    std::uint64_t max_instructions_ = 1000000;
    bool halted_ = false;
    bool failed_ = false;
    std::string stop_reason_;
    std::set<std::string> coverage_;
    unsigned trace_level_ = 0;
};

class RiscvCpuRtl : public sc_core::sc_module {
public:
    tlm_utils::simple_initiator_socket<RiscvCpuRtl> bus;
    sc_core::sc_in<bool> clk;
    SC_HAS_PROCESS(RiscvCpuRtl);
    RiscvCpuRtl(sc_core::sc_module_name name, std::uint32_t entry = 0);
    void set_max_instructions(std::uint64_t value) { max_instructions_ = value; }
    void set_trace(unsigned level) { trace_level_ = level; }
    bool halted() const { return halted_; }
    bool failed() const { return failed_; }
    std::uint32_t pc() const { return pc_; }
    std::uint32_t reg(unsigned index) const { return regs_.at(index); }
    std::uint64_t instructions() const { return instruction_count_; }
    const std::string& stop_reason() const { return stop_reason_; }
    const std::set<std::string>& coverage() const { return coverage_; }
private:
    struct IfId {
        bool valid = false;
        std::uint32_t pc = 0;
        std::uint32_t insn = RISCV_NOP_INSN;
    };
    struct IdEx {
        bool valid = false, load = false, write = false, store = false;
        bool branch = false, jump = false, system = false;
        std::uint32_t pc = 0, insn = RISCV_NOP_INSN, rs1_value = 0, rs2_value = 0;
        std::uint32_t predicted_next = 0;
        unsigned rs1 = 0, rs2 = 0, rd = 0;
    };
    struct ExMem {
        bool valid = false, load = false, write = false, store = false, system = false;
        std::uint32_t pc = 0, insn = RISCV_NOP_INSN, rd_value = 0, address = 0, store_value = 0;
        unsigned rd = 0;
        std::string mnemonic;
    };
    struct MemWb {
        bool valid = false, write = false;
        std::uint32_t pc = 0, insn = RISCV_NOP_INSN;
        std::uint32_t rd_value = 0;
        unsigned rd = 0;
    };
    std::uint32_t access(std::uint32_t address, unsigned size, std::uint32_t value, bool write);
    std::uint32_t forward(unsigned reg, const ExMem& ex_mem, const MemWb& mem_wb,
                          std::uint32_t fallback) const;
    void illegal(std::uint32_t instruction, std::uint32_t pc, const std::string& reason);
    void run();
    IfId if_id_;
    IdEx id_ex_;
    ExMem ex_mem_;
    MemWb mem_wb_;
    std::array<std::uint32_t, 32> regs_{};
    std::array<unsigned char, 1024> bht_{};
    std::uint32_t pc_;
    std::uint64_t instruction_count_ = 0;
    std::uint64_t trace_cycle_ = 0;
    std::uint64_t max_instructions_ = 1000000;
    bool halted_ = false;
    bool failed_ = false;
    std::string stop_reason_;
    std::set<std::string> coverage_;
    unsigned trace_level_ = 0;
};
