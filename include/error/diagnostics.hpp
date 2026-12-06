#pragma once

#include <cstdint>
#include <exception>
#include <iostream>
#include <optional>
#include <string>

namespace Diagnostics{

struct Context{
    std::string file;

    std::optional<uint64_t> line;
    std::optional<uint64_t> id;
    std::optional<std::string> operation;
};

class Reporter{
private:
    std::ostream& stream;

public:
    explicit Reporter(std::ostream& stream = std::cerr);

    void report(
        const std::string& message,
        const Context& context = {}
    );

    void report_exception(
        const std::exception& exception,
        const Context& context = {}
    );
};

}