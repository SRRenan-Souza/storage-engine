#pragma once

#include <expected>
#include <ostream>
#include <string>

#include "io/operation.hpp"


/*
 * Saída (Output)
 * Entidade responsável pelo gerenciamento da saída produzida
 * durante a execução do motor de armazenamento.
 *
 * - Recebe os resultados das operações executadas pelo motor e
 *   organiza sua representação no formato esperado pela interface.
 *
 * - Centraliza a escrita dos resultados nos arquivos de saída,
 *   abstraindo os detalhes de formatação e persistência.
 *
 */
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