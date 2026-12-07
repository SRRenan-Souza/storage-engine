#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <filesystem>
#include <utility>
#include <vector>

#include "error/integrity.hpp"
#include "meta/indexing.hpp"
#include "meta/pagination.hpp"
#include "utils/binary.hpp"
#include "utils/sparce.hpp"

namespace Engine{
    
namespace {

std::expected<uint64_t, Error> size_of(int fd){
    struct stat info{};

    if (::fstat(fd, &info) == -1 || info.st_size < 0)
        return std::unexpected(Error::READ_ERROR);

    return static_cast<uint64_t>(info.st_size);
}


/*
 *  Leitura de página
 *  Carregamento de 8KB de 'page_id' diretamente do arquivo.
 */
std::expected<bool, Error> read_page(
    int fd,
    uint64_t file_size,
    uint64_t page_id,
    Page::Buffer& buffer
){
    if (page_id >= (1ULL << Page::PAGE_BITS))
        return std::unexpected(Error::INVALID_FILE_SIZE);

    const uint64_t offset = Page::page_offset(page_id);

    if (offset > file_size || Page::PAGE_SIZE > file_size - offset)
        return std::unexpected(Error::CORRUPTED_FILE);

    if (!pread_all(fd, buffer.data(), buffer.size(), offset))
        return std::unexpected(Error::READ_ERROR);

    if (is_all_zero(buffer.data(), buffer.size()))
        return false;

    return true;
}


/*
 *  Validação de página
 *  Confere cabeçalho, slots, registros, ordenação das chaves e ausência
 *  de sobreposição entre registros, sem criar um objeto página.
 */
std::expected<void, Error> validate_page(
    const Page::Buffer& buffer,
    uint64_t expected_page_id
){
    // Leitura do cabeçalho.
    const uint64_t page_id = load_value<uint64_t>(
        buffer.data() + Page::PAGE_ID_OFFSET);

    const uint16_t free_end = load_value<uint16_t>(
        buffer.data() + Page::FREE_END_OFFSET);

    const uint16_t fragmentation = load_value<uint16_t>(
        buffer.data() + Page::FRAGMENTION_OFFSET);

    const uint16_t slot_count = load_value<uint16_t>(
        buffer.data() + Page::SLOT_COUNT_OFFSET);

    // Validação de identificadores, quantidades e tamanhos.
    const size_t max_slots =
        (Page::PAGE_SIZE - Page::HEADER_SIZE) / Page::SLOT_SIZE;

    const size_t slots_end =
        Page::HEADER_SIZE +
        static_cast<size_t>(slot_count) * Page::SLOT_SIZE;

    if (page_id != expected_page_id)
        return std::unexpected(Error::CORRUPTED_FILE);

    if (slot_count == 0 || slot_count > max_slots)
        return std::unexpected(Error::CORRUPTED_FILE);

    if (free_end < slots_end || free_end > Page::PAGE_SIZE)
        return std::unexpected(Error::CORRUPTED_FILE);

    if (fragmentation > Page::PAGE_SIZE - free_end)
        return std::unexpected(Error::CORRUPTED_FILE);

    // Verificação de compartimentos.
    std::vector<std::pair<uint32_t, uint32_t>> spans;
    spans.reserve(slot_count);

    uint64_t previous_key = 0;
    uint16_t block_id = 0;
    uint32_t dict_id = 0;
    bool first = true;

    for (uint16_t i = 0; i < slot_count; ++i){

        const size_t position =
            Page::HEADER_SIZE + static_cast<size_t>(i) * Page::SLOT_SIZE;

        const uint16_t offset =
            load_value<uint16_t>(buffer.data() + position);

        const uint16_t size =
            load_value<uint16_t>(buffer.data() + position + sizeof(uint16_t));

        // Um registro válido tem, no mínimo, a chave de 8 bytes.
        if (size < sizeof(uint64_t))
            return std::unexpected(Error::CORRUPTED_FILE);

        const uint32_t end = static_cast<uint32_t>(offset) + size;

        if (offset < free_end || end > Page::PAGE_SIZE)
            return std::unexpected(Error::CORRUPTED_FILE);

        const uint64_t key =
            load_value<uint64_t>(buffer.data() + offset);

        if (!first){
            if (key <= previous_key)
                return std::unexpected(Error::CORRUPTED_FILE);

            if (Dictionary::resolve_block_id(key) != block_id ||
                Dictionary::resolve_dict_id(key) != dict_id)
                return std::unexpected(Error::CORRUPTED_FILE);
        }
        else{
            block_id = Dictionary::resolve_block_id(key);
            dict_id  = Dictionary::resolve_dict_id(key);
            first = false;
        }

        previous_key = key;
        spans.emplace_back(offset, end);
    }

    // Registros não podem se sobrepor dentro da página.
    std::sort(spans.begin(), spans.end());

    for (size_t i = 1; i < spans.size(); ++i){
        if (spans[i - 1].second > spans[i].first)
            return std::unexpected(Error::CORRUPTED_FILE);
    }

    return {};
}


/*
 *  Validação do arquivo de identificadores
 *  Confere o cabeçalho e a pilha de identificadores livres.
 */
std::expected<void, Error> verify_identifiers(
    const std::filesystem::path& path
){
    Fd fd(::open(path.c_str(), O_RDONLY | O_CLOEXEC));

    if (!fd.ok())
        return std::unexpected(
            errno == ENOENT ? Error::FILE_NOT_FOUND : Error::READ_ERROR
        );

    const auto size_result = size_of(fd.get());

    if (!size_result)
        return std::unexpected(size_result.error());

    const uint64_t file_size = *size_result;

    // Validação do tamanho.
    if (file_size < sizeof(uint64_t) * 2 ||
        (file_size - sizeof(uint64_t) * 2) % sizeof(uint64_t) != 0)
        return std::unexpected(Error::INVALID_FILE_SIZE);

    uint64_t next_id = 0;
    uint64_t count = 0;

    // validação dos metadados.
    if (!pread_all(
        fd.get(),
        reinterpret_cast<std::byte*>(&next_id),
        sizeof(next_id),
        0
    )){
        return std::unexpected(Error::READ_ERROR);
    }

    if (!pread_all(
        fd.get(),
        reinterpret_cast<std::byte*>(&count),
        sizeof(count),
        sizeof(uint64_t)
    )){
        return std::unexpected(Error::READ_ERROR);
    }

    if (count != (file_size - sizeof(uint64_t) * 2) / sizeof(uint64_t) ||
        count > next_id)
        return std::unexpected(Error::CORRUPTED_FILE);

    if (next_id > (1ULL << Page::PAGE_BITS))
        return std::unexpected(Error::CORRUPTED_FILE);

    // Validação de cruzada de identificadores.
    std::vector<uint64_t> free_ids(static_cast<size_t>(count));

    if (count > 0 && !pread_all(
        fd.get(),
        reinterpret_cast<std::byte*>(free_ids.data()),
        static_cast<size_t>(count) * sizeof(uint64_t),
        sizeof(uint64_t) * 2
    )){
        return std::unexpected(Error::READ_ERROR);
    }

    // Ordenação dos identificadores para avaliação.
    std::sort(free_ids.begin(), free_ids.end());

    for (size_t i = 0; i < free_ids.size(); ++i){
        if (free_ids[i] >= next_id)
            return std::unexpected(Error::CORRUPTED_FILE);

        if (i > 0 && free_ids[i - 1] == free_ids[i])
            return std::unexpected(Error::CORRUPTED_FILE);
    }

    return {};
}


/*
 *  Validação do arquivo de índices
 *  Percorre os dicionários e valida mapas, ordenação dos limites e
 *  faixa dos identificadores. Não segue referências para 'pages.db'.
 */
std::expected<void, Error> verify_indexes(
    const std::filesystem::path& path
){
    Fd fd(::open(path.c_str(), O_RDONLY | O_CLOEXEC));

    if (!fd.ok())
        return std::unexpected(
            errno == ENOENT ? Error::FILE_NOT_FOUND : Error::READ_ERROR
        );

    // Validação do tamanho.
    const auto size_result = size_of(fd.get());

    if (!size_result)
        return std::unexpected(size_result.error());

    const uint64_t file_size = *size_result;

    if (file_size % Dictionary::DICTIONARY_SIZE != 0)
        return std::unexpected(Error::INVALID_FILE_SIZE);

    const uint64_t dictionary_count =
        file_size / Dictionary::DICTIONARY_SIZE;

    // Validação da quantidade de mapas.
    for (uint64_t index = 0; index < dictionary_count; ++index){

        const uint64_t offset = index * Dictionary::DICTIONARY_SIZE;

        uint16_t mapping_count = 0;

        if (!pread_all(
            fd.get(),
            reinterpret_cast<std::byte*>(&mapping_count),
            sizeof(mapping_count),
            offset
        )){
            return std::unexpected(Error::READ_ERROR);
        }

        // Região nula: dicionário inexistente.
        if (mapping_count == 0)
            continue;

        if (mapping_count > Dictionary::MAPPING_LIMIT)
            return std::unexpected(Error::CORRUPTED_FILE);

        const size_t bytes =
            Dictionary::MAPPING_COUNT_SIZE +
            static_cast<size_t>(mapping_count) * Dictionary::MAPPING_SIZE;

        std::vector<std::byte> buffer(bytes);

        if (!pread_all(fd.get(), buffer.data(), bytes, offset))
            return std::unexpected(Error::READ_ERROR);

        // Validação da ordenação dos intervalos.
        uint16_t previous_bound = 0;
        bool first = true;

        for (uint16_t i = 0; i < mapping_count; ++i){

            const size_t position =
                Dictionary::MAPPING_COUNT_SIZE +
                static_cast<size_t>(i) * Dictionary::MAPPING_SIZE;

            const uint16_t upper_bound =
                load_value<uint16_t>(buffer.data() + position);

            const uint64_t page_id = load_value<uint64_t>(
                buffer.data() + position + sizeof(uint16_t)
            );

            if (upper_bound >= (1u << Dictionary::MAPPING_BITS))
                return std::unexpected(Error::CORRUPTED_FILE);

            if (!first && upper_bound <= previous_bound)
                return std::unexpected(Error::CORRUPTED_FILE);

            if (page_id >= (1ULL << Page::PAGE_BITS))
                return std::unexpected(Error::CORRUPTED_FILE);

            previous_bound = upper_bound;
            first = false;
        }
    }

    return {};
}


/*
 *  Validação do arquivo de páginas
 *  Percorre 'pages.db' e valida cada página sem carregá-la no cache.
 */
std::expected<void, Error> verify_pages(
    const std::filesystem::path& path
){
    Fd fd(::open(path.c_str(), O_RDONLY | O_CLOEXEC));

    if (!fd.ok())
        return std::unexpected(
            errno == ENOENT ? Error::FILE_NOT_FOUND : Error::READ_ERROR
        );

    const auto size_result = size_of(fd.get());

    if (!size_result)
        return std::unexpected(size_result.error());

    const uint64_t file_size = *size_result;

    if (file_size % Page::PAGE_SIZE != 0)
        return std::unexpected(Error::INVALID_FILE_SIZE);

    const uint64_t page_count = file_size / Page::PAGE_SIZE;

    if (page_count > (1ULL << Page::PAGE_BITS))
        return std::unexpected(Error::INVALID_FILE_SIZE);

    for (uint64_t page_id = 0; page_id < page_count; ++page_id){

        Page::Buffer page{};

        const auto loaded = read_page(fd.get(), file_size, page_id, page);

        if (!loaded)
            return std::unexpected(loaded.error());

        // Região nula: página inexistente.
        if (!*loaded)
            continue;

        if (auto result = validate_page(page, page_id); !result)
            return result;
    }

    return {};
}

}

Verifier::Verifier(const std::filesystem::path& directory)
    : directory(directory){}


std::expected<void, Error> Verifier::run() const{

    if (auto result = verify_identifiers(
        directory / "identifiers.db"
    ); !result){
        return result;
    }

    if (auto result = verify_indexes(
        directory / "indexes.db"
    ); !result){
        return result;
    }

    if (auto result = verify_pages(
        directory / "pages.db"
    ); !result){
        return result;
    }

    return {};
}

}