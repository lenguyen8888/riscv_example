#include "memory.hpp"
#include "riscv_cpu.hpp"

#include <cstdlib>
#include <iostream>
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
        std::cerr << "usage: riscv_tlm <program.hex> [--max-cycles N] [--expect-x10 VALUE] [--coverage]\n";
        return 2;
    }
    sc_core::sc_clock clock("clock", 10, sc_core::SC_NS);
    RiscvCpu cpu("cpu");
    TlmMemory memory("memory");
    cpu.clk(clock);
    cpu.bus.bind(memory.target);
    const auto max_cycles = std::stoull(argument(argc, argv, "--max-cycles", "1000000"));
    cpu.set_max_instructions(max_cycles);
    try { memory.load_hex(argv[1]); }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 2; }

    sc_core::sc_start();
    std::cout << "halt: " << cpu.stop_reason() << " instructions=" << cpu.instructions()
              << " pc=" << cpu.pc() << " x10=" << cpu.reg(10) << '\n';
    if (has_argument(argc, argv, "--coverage")) {
        std::cout << "coverage:";
        for (const auto& mnemonic : cpu.coverage()) std::cout << ' ' << mnemonic;
        std::cout << '\n';
    }
    if (cpu.failed()) { std::cerr << cpu.stop_reason() << '\n'; return 1; }
    const auto expected = argument(argc, argv, "--expect-x10");
    if (!expected.empty() && cpu.reg(10) != static_cast<std::uint32_t>(std::stoull(expected, nullptr, 0))) {
        std::cerr << "x10 mismatch: expected " << expected << ", got " << cpu.reg(10) << '\n';
        return 1;
    }
    return 0;
}
