#pragma once

#include <cstdint>
#include <string>
#include <systemc>
#include <tlm>
#include <tlm_utils/simple_target_socket.h>
#include <vector>

class TlmMemory : public sc_core::sc_module {
public:
    tlm_utils::simple_target_socket<TlmMemory> target;
    TlmMemory(sc_core::sc_module_name name, std::size_t size = 1u << 20);
    void load_hex(const std::string& path, std::uint32_t start_address = 0);
    std::uint32_t read32(std::uint32_t address) const;
private:
    void b_transport(tlm::tlm_generic_payload& transaction, sc_core::sc_time& delay);
    std::vector<std::uint8_t> memory_;
};
