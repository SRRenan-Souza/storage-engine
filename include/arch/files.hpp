#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>

#include "meta/indexing.hpp"
#include "meta/pagination.hpp"
#include "error/failures.hpp"


/*
 * Gerenciador de Arquivos (FileManager)
 * Entidade que controla operações de leitura/escrita no disco.
 *
 * - Os buffers internos limita apenas a capacidade de RAM para 
 *   carregar páginas e dicionários do disco, não o consumo real 
 *   das estruturas do programa. 
 * 
 * - A memória opera em consonância com um gerenciador de arquivos,
 *   solicitando o carregamento, remoção ou persistência de dados.
 * 
 */

namespace Engine{

class FileManager{
public:
    // [Dados]: Restrições na quantidade blocos, páginas e dicionários em disco.
    static constexpr uint64_t BLOCK_LIMIT      = 1ULL << Dictionary::BLOCK_BITS;
    static constexpr uint64_t PAGE_LIMIT       = 1ULL << Page::PAGE_BITS;
    static constexpr uint64_t DICTIONARY_LIMIT = 1ULL << Dictionary::DICTIONARY_BITS;

private:
    // [Banco]: Diretório e arquivos para armazenagem dos dados.
    std::filesystem::path directory;
    std::filesystem::path pages_file;
    std::filesystem::path indexes_file;

    // [Segurança]: Validação dos dados carregados do disco.
    static bool valid_page(uint64_t page_id);
    static bool valid_block(uint16_t block_id);
    static bool valid_dict(uint32_t dict_id);
    static bool valid_offset(uint64_t offset, size_t size);

    static bool valid_page_header(const Page::Buffer& buffer, uint64_t expected_page_id);
    static bool valid_dict_header(const Dictionary::Buffer& buffer);

    std::expected<void, Error> ensure_file(
        const std::filesystem::path& path,
        uint64_t end_offset
    ) const;

    // [Dados]: Montagem da imagem física dos dados.
    std::expected<void, Error> read_buffer(
        const std::filesystem::path& path,
        uint64_t offset,
        std::byte* buffer,
        size_t size
    ) const;

    std::expected<void, Error> write_buffer(
        const std::filesystem::path& path,
        uint64_t offset,
        const std::byte* buffer,
        size_t size
    ) const;


public:
    explicit FileManager(const std::filesystem::path& directory);

    std::expected<void, Error> initialize();

    // [Acesso]: Leitura e escrita dos dados no disco.
    std::expected<Page, Error> load_page(uint64_t page_id);
    std::expected<void, Error> save_page(const Page& page);

    std::expected<Dictionary, Error> load_dict(uint16_t block_id, uint32_t dict_id);
    std::expected<void, Error> save_dict(const Dictionary& dict);

    // [Remoção]: Exclusão de dados do disco.
    std::expected<void, Error> remove_page(uint64_t page_id);
    std::expected<void, Error> remove_dict(uint16_t block_id, uint32_t dict_id);
};

}