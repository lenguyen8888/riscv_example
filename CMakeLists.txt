cmake_minimum_required(VERSION 3.16)
project(riscv_tlm_example LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT DEFINED SYSTEMC_ROOT)
  set(SYSTEMC_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../systemc-3.0.3")
endif()
set(SYSTEMC_ROOT "${SYSTEMC_ROOT}" CACHE PATH "Root of the SystemC installation")

find_package(SystemCLanguage CONFIG REQUIRED
  HINTS
    "${SYSTEMC_ROOT}"
    "${SYSTEMC_ROOT}/build"
    "${SYSTEMC_ROOT}/install"
    "${SYSTEMC_ROOT}/install/lib/cmake/SystemCLanguage"
    "${SYSTEMC_ROOT}/cmake"
    "$ENV{SYSTEMC_ROOT}"
    "$ENV{SYSTEMC_ROOT}/build"
    "$ENV{SYSTEMC_ROOT}/install/lib/cmake/SystemCLanguage"
)

add_executable(riscv_tlm
  src/main.cpp
  src/riscv_cpu.cpp
  src/riscv_cpu_rtl.cpp
  src/memory.cpp
)
target_include_directories(riscv_tlm PRIVATE include)
target_link_libraries(riscv_tlm PRIVATE SystemC::systemc)
target_compile_definitions(riscv_tlm PRIVATE SC_INCLUDE_DYNAMIC_PROCESSES)

find_package(Python3 COMPONENTS Interpreter REQUIRED)
find_program(RISCV_CLANG
  NAMES clang
  HINTS "C:/Program Files/LLVM/bin"
)
find_program(RISCV_LLD
  NAMES ld.lld ld
  HINTS "C:/Program Files/LLVM/bin"
)
find_program(RISCV_OBJCOPY
  NAMES llvm-objcopy
  HINTS "C:/Program Files/LLVM/bin"
)

if(RISCV_CLANG AND RISCV_LLD AND RISCV_OBJCOPY)
  set(RISCV_TARGET_FLAGS
    --target=riscv32-unknown-elf
    -march=rv32i
    -mabi=ilp32
  )
  set(FIBONACCI_BUILD_DIR "${CMAKE_CURRENT_BINARY_DIR}/fibonacci")
  set(FIBONACCI_ASM "${FIBONACCI_BUILD_DIR}/fibonacci-rv32i.s")
  set(FIBONACCI_C_OBJ "${FIBONACCI_BUILD_DIR}/fibonacci.o")
  set(FIBONACCI_START_OBJ "${FIBONACCI_BUILD_DIR}/fibonacci_start.o")
  set(FIBONACCI_ELF "${FIBONACCI_BUILD_DIR}/fibonacci.elf")
  set(FIBONACCI_BIN "${FIBONACCI_BUILD_DIR}/fibonacci.bin")
  set(FIBONACCI_HEX "${CMAKE_CURRENT_SOURCE_DIR}/tests/fibonacci.hex")

  add_custom_command(
    OUTPUT "${FIBONACCI_ASM}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${FIBONACCI_BUILD_DIR}"
    COMMAND ${RISCV_CLANG} ${RISCV_TARGET_FLAGS} -O2 -S
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/fibonacci.c" -o "${FIBONACCI_ASM}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/fibonacci.c"
    COMMENT "Compiling Fibonacci C to RV32I assembly"
    VERBATIM
  )
  add_custom_command(
    OUTPUT "${FIBONACCI_C_OBJ}"
    COMMAND ${RISCV_CLANG} ${RISCV_TARGET_FLAGS} -O2 -c
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/fibonacci.c" -o "${FIBONACCI_C_OBJ}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/fibonacci.c"
    COMMENT "Compiling Fibonacci C for RV32I"
    VERBATIM
  )
  add_custom_command(
    OUTPUT "${FIBONACCI_START_OBJ}"
    COMMAND ${RISCV_CLANG} ${RISCV_TARGET_FLAGS} -c
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/fibonacci_start.s" -o "${FIBONACCI_START_OBJ}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/fibonacci_start.s"
    COMMENT "Assembling RV32I Fibonacci entry point"
    VERBATIM
  )
  add_custom_command(
    OUTPUT "${FIBONACCI_ELF}"
    COMMAND ${RISCV_LLD} -m elf32lriscv -nostdlib --entry=_start --Ttext=0 --image-base=0
      "${FIBONACCI_START_OBJ}" "${FIBONACCI_C_OBJ}" -o "${FIBONACCI_ELF}"
    DEPENDS "${FIBONACCI_START_OBJ}" "${FIBONACCI_C_OBJ}"
    COMMENT "Linking RV32I Fibonacci ELF"
    VERBATIM
  )
  add_custom_command(
    OUTPUT "${FIBONACCI_BIN}"
    COMMAND ${RISCV_OBJCOPY} -O binary --only-section=.text
      "${FIBONACCI_ELF}" "${FIBONACCI_BIN}"
    DEPENDS "${FIBONACCI_ELF}"
    COMMENT "Extracting linked RV32I text section"
    VERBATIM
  )
  add_custom_command(
    OUTPUT "${FIBONACCI_HEX}"
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/tools/binary_to_hex.py"
      "${FIBONACCI_BIN}" "${FIBONACCI_HEX}"
    DEPENDS "${FIBONACCI_BIN}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/binary_to_hex.py"
    COMMENT "Generating Fibonacci SystemC test image"
    VERBATIM
  )
  add_custom_target(riscv_fibonacci ALL
    DEPENDS "${FIBONACCI_ASM}" "${FIBONACCI_HEX}"
  )
else()
  message(WARNING "RISC-V LLVM tools not found; Fibonacci C cross-build target is disabled")
endif()

enable_testing()
add_test(NAME python_and_systemc_verification
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_riscv.py $<TARGET_FILE:riscv_tlm>
)
