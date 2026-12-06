
#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <string>

#include "error/failures.hpp"



/*
 * Operações (Operation)
 * Entidade responsável pela execução das operações solicitadas ao
 * motor de armazenamento.
 *
 * - Implementa as interfaces fundamentais de manipulação dos registros,
 *   incluindo inserção, atualização, remoção, busca e varredura.
 *
 * - Centraliza as regras de execução e validação das operações,
 *   abstraindo os detalhes internos de gerenciamento de memória e disco.
 *
 */
namespace Operation{

// Tipos de operações.
enum class Type{
    PUT,
    GET,
    DELETE,
    VERIFY,
    INVALID
};

// Estado das operações.
enum class Status{
    SUCCESS,
    NOT_FOUND,
    FAILURE
};

// Requisições de execução.
struct Request{
    uint64_t id;
    uint64_t line;

    Type type;
    std::string name;

    std::optional<uint64_t> key;
    std::optional<std::string> value;
};

// Resultados da execução.
struct Result{
    uint64_t id;
    Status status;

    std::optional<std::string> value;
    std::optional<std::string> error;
};

// Registro de falhas.
struct Failure{
    std::optional<Engine::Error> error;
    std::string message;
};

// Interface de execução uniforme.
std::expected<Result, Failure>
execute(
    const Request& request,
    std::expected<void, Engine::Error> result,
    std::optional<std::string> value = std::nullopt
);

}
