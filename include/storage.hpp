#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <vector>

#include "memory.hpp"
#include "pagination.hpp"
#include "errors.hpp"

class Storage {
private:
    static constexpr uint64_t INTERVAL = 511;
    
    Memory& memory;

    std::expected<uint64_t, StorageError>
    find_page(uint64_t key);

public:

    explicit Storage(Memory& memory);

    std::expected<void, StorageError>
    put(uint64_t key, const std::string& value);

    std::expected<Record, StorageError>
    get(uint64_t key);

    std::expected<void, StorageError>
    remove(uint64_t key);

    std::expected<std::vector<Record>, StorageError>
    scan(uint64_t start_key, uint64_t end_key);
};