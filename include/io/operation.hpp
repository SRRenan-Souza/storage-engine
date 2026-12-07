
#pragma once

#include <cstdint>
#include <optional>
#include <string>


/*
 * Operações (Operation)
 * Estruturas de transporte entre o workload, a main e a saída.
 *
 * - Request: requisição lida do arquivo de entrada.
 * - Result: resposta que será gravada no arquivo de saída.
 *
 * A decisão de qual operação executar e a tradução de Engine::Error
 * para Status/message ficam na main.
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
    ERROR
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
    std::optional<std::string> message;
};

}
