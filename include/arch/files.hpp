#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>

#include "meta/indexing.hpp"
#include "meta/pagination.hpp"
#include "error/failures.hpp"



namespace Engine{

/*
 * Gerenciador de Arquivos (FileManager)
 * Entidade responsável pela abstração do acesso aos arquivos
 * persistentes do banco de dados.
 *
 * - Gerencia a criação, abertura, leitura, escrita e fechamento
 *   dos arquivos de páginas e dicionários utilizados pelo sistema.
 *
 * - Centraliza as operações de entrada e saída (I/O), permitindo
 *   que as demais estruturas manipulem dados sem lidar diretamente
 *   com os detalhes de acesso ao disco.
 *
 * - Garante a persistência das alterações realizadas em páginas
 *   e dicionários, fornecendo os mecanismos necessários para
 *   recuperar seus conteúdos posteriormente.
 * 
 */
class FileManager{
public:
    // Restrições na quantidade blocos, páginas e dicionários em disco.
    static constexpr uint64_t BLOCK_LIMIT      = 1ULL << Dictionary::BLOCK_BITS;
    static constexpr uint64_t PAGE_LIMIT       = 1ULL << Page::PAGE_BITS;
    static constexpr uint64_t DICTIONARY_LIMIT = 1ULL << Dictionary::DICTIONARY_BITS;

private:
    // Diretório e arquivos para armazenagem dos dados.
    std::filesystem::path directory;
    std::filesystem::path pages_file;
    std::filesystem::path indexes_file;

    // Validação dos dados carregados do disco.
    static bool valid_page(uint64_t page_id);
    static bool valid_block(uint16_t block_id);
    static bool valid_dict(uint32_t dict_id);
    static bool valid_offset(uint64_t offset, size_t size);

    // Validação dos cabeçalhos dos arquivos.
    static bool valid_page_header(const Page::Buffer& buffer, uint64_t expected_page_id);
    static bool valid_dict_header(const Dictionary::Buffer& buffer);

    // Montagem da imagem física dos dados.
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

    // Liberação de região esparsa.
    std::expected<void, Error>
    release_region(
        const std::filesystem::path& path,
        uint64_t offset,
        size_t size
    );

    std::expected<void, Error> sync();

public:
    explicit FileManager(const std::filesystem::path& directory);

    std::expected<void, Error> initialize();

    // Leitura e escrita dos dados no disco.
    std::expected<Page, Error> load_page(uint64_t page_id);
    std::expected<void, Error> save_page(const Page& page);
    std::expected<Dictionary, Error> load_dict(uint16_t block_id, uint32_t dict_id);
    std::expected<void, Error> save_dict(const Dictionary& dict);

    // Exclusão de dados do disco.
    std::expected<void, Error> remove_page(uint64_t page_id);
    std::expected<void, Error> remove_dict(uint16_t block_id, uint32_t dict_id);
};

}