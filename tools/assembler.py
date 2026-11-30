#!/usr/bin/env python3
"""Small two-pass assembler for the RV32I subset used by the examples."""
from __future__ import annotations

import argparse
import re
from pathlib import Path

ALIASES = {
    "zero": 0, "ra": 1, "sp": 2, "gp": 3, "tp": 4,
    "t0": 5, "t1": 6, "t2": 7, "s0": 8, "fp": 8, "s1": 9,
    "a0": 10, "a1": 11, "a2": 12, "a3": 13, "a4": 14, "a5": 15,
    "a6": 16, "a7": 17, "s2": 18, "s3": 19, "s4": 20, "s5": 21,
    "s6": 22, "s7": 23, "s8": 24, "s9": 25, "s10": 26, "s11": 27,
    "t3": 28, "t4": 29, "t5": 30, "t6": 31,
}
R_OPS = {"add": (0, 0), "sub": (0, 0x20), "sll": (1, 0), "slt": (2, 0),
         "sltu": (3, 0), "xor": (4, 0), "srl": (5, 0), "sra": (5, 0x20),
         "or": (6, 0), "and": (7, 0)}
I_OPS = {"addi": 0, "slti": 2, "sltiu": 3, "xori": 4, "ori": 6, "andi": 7}
SHIFT_OPS = {"slli": (1, 0), "srli": (5, 0), "srai": (5, 0x20)}
LOADS = {"lb": 0, "lh": 1, "lw": 2, "lbu": 4, "lhu": 5}
STORES = {"sb": 0, "sh": 1, "sw": 2}
BRANCHES = {"beq": 0, "bne": 1, "blt": 4, "bge": 5, "bltu": 6, "bgeu": 7}


def reg(text: str) -> int:
    text = text.lower()
    if text in ALIASES:
        return ALIASES[text]
    if text.startswith("x") and text[1:].isdigit() and 0 <= int(text[1:]) < 32:
        return int(text[1:])
    raise ValueError(f"invalid register {text!r}")


def integer(text: str) -> int:
    return int(text, 0)


def operands(text: str) -> list[str]:
    return [part for part in re.split(r"[\s,()]+", text.strip()) if part]


def check(value: int, bits: int, what: str = "immediate") -> int:
    if not -(1 << (bits - 1)) <= value < (1 << (bits - 1)):
        raise ValueError(f"{what} {value} does not fit signed {bits} bits")
    return value & ((1 << bits) - 1)


def encode(op: str, args: list[str], pc: int, labels: dict[str, int]) -> int:
    op = op.lower()
    if op == "nop":
        if args: raise ValueError("nop takes no operands")
        return 0x00000013
    if op == "mv":
        rd, rs = map(reg, args); return rs << 15 | rd << 7 | 0x13
    if op == "j":
        return encode("jal", ["zero", args[0]], pc, labels)
    if op in R_OPS:
        rd, a, b = map(reg, args); funct3, funct7 = R_OPS[op]
        return funct7 << 25 | b << 20 | a << 15 | funct3 << 12 | rd << 7 | 0x33
    if op in I_OPS:
        rd, a, imm = reg(args[0]), reg(args[1]), check(integer(args[2]), 12)
        return imm << 20 | a << 15 | I_OPS[op] << 12 | rd << 7 | 0x13
    if op in SHIFT_OPS:
        rd, a, shift = reg(args[0]), reg(args[1]), integer(args[2])
        if not 0 <= shift <= 31: raise ValueError("shift amount must be 0..31")
        funct3, funct7 = SHIFT_OPS[op]
        return funct7 << 25 | shift << 20 | a << 15 | funct3 << 12 | rd << 7 | 0x13
    if op in LOADS | STORES:
        r, offset, base = reg(args[0]), check(integer(args[1]), 12), reg(args[2])
        if op in LOADS:
            return offset << 20 | base << 15 | LOADS[op] << 12 | r << 7 | 0x03
        imm = offset
        return (imm >> 5) << 25 | r << 20 | base << 15 | STORES[op] << 12 | (imm & 31) << 7 | 0x23
    if op in BRANCHES:
        a, b = reg(args[0]), reg(args[1])
        target = labels[args[2]] if args[2] in labels else integer(args[2])
        imm = check(target - pc, 13, "branch displacement")
        if imm & 1: raise ValueError("branch target is not 2-byte aligned")
        return ((imm >> 12) & 1) << 31 | ((imm >> 5) & 0x3f) << 25 | b << 20 | a << 15 | BRANCHES[op] << 12 | ((imm >> 1) & 0xf) << 8 | ((imm >> 11) & 1) << 7 | 0x63
    if op == "lui":
        rd, imm = reg(args[0]), integer(args[1]); return check(imm, 20) << 12 | rd << 7 | 0x37
    if op == "auipc":
        rd, imm = reg(args[0]), integer(args[1]); return check(imm, 20) << 12 | rd << 7 | 0x17
    if op == "jal":
        rd = reg(args[0])
        target = labels[args[1]] if args[1] in labels else integer(args[1])
        imm = check(target - pc, 21, "JAL displacement")
        if imm & 1: raise ValueError("JAL target is not 2-byte aligned")
        return ((imm >> 20) & 1) << 31 | ((imm >> 1) & 0x3ff) << 21 | ((imm >> 11) & 1) << 20 | ((imm >> 12) & 0xff) << 12 | rd << 7 | 0x6f
    if op == "jalr":
        rd, offset, base = reg(args[0]), check(integer(args[1]), 12), reg(args[2])
        return offset << 20 | base << 15 | rd << 7 | 0x67
    if op == "fence": return 0x0ff0000f if not args else 0x0ff0000f
    if op == "fence.i": return 0x0000100f
    if op == "ecall": return 0x00000073
    if op == "ebreak": return 0x00100073
    raise ValueError(f"unknown instruction {op!r}")


def assemble(source: str, start: int = 0) -> list[int]:
    labels: dict[str, int] = {}
    lines: list[tuple[int, str]] = []
    pc = start
    for raw_number, raw in enumerate(source.splitlines(), 1):
        line = raw.split("#", 1)[0].strip()
        if not line: continue
        if ":" in line:
            label, line = line.split(":", 1)
            label = label.strip()
            if not re.fullmatch(r"[A-Za-z_.][\w.]*", label): raise SyntaxError(f"line {raw_number}: invalid label {label}")
            if label in labels: raise SyntaxError(f"line {raw_number}: duplicate label {label}")
            labels[label] = pc
            line = line.strip()
        if line:
            lines.append((raw_number, line)); pc += 4
    result = []
    pc = start
    for number, line in lines:
        pieces = line.split(None, 1)
        try: result.append(encode(pieces[0], operands(pieces[1]) if len(pieces) > 1 else [], pc, labels))
        except (KeyError, ValueError, IndexError) as error: raise ValueError(f"line {number}: {line}: {error}") from error
        pc += 4
    return result


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("-o", "--output", type=Path, required=True)
    parser.add_argument("--start", type=lambda x: int(x, 0), default=0)
    args = parser.parse_args()
    words = assemble(args.source.read_text(), args.start)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text("".join(f"{word:08x}\n" for word in words))

if __name__ == "__main__":
    main()
