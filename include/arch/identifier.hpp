#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <vector>

#include "error/failures.hpp"

/*
 * Motor de Armazenamento (Storage Engine)
 * Entidade central de execução do banco de dados.
 * 
 * - Recebe comandos diretos da interface de execução no programa principal
 *   e orquestra as operações solicitadas (leitura, escrita, busca e manutenção).
 * 
 * - Opera em conjunto com a memória interna (buffer pool, páginas e índices
 *   carregados e estruturas auxiliares) para mediar o acesso, validação e 
 *   persistência dos registros em disco.
 * 
 */

namespace Engine{

class IdManager{
private:
    std::filesystem::path directory;
    std::filesystem::path identifiers;

    uint64_t next_id = 0;
    std::vector<uint64_t> available_stack;

public:
    explicit IdManager(const std::filesystem::path& directory);

    std::expected<void, Error> initialize();
    std::expected<uint64_t, Error> allocate_id();
    std::expected<void, Error> release_id(uint64_t id);

    std::expected<void, Error> close();
};

}