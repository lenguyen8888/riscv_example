cmake_minimum_required(VERSION 3.16)
project(riscv_tlm_example LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(SystemCLanguage CONFIG REQUIRED
  HINTS "${SYSTEMC_ROOT}" "$ENV{SYSTEMC_ROOT}"
)

add_executable(riscv_tlm
  src/main.cpp
  src/riscv_cpu.cpp
  src/memory.cpp
)
target_include_directories(riscv_tlm PRIVATE include)
target_link_libraries(riscv_tlm PRIVATE SystemC::systemc)
target_compile_definitions(riscv_tlm PRIVATE SC_INCLUDE_DYNAMIC_PROCESSES)

enable_testing()
find_package(Python3 COMPONENTS Interpreter REQUIRED)
add_test(NAME python_and_systemc_verification
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_riscv.py $<TARGET_FILE:riscv_tlm>
)
