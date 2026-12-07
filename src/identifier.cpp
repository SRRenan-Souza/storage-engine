#include <limits>
#include <unordered_set>
#include <vector>
#include <fcntl.h>

#include "arch/identifier.hpp"
#include "utils/sparce.hpp"

namespace Engine{

namespace {


/*
 * Persistência de estado
 * Gravação de 'next_id', a quantidade de identificadores disponíveis 
 * e a pilha de identificadores reutilizáveis em 'path' truncando o 
 * arquivo anterior via pwrite_all.
 * 
 */
std::expected<void, Error>
write_state(
    const std::filesystem::path& path,
    uint64_t next_id,
    const std::vector<uint64_t>& stack
){
    Fd fd(::open(
        path.c_str(),
        O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC,
        0644
    ));

    if (!fd.ok())
        return std::unexpected(Error::FILE_ERROR);

    const uint64_t count = stack.size();
    uint64_t offset      = 0;

    if (!pwrite_all(
        fd.get(),
        reinterpret_cast<const std::byte*>(&next_id),
        sizeof(next_id),
        offset
    )){
        return std::unexpected(Error::FILE_ERROR);
    }
    offset += sizeof(next_id);

    if (!pwrite_all(
        fd.get(),
        reinterpret_cast<const std::byte*>(&count),
        sizeof(count),
        offset
    )){
        return std::unexpected(Error::FILE_ERROR);
    }
    offset += sizeof(count);

    if (count > 0){
        const size_t bytes_size = count * sizeof(uint64_t);

        if (!pwrite_all(
            fd.get(),
            reinterpret_cast<const std::byte*>(stack.data()),
            bytes_size,
            offset
        )){
            return std::unexpected(Error::FILE_ERROR);
        }
    }

    return {};
}

}


IdManager::IdManager(const std::filesystem::path& directory)
    : directory(directory),
      identifiers(directory / "identifiers.db"){}


/*
 * Inicialização
 * Recupera o estado persistido e valida sua consistência
 * e o tamanho do arquivo compatível com o contador.
 * 
 */
std::expected<void, Error>
IdManager::initialize(){

    initialized = false;

    // Carregamento do cabeçalho.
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

    if (file_size == 0){
        if (auto r = write_state(identifiers, 0, {}); !r)
            return r;

        initialized = true;
        return {};
    }

    // Validação do cabeçalho.
    if (file_size < HEADER_SIZE ||
        (file_size - HEADER_SIZE) % sizeof(uint64_t) != 0)
        return std::unexpected(Error::CORRUPTED_FILE);

    Fd fd(::open(identifiers.c_str(), O_RDONLY | O_CLOEXEC));

    if (!fd.ok())
        return std::unexpected(Error::FILE_ERROR);

    uint64_t loaded_next = 0;
    uint64_t count       = 0;
    uint64_t offset      = 0;

    if (!pread_all(
        fd.get(),
        reinterpret_cast<std::byte*>(&loaded_next),
        sizeof(loaded_next),
        offset
    )){
        return std::unexpected(Error::CORRUPTED_FILE);
    }
    offset += sizeof(loaded_next);

    if (!pread_all(
        fd.get(),
        reinterpret_cast<std::byte*>(&count),
        sizeof(count),
        offset
    )){
        return std::unexpected(Error::CORRUPTED_FILE);
    }
    offset += sizeof(count);

    if (count != (file_size - HEADER_SIZE) / sizeof(uint64_t) ||
        count > loaded_next)
        return std::unexpected(Error::CORRUPTED_FILE);

    std::vector<uint64_t> stack(count);

    if (count > 0){
        const size_t bytes_size = count * sizeof(uint64_t);

        if (!pread_all(
            fd.get(),
            reinterpret_cast<std::byte*>(stack.data()),
            bytes_size,
            offset
        )){
            return std::unexpected(Error::CORRUPTED_FILE);
        }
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
 * Persiste o estado e valida o gerenciador. Se a gravação 
 * falhar, o estado em memória é mantido.
 */
std::expected<void, Error>
IdManager::close(){

    if (!initialized)
        return {};

    if (auto result = write_state(identifiers, next_id, available_stack); !result)
        return result;

    initialized = false;
    available_stack.clear();
    available_set.clear();

    return {};
}

}