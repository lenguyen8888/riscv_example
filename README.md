# RV32I SystemC TLM teaching model

A small, deterministic RV32I processor with a SystemC TLM-2.0 blocking-transport memory bus. It implements all base integer instruction forms, little-endian byte/halfword/word loads and stores, branches, jumps, upper immediates, `FENCE`, `FENCE.I`, `ECALL`, and `EBREAK`.

## Structure

- `include/` and `src/`: SystemC processor, memory target, and simulator entry point.
- `tools/assembler.py`: two-pass RV32I assembler for the examples and tests.
- `tests/sum_1_to_100.s`: sums 1 through 100 and leaves `5050` in `a0`/`x10`.
- `tests/all_opcodes.s`: executes the RV32I instruction set; leaves `1` in `a0` on success.
- `tests/test_riscv.py`: instruction semantics and coverage reference tests, plus optional SystemC integration.

The model is single-core and uses a 1 MiB instruction/data memory. `ECALL` and `EBREAK` stop simulation. Misaligned or out-of-range accesses and unsupported encodings fail simulation. `FENCE` and `FENCE.I` are no-ops, as no caches or self-modifying code pipeline is present. CSR instructions are part of Zicsr rather than base RV32I and are intentionally unsupported.

## Build

SystemC 2.3.3+ must be downloaded and unpacked on the same directory level as the
`riscv_example` directory. For example:

```text
source/
|-- systemc-2.3.4/
`-- riscv_example/
```

Download the SystemC source tarball from Accellera, extract it beside
`riscv_example`, and configure CMake with `SYSTEMC_ROOT` pointing to the extracted
directory:

```powershell
cmake -S . -B build -DSYSTEMC_ROOT=..\systemc-2.3.4
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

If SystemC is not discoverable, use:

```powershell
cmake -S . -B build -DCMAKE_PREFIX_PATH=..\systemc-2.3.4
```

## Assemble and run

```powershell
python tools\assembler.py tests\sum_1_to_100.s -o sum.hex
.\build\riscv_tlm.exe sum.hex --expect-x10 5050 --coverage

python tools\assembler.py tests\all_opcodes.s -o all.hex
.\build\riscv_tlm.exe all.hex --expect-x10 1 --coverage
```

The Python-only checks can run without SystemC or a C++ compiler:

```powershell
python tests\test_riscv.py
```
