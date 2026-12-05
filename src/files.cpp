
#include "files.hpp"

#include <fstream>
#include <system_error>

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
 * Trata-se de uma combinação de efeitos, envolvendo a
 * estrutura de páginas projetada e as limitações da arquitetura.
 *
 * Páginas válidas     : 2^50 páginas de 8 KB.
 * Blocos válidos      : 2^16 blocos contendo 2^30 dicionários.
 * Dicionários válidos : 2^46 dicionários de 80 KB.
 *
 */
bool FileManager::valid_page(uint64_t page_id){
    return page_id < PAGE_LIMIT;
}

bool FileManager::valid_block(uint16_t block_id){
    return block_id < BLOCK_LIMIT;
}

bool FileManager::valid_dict(uint64_t dict_id){
    return dict_id < DICTIONARY_LIMIT;
}


std::expected<void, StorageError>
FileManager::ensure_file(
    const std::filesystem::path& path,
    uint64_t end_offset
) const{
    std::error_code ec;
    const auto current_size = std::filesystem::file_size(path, ec);

    if (ec){
        return std::unexpected(
            ec == std::errc::no_such_file_or_directory
                ? StorageError::FILE_NOT_FOUND
                : StorageError::WRITE_ERROR
        );
    }

    if (end_offset > current_size){
        std::filesystem::resize_file(path, end_offset, ec);

        if (ec){
            return std::unexpected(StorageError::WRITE_ERROR);
        }
    }

    return{};
}


std::expected<void, StorageError>
FileManager::read_buffer(
    const std::filesystem::path& path,
    uint64_t offset,
    std::byte* buffer,
    size_t size
) const{
    std::ifstream file(path, std::ios::binary);

    if (!file.is_open()){
        return std::unexpected(StorageError::READ_ERROR);
    }

    file.seekg(static_cast<std::streamoff>(offset));

    if (!file){
        return std::unexpected(StorageError::READ_ERROR);
    }

    file.read(
        reinterpret_cast<char*>(buffer),
        static_cast<std::streamsize>(size)
    );

    if (!file || file.gcount() != static_cast<std::streamsize>(size)){
        return std::unexpected(StorageError::READ_ERROR);
    }

    return{};
}


std::expected<void, StorageError>
FileManager::write_buffer(
    const std::filesystem::path& path,
    uint64_t offset,
    const std::byte* buffer,
    size_t size
) const{
    if (size == 0){
        return{};
    }

    if (auto result = ensure_file(path, offset + size); !result){
        return std::unexpected(result.error());
    }

    std::fstream file(
        path,
        std::ios::binary | std::ios::in | std::ios::out
    );

    if (!file.is_open()){
        return std::unexpected(StorageError::WRITE_ERROR);
    }

    file.seekp(static_cast<std::streamoff>(offset));

    if (!file){
        return std::unexpected(StorageError::WRITE_ERROR);
    }

    file.write(
        reinterpret_cast<const char*>(buffer),
        static_cast<std::streamsize>(size)
    );

    file.flush();

    if (!file){
        return std::unexpected(StorageError::WRITE_ERROR);
    }

    return{};
}


std::expected<void, StorageError>
FileManager::initialize(){
    std::error_code ec;

    if (!directory.empty()){
        std::filesystem::create_directories(directory, ec);

        if (ec){
            return std::unexpected(StorageError::WRITE_ERROR);
        }
    }

    for (const auto& path :{pages_file, indexes_file}){
        std::ofstream file(path, std::ios::binary | std::ios::app);

        if (!file.is_open()){
            return std::unexpected(StorageError::WRITE_ERROR);
        }
    }

    return{};
}


    std::expected<Page, StorageError>
    FileManager::load_page(uint64_t page_id){
        
        if (!valid_page(page_id)){
            return std::unexpected(StorageError::INVALID_FILE_SIZE);
        }

        Page::Buffer buffer{};
        const uint64_t offset = Page::page_offset(page_id);

        if (auto result = read_buffer(
            pages_file, offset, buffer.data(), buffer.size()
        ); !result){
            return std::unexpected(result.error());
        }

        Page page(buffer);

        if (page.get_page_id() != page_id){
            return std::unexpected(StorageError::PAGE_NOT_FOUND);
        }

        return page;
    }


std::expected<void, StorageError>
FileManager::save_page(const Page& page){
    const uint64_t page_id = page.get_page_id();

    if (!valid_page(page_id)){
        return std::unexpected(StorageError::INVALID_FILE_SIZE);
    }

    const auto& buffer    = page.raw_data();
    const uint64_t offset = Page::page_offset(page_id);

    return write_buffer(
        pages_file, offset, buffer.data(), buffer.size()
    );
}


std::expected<Dictionary, StorageError>
FileManager::load_dict(uint16_t block_id, uint64_t dict_id){

    if (!valid_block(block_id) || !valid_dict(dict_id)){
        return std::unexpected(StorageError::INVALID_FILE_SIZE);
    }

    const uint64_t offset = Dictionary::dict_offset(block_id, dict_id);

    Dictionary::Buffer buffer{};

    if (auto result = read_buffer(
        indexes_file, offset, buffer.data(), buffer.size()
    ); !result){
        return std::unexpected(result.error());
    }

    Dictionary dict(block_id, dict_id, buffer);

    if (dict.get_block_id() != block_id ||
        dict.get_dict_id()  != dict_id){
        return std::unexpected(StorageError::MAPPING_NOT_FOUND);
    }

    return dict;
}

std::expected<void, StorageError>
FileManager::save_dict(const Dictionary& dict){
    const uint16_t block_id = dict.get_block_id();
    const uint64_t dict_id  = dict.get_dict_id();

    if (!valid_block(block_id) ||
        !valid_dict(dict_id)){
        return std::unexpected(StorageError::INVALID_FILE_SIZE);
    }

    const auto& buffer = dict.raw_data();
    const uint64_t offset = Dictionary::dict_offset(block_id, dict_id);

    return write_buffer(
        indexes_file, offset, buffer.data(), buffer.size()
    );
}


std::expected<void, StorageError>
FileManager::remove_page(uint64_t page_id){

    if (!valid_page(page_id)){
        return std::unexpected(StorageError::INVALID_FILE_SIZE);
    }

    Page::Buffer empty{};

    return write_buffer(
        pages_file,
        Page::page_offset(page_id),
        empty.data(),
        empty.size()
    );
}

std::expected<void, StorageError>
FileManager::remove_dict(uint16_t block_id, uint64_t dict_id){

    if (!valid_block(block_id) || !valid_dict(dict_id)){
        return std::unexpected(StorageError::INVALID_FILE_SIZE);
    }

    Dictionary::Buffer empty{};

    return write_buffer(
        indexes_file,
        Dictionary::dict_offset(block_id, dict_id),
        empty.data(),
        empty.size()
    );
}