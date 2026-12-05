#pragma once

#include <cstdint>
#include <ostream>
#include <string>

class Output{
private:
    std::ostream& stream;

public:
    explicit Output(std::ostream& stream);

    void success(uint64_t id);
    void success(uint64_t id, const std::string& value);
    void not_found(uint64_t id);

    // Espaço reservado para formatação de erros.
    void error(uint64_t id);
};