#pragma once

#include <string>
#include <filesystem>
#include "memory.hpp"

#include "arch/identifier.hpp"
#include "error/failures.hpp"


namespace Engine{
    
/*
 * Motor de Armazenamento (Storage Engine)
 * Entidade central responsável pela coordenação e execução das
 * operações do banco de dados.
 *
 * - Recebe as solicitações da interface de execução e coordena
 *   as operações de leitura, escrita, busca e manutenção.
 *
 * - Integra os gerenciadores de memória, arquivos e identificadores,
 *   coordenando o acesso às estruturas persistentes do banco.
 *
 * - Gerencia o fluxo de operações entre índices, páginas e registros,
 *   garantindo a consistência das alterações realizadas.
 *
 * - Coordena a recuperação e a persistência dos dados, abstraindo
 *   os detalhes de gerenciamento interno das demais camadas.
 *
 */
class Storage{
private:
    std::filesystem::path directory;

    Memory memory;
    IdManager identifier;
    
    bool initialized = false;
    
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

    // [Verificação]: integridade dos arquivos persistentes.
    std::expected<void, Error>
    verify();
    
    std::expected<void, Error>
    close();
};

}