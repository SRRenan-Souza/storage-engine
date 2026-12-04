#include <fstream>
#include <cstring>
#include <system_error>

#include "files.hpp"

FileManager::FileManager(const std::filesystem::path& directory)
    : pages_directory(directory / "pages"),
      indexes_directory(directory / "indexes"),
      serials_file(directory / "serials") {}


std::filesystem::path
FileManager::page_path(uint64_t page_id) const {
    return pages_directory /
        (std::to_string(page_id) + ".page");
}


std::filesystem::path
FileManager::index_path(uint16_t index_id) const {
    return indexes_directory /
        (std::to_string(index_id) + ".index");
}


// Cria os diretórios necessários.
std::expected<void, FileError>
FileManager::initialize() {
    std::error_code ec;

    std::filesystem::create_directories(pages_directory, ec);

    if (ec)
        return std::unexpected(FileError::DIRECTORY_ERROR);

    std::filesystem::create_directories(indexes_directory, ec);

    if (ec)
        return std::unexpected(FileError::DIRECTORY_ERROR);

    return {};
}


// Carrega uma Page.
std::expected<Page, FileError>
FileManager::load_page(uint64_t page_id) {
    auto buffer = read_buffer<Page::PAGE_SIZE>(
        page_path(page_id)
    );

    if (!buffer)
        return std::unexpected(buffer.error());

    return Page(*buffer);
}


// Carrega um Index.
std::expected<Index, FileError>
FileManager::load_index(uint16_t index_id) {
    auto buffer = read_buffer<Index::INDEX_SIZE>(
        index_path(index_id)
    );

    if (!buffer)
        return std::unexpected(buffer.error());

    return Index(*buffer);
}


// Persiste uma Page.
std::expected<void, FileError>
FileManager::save_page(const Page& page) {
    return write_buffer(
        page_path(page.page_id()),
        page.raw_data()
    );
}


// Persiste um Index.
std::expected<void, FileError>
FileManager::save_index(const Index& index) {
    return write_buffer(
        index_path(index.index_id()),
        index.raw_data()
    );
}


std::expected<SerialPage, FileError>
FileManager::save_serial(
    uint64_t key,
    const std::string& value
) {
    constexpr uint64_t PAGE_SIZE = Page::PAGE_SIZE;

    if (value.empty())
        return std::unexpected(FileError::INVALID_FILE_SIZE);

    const uint64_t size = value.size();

    const uint64_t page_count =
        (size + PAGE_SIZE - 1) / PAGE_SIZE;

    if (page_count > std::numeric_limits<uint32_t>::max())
        return std::unexpected(FileError::WRITE_ERROR);

    std::error_code ec;

    const uint64_t file_size =
        std::filesystem::file_size(serials_file, ec);

    if (ec)
        return std::unexpected(FileError::READ_ERROR);

    if (file_size % PAGE_SIZE != 0)
        return std::unexpected(FileError::INVALID_FILE_SIZE);

    const uint64_t first_page = file_size / PAGE_SIZE;

    std::fstream file(
        serials_file,
        std::ios::binary | std::ios::in | std::ios::out
    );

    if (!file.is_open())
        return std::unexpected(FileError::WRITE_ERROR);

    std::array<std::byte, PAGE_SIZE> buffer{};

    uint64_t written = 0;

    for (uint64_t i = 0; i < page_count; ++i) {
        buffer.fill(std::byte{0});

        const uint64_t chunk_size =
            std::min(PAGE_SIZE, size - written);

        std::memcpy(
            buffer.data(),
            value.data() + written,
            chunk_size
        );

        file.seekp(
            static_cast<std::streamoff>(
                (first_page + i) * PAGE_SIZE
            )
        );

        file.write(
            reinterpret_cast<const char*>(buffer.data()),
            PAGE_SIZE
        );

        if (!file)
            return std::unexpected(FileError::WRITE_ERROR);

        written += chunk_size;
    }

    return SerialPage{
        key,
        first_page,
        size,
        static_cast<uint32_t>(page_count)
    };
}


std::expected<std::string, FileError>
FileManager::load_serial(const SerialPage& serial) {
    constexpr uint64_t PAGE_SIZE = Page::PAGE_SIZE;

    if (serial.page_count == 0 || serial.size == 0)
        return std::unexpected(FileError::INVALID_FILE_SIZE);

    const uint64_t required_pages =
        (serial.size + PAGE_SIZE - 1) / PAGE_SIZE;

    if (required_pages != serial.page_count)
        return std::unexpected(FileError::INVALID_FILE_SIZE);

    std::error_code ec;

    const uint64_t file_size =
        std::filesystem::file_size(serials_file, ec);

    if (ec)
        return std::unexpected(FileError::READ_ERROR);

    const uint64_t offset = serial.id * PAGE_SIZE;
    const uint64_t region_size =
        static_cast<uint64_t>(serial.page_count) * PAGE_SIZE;

    if (offset > file_size || region_size > file_size - offset)
        return std::unexpected(FileError::INVALID_FILE_SIZE);

    std::ifstream file(serials_file, std::ios::binary);

    if (!file.is_open())
        return std::unexpected(FileError::READ_ERROR);

    std::string value(serial.size, '\0');

    uint64_t read = 0;

    for (uint64_t i = 0; i < serial.page_count; ++i) {
        const uint64_t chunk_size =
            std::min(PAGE_SIZE, serial.size - read);

        file.seekg(
            static_cast<std::streamoff>(
                offset + i * PAGE_SIZE
            )
        );

        file.read(
            value.data() + read,
            static_cast<std::streamsize>(chunk_size)
        );

        if (!file)
            return std::unexpected(FileError::READ_ERROR);

        read += chunk_size;
    }

    return value;
}