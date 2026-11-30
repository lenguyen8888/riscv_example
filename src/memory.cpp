#include "memory.hpp"

#include <algorithm>
#include <fstream>
#include <sstream>
#include <stdexcept>

TlmMemory::TlmMemory(sc_core::sc_module_name name, std::size_t size)
    : sc_core::sc_module(name), target("target"), memory_(size, 0) {
    target.register_b_transport(this, &TlmMemory::b_transport);
}

void TlmMemory::b_transport(tlm::tlm_generic_payload& tx, sc_core::sc_time& delay) {
    const auto address = static_cast<std::size_t>(tx.get_address());
    const auto length = tx.get_data_length();
    if (address > memory_.size() || length > memory_.size() - address) {
        tx.set_response_status(tlm::TLM_ADDRESS_ERROR_RESPONSE);
        return;
    }
    auto* data = tx.get_data_ptr();
    if (tx.is_read()) std::copy_n(memory_.data() + address, length, data);
    else if (tx.is_write()) std::copy_n(data, length, memory_.data() + address);
    else { tx.set_response_status(tlm::TLM_COMMAND_ERROR_RESPONSE); return; }
    tx.set_response_status(tlm::TLM_OK_RESPONSE);
    delay += sc_core::SC_ZERO_TIME;
}

void TlmMemory::load_hex(const std::string& path, std::uint32_t start_address) {
    std::ifstream input(path);
    if (!input) throw std::runtime_error("cannot open hex file: " + path);
    std::string line;
    std::uint32_t address = start_address;
    while (std::getline(input, line)) {
        const auto marker = line.find_first_of("#;");
        if (marker != std::string::npos) line.erase(marker);
        std::istringstream row(line);
        std::string word;
        while (row >> word) {
            if (word.empty()) continue;
            if (word.rfind("@", 0) == 0) { address = static_cast<std::uint32_t>(std::stoul(word.substr(1), nullptr, 16)); continue; }
            const auto value = static_cast<std::uint32_t>(std::stoul(word, nullptr, 16));
            if (address > memory_.size() - 4) throw std::runtime_error("hex image exceeds memory");
            for (unsigned i = 0; i < 4; ++i) memory_[address + i] = static_cast<std::uint8_t>(value >> (8 * i));
            address += 4;
        }
    }
}

std::uint32_t TlmMemory::read32(std::uint32_t address) const {
    if (address > memory_.size() - 4) throw std::runtime_error("read32 outside memory");
    return static_cast<std::uint32_t>(memory_[address]) |
           static_cast<std::uint32_t>(memory_[address + 1]) << 8 |
           static_cast<std::uint32_t>(memory_[address + 2]) << 16 |
           static_cast<std::uint32_t>(memory_[address + 3]) << 24;
}
