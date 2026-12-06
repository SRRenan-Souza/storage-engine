#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <nlohmann/json.hpp>

#include "io/operation.hpp"


/*
 * Gerenciador de Workload (Workload)
 * Entidade responsável pela leitura e interpretação das solicitações
 * de execução fornecidas ao motor de armazenamento.
 *
 * - Gerencia a leitura dos comandos de entrada, organizados em um
 *   arquivo de workload no formato definido pelo sistema.
 *
 * - Interpreta as instruções recebidas e prepara os parâmetros
 *   necessários para sua execução.
 *
 * - Abstrai os detalhes de leitura e interpretação dos arquivos
 *   de entrada da lógica de execução do motor.
 *
 */
namespace Workload{

// Erros de leitura.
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