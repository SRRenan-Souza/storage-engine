#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <nlohmann/json.hpp>

#include "io/operation.hpp"

namespace Workload{

struct Error{
    uint64_t line = 0;
    std::optional<uint64_t> id;
    std::optional<std::string> operation;
    std::string message;
};

class Reader{
private:
    std::ifstream file;
    std::filesystem::path path;
    uint64_t line_number = 0;

    std::expected<Operation::Request, Error>
    parse(const nlohmann::json& value);
    
public:
    explicit Reader(const std::filesystem::path& path);

    std::expected<std::optional<Operation::Request>, Error> next();

    const std::filesystem::path& get_path() const noexcept;
    uint64_t get_line_number() const noexcept;
};


}