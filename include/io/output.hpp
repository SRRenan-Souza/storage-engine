#pragma once

#include <expected>
#include <ostream>
#include <string>

#include "io/operation.hpp"

namespace Output{

struct Error{
    std::string message;
};

class Writer{
private:
    std::ostream& stream;

public:
    explicit Writer(std::ostream& stream);

    std::expected<void, Error>
    write(const Operation::Result& result);
};

}