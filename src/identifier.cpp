

#include <fstream>
#include <limits>
#include <unordered_set>
#include <vector>

#include "arch/identifier.hpp"

namespace Engine{

namespace{

// Formato do arquivo: [next_id:u64][count:u64][count x u64]
constexpr uint64_t HEADER_SIZE = sizeof(uint64_t) * 2;

std::expected<void, Error>
write_state(
    const std::filesystem::path& path,
    uint64_t next_id,
    const std::vector<uint64_t>& stack
){
    std::ofstream file(path, std::ios::binary | std::ios::trunc);

    if (!file)
        return std::unexpected(Error::FILE_ERROR);

    const uint64_t count = stack.size();

    file.write(reinterpret_cast<const char*>(&next_id), sizeof(next_id));
    file.write(reinterpret_cast<const char*>(&count), sizeof(count));

    if (count > 0){
        file.write(
            reinterpret_cast<const char*>(stack.data()),
            static_cast<std::streamsize>(count * sizeof(uint64_t))
        );
    }

    file.flush();
    file.close();

    // Verifica erros de escrita, flush e fechamento.
    if (file.fail())
        return std::unexpected(Error::FILE_ERROR);

    return {};
}

} // namespace


IdManager::IdManager(const std::filesystem::path& directory)
    : directory(directory),
      identifiers(directory / "identifiers.db"){}


/*
 * Inicialização
 * Recupera o estado persistido e valida sua consistência:
 *  - tamanho do arquivo compatível com o contador;
 *  - todo id disponível é menor que next_id;
 *  - não há ids duplicados na pilha.
 */
std::expected<void, Error>
IdManager::initialize(){

    initialized = false;
    next_id     = 0;
    available_stack.clear();
    available_set.clear();

    std::error_code ec;

    std::filesystem::create_directories(directory, ec);

    if (ec)
        return std::unexpected(Error::FILE_ERROR);

    const bool exists = std::filesystem::exists(identifiers, ec);

    if (ec)
        return std::unexpected(Error::FILE_ERROR);

    const uint64_t file_size =
        exists ? std::filesystem::file_size(identifiers, ec) : 0;

    if (ec)
        return std::unexpected(Error::FILE_ERROR);

    // Primeira execução (ou arquivo vazio): estado inicial.
    if (file_size == 0){

        if (auto r = write_state(identifiers, 0, {}); !r)
            return r;

        initialized = true;
        return {};
    }

    if (file_size < HEADER_SIZE ||
        (file_size - HEADER_SIZE) % sizeof(uint64_t) != 0)
        return std::unexpected(Error::CORRUPTED_FILE);

    std::ifstream file(identifiers, std::ios::binary);

    if (!file)
        return std::unexpected(Error::FILE_ERROR);

    uint64_t loaded_next = 0;
    uint64_t count       = 0;

    file.read(reinterpret_cast<char*>(&loaded_next), sizeof(loaded_next));
    file.read(reinterpret_cast<char*>(&count), sizeof(count));

    if (!file)
        return std::unexpected(Error::CORRUPTED_FILE);

    // Valida o contador antes de alocar memória com base nele.
    if (count != (file_size - HEADER_SIZE) / sizeof(uint64_t) ||
        count > loaded_next)
        return std::unexpected(Error::CORRUPTED_FILE);

    std::vector<uint64_t> stack(count);

    if (count > 0){
        file.read(
            reinterpret_cast<char*>(stack.data()),
            static_cast<std::streamsize>(count * sizeof(uint64_t))
        );

        if (!file)
            return std::unexpected(Error::CORRUPTED_FILE);
    }

    std::unordered_set<uint64_t> set;
    set.reserve(count);

    for (const uint64_t id : stack){
        if (id >= loaded_next || !set.insert(id).second)
            return std::unexpected(Error::CORRUPTED_FILE);
    }

    next_id         = loaded_next;
    available_stack = std::move(stack);
    available_set   = std::move(set);
    initialized     = true;

    return {};
}


/*
 * Alocação
 * Reutiliza um identificador disponível ou gera um novo.
 */
std::expected<uint64_t, Error>
IdManager::allocate_id(){

    if (!initialized)
        return std::unexpected(Error::FILE_ERROR);

    if (!available_stack.empty()){
        const uint64_t id = available_stack.back();
        available_stack.pop_back();
        available_set.erase(id);

        return id;
    }

    // Espaço de identificadores esgotado.
    if (next_id == std::numeric_limits<uint64_t>::max())
        return std::unexpected(Error::FILE_ERROR);

    return next_id++;
}


/*
 * Liberação
 * Devolve um identificador à pilha de disponíveis.
 * Rejeita ids nunca alocados e liberações duplicadas, que
 * fariam o mesmo id ser entregue a dois donos.
 */
std::expected<void, Error>
IdManager::release_id(uint64_t id){

    if (!initialized)
        return std::unexpected(Error::FILE_ERROR);

    if (id >= next_id)
        return std::unexpected(Error::FILE_ERROR);

    if (!available_set.insert(id).second)
        return std::unexpected(Error::FILE_ERROR);

    available_stack.push_back(id);

    return {};
}


/*
 * Encerramento
 * Persiste o estado e invalida o gerenciador. Se a gravação falhar,
 * o estado em memória é mantido para que o chamador possa tentar de novo.
 * Chamar close() em um gerenciador já encerrado é um no-op.
 */
std::expected<void, Error>
IdManager::close(){

    if (!initialized)
        return {};

    if (auto r = write_state(identifiers, next_id, available_stack); !r)
        return r;

    initialized = false;
    available_stack.clear();
    available_set.clear();

    return {};
}

}