#include <array>
#include <cstring>
#include <fstream>
#include <system_error>

#include "arch/files.hpp"

namespace Engine{

FileManager::FileManager(const std::filesystem::path& directory)
    : directory(directory),
      pages_file(directory / "pages.db"),
      indexes_file(directory / "indexes.db"){}


/* [Limitações]:
 *
 * Overhead do Header e Slots nas páginas restringe a
 * quantidade total de páginas no pior caso, quando
 * sua capacidade é consumida por um único registro.
 *
 * Páginas válidas     : 2^50 páginas de 8 KB.
 * Blocos válidos      : 2^16 blocos contendo 2^30 dicionários.
 * Dicionários válidos : 2^46 dicionários de 81.922 bytes (80KB + 2).
 *
 */

bool FileManager::valid_page(uint64_t page_id){
    return page_id < PAGE_LIMIT;
}

bool FileManager::valid_block(uint16_t block_id){
    return block_id < BLOCK_LIMIT;
}

bool FileManager::valid_dict(uint32_t dict_id){
    return dict_id < DICTIONARY_LIMIT;
}

bool FileManager::valid_page_header(
    const Page::Buffer& buffer,
    uint64_t expected_page_id
){
    uint64_t page_id;
    uint16_t free_end;
    uint16_t fragmentation;
    uint16_t slot_count;

    std::memcpy(
        &page_id,
        buffer.data() + Page::PAGE_ID_OFFSET,
        sizeof(page_id)
    );

    std::memcpy(
        &free_end,
        buffer.data() + Page::FREE_END_OFFSET,
        sizeof(free_end)
    );

    std::memcpy(
        &fragmentation,
        buffer.data() + Page::FRAGMENTION_OFFSET,
        sizeof(fragmentation)
    );

    std::memcpy(
        &slot_count,
        buffer.data() + Page::SLOT_COUNT_OFFSET,
        sizeof(slot_count)
    );

    const size_t max_slots =
        (Page::PAGE_SIZE - Page::HEADER_SIZE) / Page::SLOT_SIZE;

    const size_t slots_end =
        Page::HEADER_SIZE +
        static_cast<size_t>(slot_count) * Page::SLOT_SIZE;

    return
        page_id == expected_page_id &&
        slot_count <= max_slots &&
        free_end >= slots_end &&
        free_end <= Page::PAGE_SIZE &&
        fragmentation <= Page::PAGE_SIZE - free_end;
}


bool FileManager::valid_dict_header(
    const Dictionary::Buffer& buffer
){
    uint16_t mapping_count;

    std::memcpy(
        &mapping_count,
        buffer.data(),
        sizeof(mapping_count)
    );

    return mapping_count <= Dictionary::MAPPING_LIMIT;
}



bool FileManager::valid_offset(uint64_t offset, size_t size){
    return
        offset <= static_cast<uint64_t>(
            std::numeric_limits<std::streamoff>::max()
        ) &&
        size <= static_cast<size_t>(
            std::numeric_limits<std::streamsize>::max()
        ) &&
        static_cast<uintmax_t>(size) <=
            std::numeric_limits<uint64_t>::max() - offset;
}



std::expected<void, Error>
FileManager::ensure_file(
    const std::filesystem::path& path,
    uint64_t end_offset
) const{
    std::error_code ec;
    const auto current_size = std::filesystem::file_size(path, ec);

    if (ec){
        return std::unexpected(
            ec == std::errc::no_such_file_or_directory
                ? Error::FILE_NOT_FOUND
                : Error::WRITE_ERROR
        );
    }

    if (end_offset > current_size){
        std::filesystem::resize_file(path, end_offset, ec);

        if (ec){
            return std::unexpected(Error::WRITE_ERROR);
        }
    }

    return{};
}


std::expected<void, Error>
FileManager::read_buffer(
    const std::filesystem::path& path,
    uint64_t offset,
    std::byte* buffer,
    size_t size
) const{
    if (!valid_offset(offset, size)){
    return std::unexpected(Error::READ_ERROR);
    }

    std::ifstream file(path, std::ios::binary);

    if (!file.is_open()){
        return std::unexpected(Error::READ_ERROR);
    }

    file.seekg(static_cast<std::streamoff>(offset));

    if (!file){
        return std::unexpected(Error::READ_ERROR);
    }

    file.read(
        reinterpret_cast<char*>(buffer),
        static_cast<std::streamsize>(size)
    );

    if (!file || file.gcount() != static_cast<std::streamsize>(size)){
        return std::unexpected(Error::READ_ERROR);
    }

    return{};
}


std::expected<void, Error>
FileManager::write_buffer(
    const std::filesystem::path& path,
    uint64_t offset,
    const std::byte* buffer,
    size_t size
) const{
    if (size == 0){
        return{};
    }

    if (!valid_offset(offset, size)){
    return std::unexpected(Error::READ_ERROR);
    }

    const uint64_t end_offset = offset + size;
    if (auto result = ensure_file(path, end_offset); !result){
        return std::unexpected(result.error());
    }

    std::fstream file(
        path,
        std::ios::binary | std::ios::in | std::ios::out
    );

    if (!file.is_open()){
        return std::unexpected(Error::WRITE_ERROR);
    }

    file.seekp(static_cast<std::streamoff>(offset));

    if (!file){
        return std::unexpected(Error::WRITE_ERROR);
    }

    file.write(
        reinterpret_cast<const char*>(buffer),
        static_cast<std::streamsize>(size)
    );

    file.flush();

    if (!file){
        return std::unexpected(Error::WRITE_ERROR);
    }

    return{};
}


std::expected<void, Error>
FileManager::initialize(){
    std::error_code ec;

    if (!directory.empty()){
        std::filesystem::create_directories(directory, ec);

        if (ec){
            return std::unexpected(Error::WRITE_ERROR);
        }
    }

    for (const auto& path :{pages_file, indexes_file}){
        std::ofstream file(path, std::ios::binary | std::ios::app);

        if (!file.is_open()){
            return std::unexpected(Error::WRITE_ERROR);
        }
    }

    return{};
}

std::expected<Page, Error>
FileManager::load_page(uint64_t page_id){

    if (!valid_page(page_id)){
        return std::unexpected(Error::INVALID_FILE_SIZE);
    }

    Page::Buffer buffer{};
    const uint64_t offset = Page::page_offset(page_id);

    std::error_code ec;
    const uintmax_t file_size =
        std::filesystem::file_size(pages_file, ec);

    if (ec){
        return std::unexpected(
            ec == std::errc::no_such_file_or_directory
                ? Error::FILE_NOT_FOUND
                : Error::READ_ERROR
        );
    }

    // A região ainda não foi alocada.
    if (offset >= file_size){
        return std::unexpected(Error::PAGE_NOT_FOUND);
    }

    // Existe uma região parcial: arquivo truncado.
    if (buffer.size() > file_size - offset){
        return std::unexpected(Error::CORRUPTED_FILE);
    }

    if (auto result = read_buffer(
        pages_file, offset, buffer.data(), buffer.size()
    ); !result){
        return std::unexpected(result.error());
    }

    if (!valid_page_header(buffer, page_id)){
        return std::unexpected(Error::CORRUPTED_FILE);
    }

    return Page(buffer);
}

std::expected<void, Error>
FileManager::save_page(const Page& page){

    const uint64_t page_id = page.get_page_id();

    if (!valid_page(page_id)){
        return std::unexpected(Error::INVALID_FILE_SIZE);
    }

    const auto& buffer = page.raw_data();

    if (!valid_page_header(buffer, page_id) ||
        page.get_slot_count() == 0){
        return std::unexpected(Error::INVALID_PAGE);
    }

    const uint64_t offset = Page::page_offset(page_id);

    return write_buffer(
        pages_file, offset, buffer.data(), buffer.size()
    );
}

std::expected<Dictionary, Error>
FileManager::load_dict(uint16_t block_id, uint32_t dict_id){

    if (!valid_block(block_id) || !valid_dict(dict_id)){
        return std::unexpected(Error::INVALID_FILE_SIZE);
    }

    const uint64_t offset =
        Dictionary::dict_offset(block_id, dict_id);

    Dictionary::Buffer buffer{};

    std::error_code ec;
    const uintmax_t file_size =
        std::filesystem::file_size(indexes_file, ec);

    if (ec){
        return std::unexpected(
            ec == std::errc::no_such_file_or_directory
                ? Error::FILE_NOT_FOUND
                : Error::READ_ERROR
        );
    }

    // A região ainda não foi alocada.
    if (offset >= file_size){
        return std::unexpected(Error::DICTIONARY_NOT_FOUND);
    }

    // Existe uma região parcial: arquivo truncado.
    if (buffer.size() > file_size - offset){
        return std::unexpected(Error::CORRUPTED_FILE);
    }

    if (auto result = read_buffer(
        indexes_file, offset, buffer.data(), buffer.size()
    ); !result){
        return std::unexpected(result.error());
    }

    if (!valid_dict_header(buffer)){
        return std::unexpected(Error::CORRUPTED_FILE);
    }

    // Os metadados são reconstruídos a partir da posição calculada.
    return Dictionary(block_id, dict_id, buffer);
}

std::expected<void, Error>
FileManager::save_dict(const Dictionary& dict){

    const uint16_t block_id = dict.get_block_id();
    const uint32_t dict_id  = dict.get_dict_id();

    if (!valid_block(block_id) || !valid_dict(dict_id)){
        return std::unexpected(Error::INVALID_FILE_SIZE);
    }

    const auto& buffer = dict.raw_data();

    if (!valid_dict_header(buffer) || dict.is_empty()){
        return std::unexpected(Error::INVALID_DICTIONARY);
    }

    const uint64_t offset =
        Dictionary::dict_offset(block_id, dict_id);

    return write_buffer(
        indexes_file, offset, buffer.data(), buffer.size()
    );
}


std::expected<void, Error>
FileManager::remove_page(uint64_t page_id){

    if (!valid_page(page_id)){
        return std::unexpected(Error::INVALID_FILE_SIZE);
    }

    Page::Buffer empty{};

    return write_buffer(
        pages_file,
        Page::page_offset(page_id),
        empty.data(),
        empty.size()
    );
}

std::expected<void, Error>
FileManager::remove_dict(uint16_t block_id, uint32_t dict_id){

    if (!valid_block(block_id) || !valid_dict(dict_id)){
        return std::unexpected(Error::INVALID_FILE_SIZE);
    }

    Dictionary::Buffer empty{};

    return write_buffer(
        indexes_file,
        Dictionary::dict_offset(block_id, dict_id),
        empty.data(),
        empty.size()
    );
}

}