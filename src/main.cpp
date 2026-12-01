#include "memory.hpp"
#include "riscv_cpu.hpp"

#include <cstdlib>
#include <iostream>
#include <set>
#include <string>

namespace {
std::string argument(int argc, char** argv, const std::string& name, const std::string& fallback = "") {
    for (int i = 1; i + 1 < argc; ++i) if (name == argv[i]) return argv[i + 1];
    return fallback;
}
bool has_argument(int argc, char** argv, const std::string& name) {
    for (int i = 1; i < argc; ++i) if (name == argv[i]) return true;
    return false;
}
}

int sc_main(int argc, char** argv) {
    if (argc < 2 || has_argument(argc, argv, "--help")) {
        std::cerr << "usage: riscv_tlm <program.hex> [--flavor tlm|rtl] [--trace 0|1|2|3] [--max-cycles N] [--expect-x10 VALUE] [--coverage]\n";
        return 2;
    }
    sc_core::sc_clock clock("clock", 10, sc_core::SC_NS);
    TlmMemory memory("memory");
    const auto max_cycles = std::stoull(argument(argc, argv, "--max-cycles", "1000000"));
    try { memory.load_hex(argv[1]); }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 2; }

    const auto flavor = argument(argc, argv, "--flavor", "tlm");
    const auto trace_text = argument(argc, argv, "--trace", "0");
    unsigned trace_level = 0;
    try { trace_level = std::stoul(trace_text); }
    catch (...) { std::cerr << "invalid --trace level: " << trace_text << " (expected 0, 1, 2, or 3)\n"; return 2; }
    if (trace_level > 3) { std::cerr << "invalid --trace level: " << trace_text << " (expected 0, 1, 2, or 3)\n"; return 2; }
    if (flavor == "tlm" && trace_level > 2) {
        std::cerr << "--trace level 3 requires --flavor rtl\n";
        return 2;
    }
    bool failed = false;
    std::string stop_reason;
    std::uint32_t final_pc = 0;
    std::uint64_t instructions = 0;
    std::uint32_t x10 = 0;
    std::set<std::string> coverage;

    if (flavor == "rtl") {
        RiscvCpuRtl cpu("cpu");
        cpu.clk(clock);
        cpu.bus.bind(memory.target);
        cpu.set_max_instructions(max_cycles);
        cpu.set_trace(trace_level);
        sc_core::sc_start();
        failed = cpu.failed(); stop_reason = cpu.stop_reason(); final_pc = cpu.pc();
        instructions = cpu.instructions(); x10 = cpu.reg(10); coverage = cpu.coverage();
        std::cout << "flavor=rtl halt: " << stop_reason << " instructions=" << instructions
                  << " pc=" << final_pc << " x10=" << x10 << '\n';
    } else if (flavor == "tlm") {
        RiscvCpu cpu("cpu");
        cpu.clk(clock);
        cpu.bus.bind(memory.target);
        cpu.set_max_instructions(max_cycles);
        cpu.set_trace(trace_level);
        sc_core::sc_start();
        failed = cpu.failed(); stop_reason = cpu.stop_reason(); final_pc = cpu.pc();
        instructions = cpu.instructions(); x10 = cpu.reg(10); coverage = cpu.coverage();
        std::cout << "flavor=tlm halt: " << stop_reason << " instructions=" << instructions
                  << " pc=" << final_pc << " x10=" << x10 << '\n';
    } else {
        std::cerr << "unknown --flavor: " << flavor << " (expected tlm or rtl)\n";
        return 2;
    }

    if (has_argument(argc, argv, "--coverage")) {
        std::cout << "coverage:";
        for (const auto& mnemonic : coverage) std::cout << ' ' << mnemonic;
        std::cout << '\n';
    }
    if (failed) { std::cerr << stop_reason << '\n'; return 1; }
    const auto expected = argument(argc, argv, "--expect-x10");
    if (!expected.empty() && x10 != static_cast<std::uint32_t>(std::stoull(expected, nullptr, 0))) {
        std::cerr << "x10 mismatch: expected " << expected << ", got " << x10 << '\n';
        return 1;
    }
    return 0;
}
