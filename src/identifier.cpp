#include <fstream>

#include "arch/identifier.hpp"

namespace Engine{

IdManager::IdManager(const std::filesystem::path& directory)
    : directory(directory),
      identifiers(directory / "identifiers.db"){}

/*
 * Inicialização
 * Recupera o estado persistido do gerenciador.
 */

std::expected<void, Error>
IdManager::initialize(){

    std::error_code ec;

    std::filesystem::create_directories(directory, ec);

    if (ec)
        return std::unexpected(Error::FILE_ERROR);

    // Verifica se o arquivo existe.
    const bool exists = std::filesystem::exists(identifiers, ec);

    if (ec)
        return std::unexpected(Error::FILE_ERROR);

    // Cria ou recria o arquivo caso não exista ou esteja vazio.
    if (!exists || std::filesystem::file_size(identifiers, ec) == 0){

        if (ec)
            return std::unexpected(Error::FILE_ERROR);

        std::ofstream file(
            identifiers,
            std::ios::binary | std::ios::trunc
        );

        if (!file)
            return std::unexpected(Error::FILE_ERROR);

        next_id = 0;
        available_stack.clear();

        const uint64_t count = 0;

        file.write(
            reinterpret_cast<const char*>(&next_id),
            sizeof(next_id)
        );

        file.write(
            reinterpret_cast<const char*>(&count),
            sizeof(count)
        );

        file.flush();

        if (!file)
            return std::unexpected(Error::FILE_ERROR);

        return {};
    }

    // Recupera o estado persistido.
    std::ifstream file(identifiers, std::ios::binary);

    if (!file)
        return std::unexpected(Error::FILE_ERROR);

    uint64_t count = 0;

    file.read(reinterpret_cast<char*>(&next_id), sizeof(next_id));
    file.read(reinterpret_cast<char*>(&count), sizeof(count));

    if (!file)
        return std::unexpected(Error::CORRUPTED_FILE);

    // Valida o tamanho esperado do arquivo.
    const uint64_t header_size = sizeof(uint64_t) * 2;
    const uint64_t file_size   = std::filesystem::file_size(identifiers, ec);

    if (ec || file_size < header_size ||
        count != (file_size - header_size) / sizeof(uint64_t) ||
        (file_size - header_size) % sizeof(uint64_t) != 0)
        return std::unexpected(Error::CORRUPTED_FILE);

    available_stack.resize(count);

    if (count > 0){

        file.read(
            reinterpret_cast<char*>(available_stack.data()),
            static_cast<std::streamsize>(count * sizeof(uint64_t))
        );

        if (!file)
            return std::unexpected(Error::CORRUPTED_FILE);
    }

    return {};
}



/*
 * Alocação
 * Reutiliza um identificador disponível ou gera um novo.
 */
std::expected<uint64_t, Error>
IdManager::allocate_id(){

    std::error_code ec;

    if (!std::filesystem::is_regular_file(identifiers, ec) || ec)
        return std::unexpected(Error::FILE_ERROR);

    // Reutiliza um identificador liberado.
    if (!available_stack.empty()){
        const uint64_t id = available_stack.back();
        available_stack.pop_back();

        return id;
    }

    return next_id++;
}


/*
 * Liberação
 * Devolve um identificador à pilha de disponíveis.
 */
std::expected<void, Error>
IdManager::release_id(uint64_t id){

    std::error_code ec;

    if (!std::filesystem::is_regular_file(identifiers, ec) || ec)
        return std::unexpected(Error::FILE_ERROR);

    if (id >= next_id)
        return std::unexpected(Error::FILE_ERROR);

    available_stack.push_back(id);

    return {};
}


/*
 * Encerramento
 * Persiste o estado atual do gerenciador.
 */
std::expected<void, Error>
IdManager::close(){

    std::error_code ec;

    if (!std::filesystem::is_regular_file(identifiers, ec) || ec)
        return std::unexpected(Error::FILE_ERROR);

    std::ofstream file(
        identifiers,
        std::ios::binary | std::ios::trunc
    );

    if (!file)
        return std::unexpected(Error::FILE_ERROR);

    const uint64_t count = available_stack.size();

    file.write(
        reinterpret_cast<const char*>(&next_id),
        sizeof(next_id)
    );

    file.write(
        reinterpret_cast<const char*>(&count),
        sizeof(count)
    );

    if (count > 0){
        file.write(
            reinterpret_cast<const char*>(available_stack.data()),
            static_cast<std::streamsize>(count * sizeof(uint64_t))
        );
    }

    file.flush();

    if (!file)
        return std::unexpected(Error::FILE_ERROR);

    file.close();

    if (file.fail())
        return std::unexpected(Error::FILE_ERROR);

    return {};
}

}