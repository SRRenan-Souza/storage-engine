#pragma once

#include <string>
#include <filesystem>
#include "memory.hpp"

#include "arch/identifier.hpp"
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

class Storage{
private:
    Memory memory;
    IdManager identifier;
    
public:
    explicit Storage(const std::filesystem::path& directory);

    std::expected<void, Error> initialize();

    // [Interface]: Operações fornecidas ao programa principal.
    std::expected<Record, Error>
    get(uint64_t key);

    std::expected<void, Error>
    put(uint64_t key, const std::string& value);

    std::expected<void, Error>
    remove(uint64_t key);
    
    std::expected<void, Error>
    close();
};

}