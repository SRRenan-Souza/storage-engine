#pragma once

#include <expected>
#include <filesystem>

#include "error/failures.hpp"

namespace Engine{

/*
 * Verificador (Verifier)
 * Entidade responsável pela verificação de integridade dos arquivos
 * persistentes do motor.
 *
 * - Leitura de 'pages.db', 'indexes.db' e 'identifiers.db' diretamente 
 *   do disco, sem carregar páginas ou dicionários no cache do Memory.
 *
 * - Reutiliza apenas as constantes de formato de página e dicionário 
 *   para validar cabeçalhos, slots, registros, mappings e referências.
 *
 */
class Verifier{
private:
    std::filesystem::path directory;

public:
    explicit Verifier(const std::filesystem::path& directory);

    std::expected<void, Error> 
    run() const;
};

}