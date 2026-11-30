#pragma once

#include <array>
#include <cstdint>
#include <set>
#include <string>
#include <systemc>
#include <tlm>
#include <tlm_utils/simple_initiator_socket.h>

class RiscvCpu : public sc_core::sc_module {
public:
    tlm_utils::simple_initiator_socket<RiscvCpu> bus;
    sc_core::sc_in<bool> clk;
    SC_HAS_PROCESS(RiscvCpu);
    RiscvCpu(sc_core::sc_module_name name, std::uint32_t entry = 0);
    void set_max_instructions(std::uint64_t value) { max_instructions_ = value; }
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
};
