#!/usr/bin/env python3
"""Assembler, ISA semantic, coverage, and optional SystemC integration tests."""
from __future__ import annotations

import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SYSTEMC_EXECUTABLE = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 and Path(sys.argv[1]).is_file() else None
sys.path.insert(0, str(ROOT / "tools"))
from assembler import assemble  # noqa: E402

MASK = 0xFFFFFFFF

def u32(value: int) -> int:
    return value & MASK

def sx(value: int, bits: int) -> int:
    sign = 1 << (bits - 1)
    return (value ^ sign) - sign

class RV32IReference:
    def __init__(self, words: list[int]):
        self.memory = bytearray(1 << 20)
        self.regs = [0] * 32
        self.pc = 0
        self.count = 0
        self.coverage: set[str] = set()
        self.halted = False
        self.reason = ""
        for i, word in enumerate(words):
            self.memory[i * 4:i * 4 + 4] = word.to_bytes(4, "little")

    def load(self, address: int, size: int) -> int:
        return int.from_bytes(self.memory[address:address + size], "little")

    def store(self, address: int, size: int, value: int) -> None:
        self.memory[address:address + size] = (value & ((1 << size * 8) - 1)).to_bytes(size, "little")

    def execute(self, insn: int) -> None:
        op, rd, f3 = insn & 0x7f, (insn >> 7) & 31, (insn >> 12) & 7
        a, b, f7 = (insn >> 15) & 31, (insn >> 20) & 31, insn >> 25
        old = self.pc
        next_pc = u32(old + 4)
        write = True
        name = ""
        if op == 0x37:
            value, name = insn & 0xfffff000, "LUI"
        elif op == 0x17:
            value, name = u32(old + (insn & 0xfffff000)), "AUIPC"
        elif op == 0x6f:
            imm = ((insn >> 31) & 1) << 20 | ((insn >> 12) & 255) << 12 | ((insn >> 20) & 1) << 11 | ((insn >> 21) & 1023) << 1
            value, next_pc, name = next_pc, u32(old + sx(imm, 21)), "JAL"
        elif op == 0x67:
            value, next_pc, name = next_pc, u32((self.regs[a] + sx(insn >> 20, 12)) & ~1), "JALR"
        elif op == 0x63:
            imm = ((insn >> 31) & 1) << 12 | ((insn >> 7) & 1) << 11 | ((insn >> 25) & 63) << 5 | ((insn >> 8) & 15) << 1
            tests = {0: self.regs[a] == self.regs[b], 1: self.regs[a] != self.regs[b],
                     4: sx(self.regs[a], 32) < sx(self.regs[b], 32), 5: sx(self.regs[a], 32) >= sx(self.regs[b], 32),
                     6: self.regs[a] < self.regs[b], 7: self.regs[a] >= self.regs[b]}
            name = {0: "BEQ", 1: "BNE", 4: "BLT", 5: "BGE", 6: "BLTU", 7: "BGEU"}[f3]
            if tests[f3]: next_pc = u32(old + sx(imm, 13))
            write = False
        elif op == 0x03:
            address = u32(self.regs[a] + sx(insn >> 20, 12)); size = 1 if f3 in (0, 4) else 2 if f3 in (1, 5) else 4
            value = self.load(address, size)
            if f3 in (0, 1): value = u32(sx(value, size * 8))
            name = {0: "LB", 1: "LH", 2: "LW", 4: "LBU", 5: "LHU"}[f3]
        elif op == 0x23:
            imm = (insn >> 25) << 5 | ((insn >> 7) & 31); address = u32(self.regs[a] + sx(imm, 12)); size = (1, 2, 4)[f3]
            self.store(address, size, self.regs[b]); name = {0: "SB", 1: "SH", 2: "SW"}[f3]; write = False
        elif op == 0x13:
            imm = sx(insn >> 20, 12)
            if f3 == 0: value, name = u32(self.regs[a] + imm), "ADDI"
            elif f3 == 1: value, name = u32(self.regs[a] << b), "SLLI"
            elif f3 == 2: value, name = int(sx(self.regs[a], 32) < imm), "SLTI"
            elif f3 == 3: value, name = int(self.regs[a] < u32(imm)), "SLTIU"
            elif f3 == 4: value, name = self.regs[a] ^ u32(imm), "XORI"
            elif f3 == 5 and f7 == 0: value, name = self.regs[a] >> b, "SRLI"
            elif f3 == 5 and f7 == 0x20: value, name = u32(sx(self.regs[a], 32) >> b), "SRAI"
            elif f3 == 6: value, name = self.regs[a] | u32(imm), "ORI"
            else: value, name = self.regs[a] & u32(imm), "ANDI"
        elif op == 0x33:
            sa = self.regs[b] & 31
            table = {
                0: u32(self.regs[a] + self.regs[b]), 1: u32(self.regs[a] << sa),
                2: int(sx(self.regs[a], 32) < sx(self.regs[b], 32)), 3: int(self.regs[a] < self.regs[b]),
                4: self.regs[a] ^ self.regs[b], 5: self.regs[a] >> sa,
                6: self.regs[a] | self.regs[b], 7: self.regs[a] & self.regs[b],
            }
            names = {0: "ADD", 1: "SLL", 2: "SLT", 3: "SLTU", 4: "XOR", 5: "SRL", 6: "OR", 7: "AND"}
            if f7 == 0x20:
                if f3 == 0: value, name = u32(self.regs[a] - self.regs[b]), "SUB"
                elif f3 == 5: value, name = u32(sx(self.regs[a], 32) >> sa), "SRA"
                else: raise AssertionError("illegal OP encoding")
            else: value, name = table[f3], names[f3]
        elif op == 0x0f:
            name, write = ("FENCE" if f3 == 0 else "FENCE.I"), False
        elif op == 0x73:
            name, write = ("ECALL" if insn == 0x73 else "EBREAK"), False
            self.halted, self.reason = True, name
        else: raise AssertionError(f"unknown opcode 0x{op:x}")
        if write and rd: self.regs[rd] = u32(value)
        self.regs[0] = 0
        self.coverage.add(name)
        self.pc = old if self.halted else next_pc
        self.count += 1

    def run(self, limit: int = 100000) -> None:
        while not self.halted and self.count < limit:
            self.execute(int.from_bytes(self.memory[self.pc:self.pc + 4], "little"))
        if not self.halted: raise AssertionError("instruction limit reached")

class RiscvTests(unittest.TestCase):
    @staticmethod
    def run_source(path: Path) -> RV32IReference:
        machine = RV32IReference(assemble(path.read_text()))
        machine.run()
        return machine

    def test_sum_one_to_one_hundred(self) -> None:
        machine = self.run_source(ROOT / "tests/sum_1_to_100.s")
        self.assertEqual(machine.regs[10], 5050)

    def test_all_opcodes(self) -> None:
        machine = self.run_source(ROOT / "tests/all_opcodes.s")
        self.assertEqual(machine.regs[10], 1)
        self.assertEqual(machine.regs[23], 0xffffff80)
        self.assertEqual(machine.regs[24], 0x80)
        self.assertEqual(machine.regs[25], 0xfffffffe)
        self.assertEqual(machine.regs[26], 0xfffe)
        self.assertEqual(machine.regs[27], 0x123)
        expected = {"LUI", "AUIPC", "JAL", "JALR", "BEQ", "BNE", "BLT", "BGE", "BLTU", "BGEU",
                    "LB", "LH", "LW", "LBU", "LHU", "SB", "SH", "SW", "ADDI", "SLTI", "SLTIU",
                    "XORI", "ORI", "ANDI", "SLLI", "SRLI", "SRAI", "ADD", "SUB", "SLL", "SLT",
                    "SLTU", "XOR", "SRL", "SRA", "OR", "AND", "FENCE", "FENCE.I", "ECALL"}
        self.assertEqual(machine.coverage, expected)

    def test_system_halts(self) -> None:
        ecall = self.run_source(ROOT / "tests/ecall_test.s")
        ebreak = self.run_source(ROOT / "tests/ebreak_test.s")
        self.assertEqual((ecall.reason, ecall.regs[10]), ("ECALL", 42))
        self.assertEqual((ebreak.reason, ebreak.regs[10]), ("EBREAK", 43))
        self.assertIn("EBREAK", ebreak.coverage)

    def test_systemc_integration(self) -> None:
        if SYSTEMC_EXECUTABLE is None:
            self.skipTest("SystemC executable not supplied")
        executable = str(SYSTEMC_EXECUTABLE)
        for source, expected in (("sum_1_to_100.s", 5050), ("all_opcodes.s", 1), ("fibonacci.hex", 55)):
            source_path = ROOT / "tests" / source
            if source_path.suffix == ".hex":
                image = source_path
                for flavor in ("tlm", "rtl"):
                    run = subprocess.run([executable, str(image), "--flavor", flavor,
                                          "--expect-x10", str(expected), "--coverage"],
                                         text=True, capture_output=True)
                    self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
                for flavor in ("tlm", "rtl"):
                    trace = subprocess.run([executable, str(image), "--flavor", flavor,
                                            "--trace", "2", "--expect-x10", str(expected)],
                                           text=True, capture_output=True)
                    self.assertEqual(trace.returncode, 0, trace.stdout + trace.stderr)
                    self.assertIn("TRACE PC 0x00000000", trace.stdout)
                    self.assertIn("asm=\"addi", trace.stdout)
                    self.assertIn("TRACE WB ", trace.stdout)
                pipeline = subprocess.run([executable, str(image), "--flavor", "rtl",
                                           "--trace", "3", "--expect-x10", str(expected)],
                                          text=True, capture_output=True)
                self.assertEqual(pipeline.returncode, 0, pipeline.stdout + pipeline.stderr)
                self.assertIn("TRACE3 CYCLE", pipeline.stdout)
                self.assertIn("asm=\"addi", pipeline.stdout)
                for stage in ("  IF ", "    ID ", "      EX ", "        MEM ", "          WB "):
                    self.assertIn(stage, pipeline.stdout)
                tlm_trace3 = subprocess.run([executable, str(image), "--flavor", "tlm",
                                              "--trace", "3"], text=True, capture_output=True)
                self.assertEqual(tlm_trace3.returncode, 2)
                self.assertIn("--trace level 3 requires --flavor rtl", tlm_trace3.stderr)
                continue
            else:
                words = assemble(source_path.read_text())
                with tempfile.TemporaryDirectory() as directory:
                    image = Path(directory) / "program.hex"
                    image.write_text("".join(f"{word:08x}\n" for word in words))
                    for flavor in ("tlm", "rtl"):
                        run = subprocess.run([executable, str(image), "--flavor", flavor,
                                              "--expect-x10", str(expected), "--coverage"],
                                             text=True, capture_output=True)
                        self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
                continue


def main() -> None:
    del sys.argv[1:]
    unittest.main()

if __name__ == "__main__":
    main()
