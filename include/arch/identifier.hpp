#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <vector>
#include <unordered_set>

#include "error/failures.hpp"

namespace Engine{
  
/*
 * Gerenciador de Identificadores (IdManager)
 * Entidade responsável pelo controle e gerenciamento dos identificadores
 * utilizados pelas estruturas persistentes do banco de dados.
 *
 * - Gerencia a alocação e a liberação de identificadores, permitindo
 *   a reutilização de IDs disponíveis.
 *
 * - Mantém o controle dos identificadores em uso e daqueles disponíveis
 *   para novas alocações.
 *
 * - Garante a persistência do estado de alocação, permitindo recuperar
 *   o controle dos identificadores após a reinicialização do sistema.
 *
 */
class IdManager{
private:
    // Formato do cabeçalho.
    static constexpr uint64_t HEADER_SIZE = sizeof(uint64_t) * 2;

    // Diretório do arquivo de identificadores.
    std::filesystem::path directory;
    std::filesystem::path identifiers;

    bool initialized = false;

    // Gerenciamento de identificadores disponíveis.
    uint64_t next_id = 0;
    std::vector<uint64_t> available_stack;
    std::unordered_set<uint64_t> available_set;

public:
    explicit IdManager(const std::filesystem::path& directory);

    std::expected<void, Error> initialize();

    // Alocação e liberação de identificadores.
    std::expected<uint64_t, Error> allocate_id();
    std::expected<void, Error> release_id(uint64_t id);

    std::expected<void, Error> close();
};

}