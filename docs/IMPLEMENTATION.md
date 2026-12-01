# RV32I TLM Implementation

This document describes the implemented model, its design boundaries, verification strategy, implementation complexity, and the development-session resource accounting available for this work.

## Scope

The project implements the RISC-V 32-bit base integer ISA, RV32I, as a small SystemC/TLM-2.0 teaching model. It includes:

- All RV32I opcode groups: `LUI`, `AUIPC`, `JAL`, `JALR`, branches, loads, stores, integer register/immediate operations, `FENCE`, and `SYSTEM`.
- Little-endian byte, halfword, and word memory access.
- Sign extension for signed loads and immediates.
- Misalignment, unsupported-encoding, and TLM transaction checks.
- `ECALL` and `EBREAK` as simulator stop requests.
- A Python two-pass assembler for the supported source syntax.
- Python reference-model tests and SystemC integration tests.

This is intentionally a base RV32I model. Extensions such as M, A, C, F/D, privilege modes, interrupt delegation, and Zicsr CSRs are not implemented. `FENCE` and `FENCE.I` are architectural no-ops because the model has one processor, no cache, no DMI, and no decoded-instruction cache.

## Architecture

### Processor model

Two SystemC processor flavors are available at runtime through `--flavor`:

- `tlm` preserves the original direct fetch/decode/execute thread.
- `rtl` is a five-stage RTL pipeline with IF, ID, EX, MEM, and WB SystemC stage operations.

`RiscvCpuRtl` maintains separate IF/ID, ID/EX, EX/MEM, and MEM/WB pipeline registers.
The ID stage detects load-use hazards and inserts bubbles. EX stage operands are
forwarded from EX/MEM and MEM/WB to remove normal register dependencies. Branch
targets and taken/not-taken outcomes are resolved in EX, while ID updates PC
predictions using a 1024-entry 2-bit saturating branch-history table. Mispredictions
flush younger pipeline registers and redirect the PC.

State consists of:

- Thirty-two 32-bit architectural registers (`x0` is forced to zero after execution).
- A 32-bit program counter.
- Executed-instruction count and configurable limit.
- Halt/failure state and a textual stop reason.
- A set of executed mnemonic names used for instruction-coverage reporting.

Instruction fetch and data access use blocking TLM-2.0 generic payload transactions. Arithmetic is modulo 2^32 using C++ unsigned arithmetic; signed comparisons and shifts first reinterpret the relevant operands as signed 32-bit values. Branches and jumps validate the relevant architectural encodings, while misaligned 32-bit fetches and naturally misaligned multi-byte accesses stop the model as failures.

### Memory model

`TlmMemory` is a SystemC target backed by a one-megabyte byte vector. It supports blocking read and write transactions, bounds checks, and loading a whitespace-separated hex image whose words are written in little-endian order. The image format can also accept `@HEX_ADDRESS` markers.

The memory is shared by instruction and data accesses. This simple Harvard/Von-Neumann distinction is therefore unified-memory rather than separate-bus. Delay annotation is zero because cycle-accurate timing and bus contention are outside this model's scope.

### Simulator entry point

The executable connects the CPU initiator socket to the memory target, loads a hex image, and runs SystemC until the CPU requests a stop. It can enforce an instruction budget, check the expected `a0`/`x10` result, and print mnemonic coverage. Non-model errors return process code 2; model/test failures return process code 1.

### Python assembler

The assembler is a two-pass tool:

1. The first pass strips comments, records labels, and assigns a four-byte address to every source instruction.
2. The second pass parses registers, immediates, memory operands, and control-flow labels and emits 32-bit little-endian hex words.

Supported conveniences include ABI register names, `xN` names, `mv`, `j`, and `nop`, in addition to the explicit RV32I mnemonics exercised by the tests. The assembler reports malformed registers, out-of-range immediates, duplicate labels, unknown instructions, and misaligned branch/jump destinations.

## Execution and functional examples

### Sum from 1 through 100

`tests/sum_1_to_100.s` initializes an accumulator and counter, adds the counter, increments it, and loops until the limit is exceeded. It stops with `5050` in `a0` using `EBREAK`.

The loop is intentionally built from base integer instructions and covers `ADDI`, `ADD`, `SLTU`, `BEQ`, and `EBREAK`.

### Full opcode exercise

`tests/all_opcodes.s` executes each implemented RV32I instruction category, including positive and negative operands, signed and unsigned branches, sign-extending and zero-extending loads, register and immediate shifts, `FENCE`, `FENCE.I`, `JAL`, `JALR`, and `ECALL`. It deposits `1` in `a0` only on the successful control-flow path.

The test also inspects loaded values to detect sign-extension mistakes and checks a coverage set containing all 40 expected mnemonic groups.

## Verification

`tests/test_riscv.py` contains an independent Python RV32I reference interpreter. It verifies:

- The exact `5050` result for the summation example.
- All arithmetic, comparison, shift, branch, load/store, jump, fence, and system operations.
- Byte/halfword signed and unsigned load behavior.
- `ECALL` and `EBREAK` stop behavior.
- Complete mnemonic coverage for the comprehensive assembly program.
- The SystemC executable, when its path is supplied by CTest.

The CMake test invokes the same Python test program with the built `riscv_tlm` executable. This means the Python semantic model is run on both Python and the compiled SystemC model is run against the same expected results.

Validation performed with local SystemC 3.0.3 produced one CTest test with a 100% pass rate. The Python-only suite also passed; its SystemC case is skipped only when no executable path is supplied directly.

## Complexity and engineering cost

### Runtime complexity

| Component | Time | Space |
| --- | ---: | ---: |
| Fetch/decode/execute one instruction | O(1) | O(1) architectural state |
| One TLM memory transaction | O(B), for B bytes transferred; B <= 4 | O(1) |
| Run a program with N instructions | O(N) | O(N/A memory size) fixed at 1 MiB |
| Load an H-line hex image | O(H + W), where W is word count | O(W), currently within the memory image buffer |
| Assemble S instructions | O(S + L), where L is label lookup/work | O(S + label count) |
| Coverage reporting | O(C log C), for C recorded mnemonics | O(C) |

The simulator's dominant scale parameter is the number of executed instructions. It intentionally uses a direct decoded-execute switch rather than a pipeline model, cache model, or dynamic translation. For a single instruction this remains constant-time, while simulation wall-clock cost depends on SystemC scheduling and host performance.

### Source implementation size

At the time of this document, the committed project contained approximately 826 lines across implementation, build, README, assembler, and test files. The principal measurements were:

- Processor implementation: 198 lines.
- Processor/memory definitions and entry point: 121 lines.
- Memory implementation: 55 lines.
- Python assembler: 139 lines.
- Python/reference verification: 168 lines.
- Assembly examples: 76 lines.
- Build configuration and README: 69 lines.

These are physical line counts, not logical source lines, and exclude generated CMake/SystemC build output and Python bytecode.

### Session resource accounting

The Copilot session metadata currently exposed in the workspace reports:

- Session start: 2026-11-30 14:21:36 UTC (2026-11-30 06:21:36 Pacific).
- Documentation request time: 2026-11-30 16:02 UTC (2026-11-30 08:02 Pacific).
- Elapsed workspace-session duration: approximately 1 hour 41 minutes through this documentation request.
- Two repository commits before this document, adding 15 files and 888 lines according to workspace change metadata at session inspection time.
- Four tracked implementation work items: model core, assembly tests, Python assembler, and verification; all completed.
- One local bare origin and one synchronized `main` branch after implementation completion.

Exact model token consumption, cache-token consumption, monetary price, and per-request API-call counts are not exposed by the available session metadata or local session-store query. Therefore this repository records them as **not available**, rather than estimating billing tokens from source length or inventing a dollar amount. To preserve precise cost accounting, these values should be copied from the hosting service's usage/billing dashboard when required.

The document's approximate source-size figures are also not token counts: source text, comments, tool transcripts, repository content, system context, and model output are tokenized differently and some context may be cached or repeated.

## Limitations and next steps

- Add RV32IM only if multiply/divide requirements are introduced; these encodings are extensions, not RV32I.
- Add CSR and privileged-mode support only alongside a privilege-level and trap design.
- Add a timing model if bus latency, contention, or approximate cycle counts become requirements.
- Add directed fault tests for every illegal encoding and transaction failure.
- Add property or differential testing with an external RV32I reference if one is approved for the project.
