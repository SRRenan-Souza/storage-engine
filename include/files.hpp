#pragma once
#include <filesystem>

#include "pagination.hpp"
#include "indexing.hpp"
#include "errors.hpp"

namespace {

// Lê um buffer físico completo.
template <size_t N>
std::expected<std::array<std::byte, N>, FileError>
read_buffer(const std::filesystem::path& path) {

    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);

    if (ec) {
        if (ec == std::errc::no_such_file_or_directory)
            return std::unexpected(FileError::FILE_NOT_FOUND);

        return std::unexpected(FileError::READ_ERROR);
    }

    if (size != N)
        return std::unexpected(FileError::INVALID_FILE_SIZE);

    std::ifstream file(path, std::ios::binary);

    if (!file.is_open())
        return std::unexpected(FileError::READ_ERROR);

    std::array<std::byte, N> buffer{};

    file.read(
        reinterpret_cast<char*>(buffer.data()),
        static_cast<std::streamsize>(N)
    );

    if (!file || file.gcount() != static_cast<std::streamsize>(N))
        return std::unexpected(FileError::READ_ERROR);

    return buffer;
}

template <size_t N>
std::expected<void, FileError>
write_buffer(const std::filesystem::path& path,
             const std::array<std::byte, N>& buffer) {

    std::ofstream file(
        path,
        std::ios::binary | std::ios::trunc
    );

    if (!file.is_open())
        return std::unexpected(FileError::WRITE_ERROR);

    file.write(
        reinterpret_cast<const char*>(buffer.data()),
        static_cast<std::streamsize>(N)
    );

    file.close();

    if (file.fail())
        return std::unexpected(FileError::WRITE_ERROR);

    return {};
}

}

class FileManager {
private:
    std::filesystem::path pages_directory;
    std::filesystem::path indexes_directory;
    std::filesystem::path serials_file;

    std::filesystem::path page_path(uint64_t page_id) const;
    std::filesystem::path index_path(uint16_t index_id) const;

public:
    explicit FileManager(const std::filesystem::path& directory);

    std::expected<void, FileError> initialize();

    std::expected<Page, FileError> load_page(uint64_t page_id);
    std::expected<Index, FileError> load_index(uint16_t index_id);
    std::expected<std::string, FileError> load_serial(const SerialPage& serial);

    std::expected<void, FileError> save_page(const Page& page);
    std::expected<void, FileError> save_index(const Index& index);
    std::expected<SerialPage, FileError> save_serial(uint64_t key, const std::string& value);
};