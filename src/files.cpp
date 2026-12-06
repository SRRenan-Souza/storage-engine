#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <limits>
#include <system_error>

#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <linux/falloc.h>

#include "arch/files.hpp"

namespace Engine{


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
 * [Arquivos esparsos]:
 *
 * Os arquivos são acessados com pread/pwrite. Escrever além do fim
 * estende o arquivo automaticamente, deixando buracos (regiões não
 * escritas) que não ocupam espaço em disco e são lidos como zeros.
 * Uma região toda zerada significa "inexistente".
 *
 * Não é thread-safe: o chamador deve serializar o acesso.
 */

namespace{

class Fd{
public:
    explicit Fd(int fd) : fd_(fd){}
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    ~Fd(){ if (fd_ >= 0) ::close(fd_); }

    bool ok() const{ return fd_ >= 0; }
    int  get() const{ return fd_; }

private:
    int fd_;
};

bool pread_all(int fd, std::byte* buffer, size_t size, uint64_t offset){
    while (size > 0){
        const ssize_t n = ::pread(
            fd, buffer, size, static_cast<off_t>(offset)
        );

        if (n < 0){
            if (errno == EINTR)
                continue;
            return false;
        }

        if (n == 0)
            return false; // fim inesperado do arquivo

        buffer += n;
        size   -= static_cast<size_t>(n);
        offset += static_cast<uint64_t>(n);
    }

    return true;
}

bool pwrite_all(
    int fd, const std::byte* buffer, size_t size, uint64_t offset
){
    while (size > 0){
        const ssize_t n = ::pwrite(
            fd, buffer, size, static_cast<off_t>(offset)
        );

        if (n < 0){
            if (errno == EINTR)
                continue;
            return false;
        }

        if (n == 0)
            return false;

        buffer += n;
        size   -= static_cast<size_t>(n);
        offset += static_cast<uint64_t>(n);
    }

    return true;
}

bool is_all_zero(const std::byte* data, size_t size){
    return std::all_of(
        data, data + size,
        [](std::byte value){ return value == std::byte{0}; }
    );
}

/*
 * Lê uma região de tamanho fixo.
 *  - região além do fim do arquivo ou toda zerada -> missing
 *    (nunca escrita, ou liberada por hole punching);
 *  - região parcialmente dentro do arquivo -> CORRUPTED_FILE.
 */
std::expected<void, Error>
load_region(
    const std::filesystem::path& path,
    uint64_t offset,
    std::byte* buffer,
    size_t size,
    Error missing
){
    Fd fd(::open(path.c_str(), O_RDONLY | O_CLOEXEC));

    if (!fd.ok()){
        return std::unexpected(
            errno == ENOENT ? Error::FILE_NOT_FOUND : Error::READ_ERROR
        );
    }

    struct stat info{};

    if (::fstat(fd.get(), &info) == -1 || info.st_size < 0)
        return std::unexpected(Error::READ_ERROR);

    const uint64_t file_size = static_cast<uint64_t>(info.st_size);

    if (offset >= file_size)
        return std::unexpected(missing);

    if (size > file_size - offset)
        return std::unexpected(Error::CORRUPTED_FILE);

    if (!pread_all(fd.get(), buffer, size, offset))
        return std::unexpected(Error::READ_ERROR);

    if (is_all_zero(buffer, size))
        return std::unexpected(missing);

    return {};
}

/*
 * Fallback para sistemas de arquivos sem suporte a hole punching:
 * sobrescreve a região com zeros (semanticamente equivalente aqui,
 * já que região zerada é lida como inexistente).
 */
bool zero_region(int fd, uint64_t offset, uint64_t length){
    static const std::array<std::byte, 4096> zeros{};

    while (length > 0){
        const size_t chunk = static_cast<size_t>(
            std::min<uint64_t>(length, zeros.size())
        );

        if (!pwrite_all(fd, zeros.data(), chunk, offset))
            return false;

        offset += chunk;
        length -= chunk;
    }

    return true;
}

} // namespace


FileManager::FileManager(const std::filesystem::path& directory)
    : directory(directory),
      pages_file(directory / "pages.db"),
      indexes_file(directory / "indexes.db"){}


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

    std::memcpy(&page_id,       buffer.data() + Page::PAGE_ID_OFFSET,
                sizeof(page_id));
    std::memcpy(&free_end,      buffer.data() + Page::FREE_END_OFFSET,
                sizeof(free_end));
    std::memcpy(&fragmentation, buffer.data() + Page::FRAGMENTION_OFFSET,
                sizeof(fragmentation));
    std::memcpy(&slot_count,    buffer.data() + Page::SLOT_COUNT_OFFSET,
                sizeof(slot_count));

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


bool FileManager::valid_dict_header(const Dictionary::Buffer& buffer){

    uint16_t mapping_count;

    std::memcpy(&mapping_count, buffer.data(), sizeof(mapping_count));

    return mapping_count <= Dictionary::MAPPING_LIMIT;
}


// A região [offset, offset + size) deve caber em off_t (pread/pwrite).
bool FileManager::valid_offset(uint64_t offset, size_t size){

    constexpr uint64_t max =
        static_cast<uint64_t>(std::numeric_limits<off_t>::max());

    return offset <= max && size <= max - offset;
}


/*
 * Libera os blocos físicos de uma região do arquivo,
 * preservando seu tamanho lógico (a região vira um buraco).
 *
 * Regiões fora do tamanho lógico do arquivo não precisam
 * ser liberadas.
 */
std::expected<void, Error>
FileManager::release_region(
    const std::filesystem::path& path,
    uint64_t offset,
    size_t size
){
    if (size == 0)
        return {};

    if (!valid_offset(offset, size))
        return std::unexpected(Error::INVALID_FILE_SIZE);

    Fd fd(::open(path.c_str(), O_WRONLY | O_CLOEXEC));

    if (!fd.ok())
        return std::unexpected(
            errno == ENOENT ? Error::FILE_NOT_FOUND : Error::WRITE_ERROR
        );

    struct stat info{};

    if (::fstat(fd.get(), &info) == -1)
        return std::unexpected(Error::WRITE_ERROR);

    if (info.st_size < 0)
        return std::unexpected(Error::INVALID_FILE_SIZE);

    const uint64_t file_size = static_cast<uint64_t>(info.st_size);

    if (offset >= file_size)
        return {};

    // Limita ao tamanho lógico para nunca estender o arquivo.
    const uint64_t length = std::min<uint64_t>(size, file_size - offset);

    int result;

    do{
        result = ::fallocate(
            fd.get(),
            FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE,
            static_cast<off_t>(offset),
            static_cast<off_t>(length)
        );
    } while (result == -1 && errno == EINTR);

    if (result == 0)
        return {};

    if (errno == EOPNOTSUPP || errno == ENOSYS){
        if (!zero_region(fd.get(), offset, length))
            return std::unexpected(Error::WRITE_ERROR);

        return {};
    }

    return std::unexpected(Error::WRITE_ERROR);
}


/*
 * Escreve o buffer na posição indicada. Se a posição estiver além
 * do fim do arquivo, o kernel estende o arquivo deixando um buraco
 * esparso antes dela; não é necessário ftruncate.
 */
std::expected<void, Error>
FileManager::write_buffer(
    const std::filesystem::path& path,
    uint64_t offset,
    const std::byte* buffer,
    size_t size
) const{

    if (size == 0)
        return {};

    if (!valid_offset(offset, size))
        return std::unexpected(Error::WRITE_ERROR);

    Fd fd(::open(path.c_str(), O_WRONLY | O_CLOEXEC));

    if (!fd.ok())
        return std::unexpected(
            errno == ENOENT ? Error::FILE_NOT_FOUND : Error::WRITE_ERROR
        );

    if (!pwrite_all(fd.get(), buffer, size, offset))
        return std::unexpected(Error::WRITE_ERROR);

    return {};
}


std::expected<void, Error>
FileManager::initialize(){

    std::error_code ec;

    if (!directory.empty()){
        std::filesystem::create_directories(directory, ec);

        if (ec)
            return std::unexpected(Error::WRITE_ERROR);
    }

    // Cria os arquivos se necessário, sem alterar o conteúdo.
    for (const auto& path : {pages_file, indexes_file}){
        Fd fd(::open(path.c_str(), O_WRONLY | O_CREAT | O_CLOEXEC, 0644));

        if (!fd.ok())
            return std::unexpected(Error::WRITE_ERROR);
    }
    return {};
}


/*
 * Durabilidade: save_* apenas entrega os dados ao kernel.
 * sync() força a gravação em disco; chame em checkpoints/commit.
 */
std::expected<void, Error>
FileManager::sync(){

    for (const auto& path : {pages_file, indexes_file}){
        Fd fd(::open(path.c_str(), O_RDONLY | O_CLOEXEC));

        if (!fd.ok())
            return std::unexpected(
                errno == ENOENT ? Error::FILE_NOT_FOUND : Error::WRITE_ERROR
            );

        if (::fsync(fd.get()) == -1)
            return std::unexpected(Error::WRITE_ERROR);
    }

    return {};
}


std::expected<Page, Error>
FileManager::load_page(uint64_t page_id){

    if (!valid_page(page_id))
        return std::unexpected(Error::INVALID_FILE_SIZE);

    Page::Buffer buffer{};

    if (auto result = load_region(
        pages_file,
        Page::page_offset(page_id),
        buffer.data(),
        buffer.size(),
        Error::PAGE_NOT_FOUND
    ); !result){
        return std::unexpected(result.error());
    }

    if (!valid_page_header(buffer, page_id))
        return std::unexpected(Error::CORRUPTED_FILE);

    return Page(buffer);
}


std::expected<void, Error>
FileManager::save_page(const Page& page){

    const uint64_t page_id = page.get_page_id();

    if (!valid_page(page_id))
        return std::unexpected(Error::INVALID_FILE_SIZE);

    const auto& buffer = page.raw_data();

    if (!valid_page_header(buffer, page_id) ||
        page.get_slot_count() == 0)
        return std::unexpected(Error::INVALID_PAGE);

    return write_buffer(
        pages_file,
        Page::page_offset(page_id),
        buffer.data(),
        buffer.size()
    );
}


std::expected<Dictionary, Error>
FileManager::load_dict(uint16_t block_id, uint32_t dict_id){

    if (!valid_block(block_id) || !valid_dict(dict_id))
        return std::unexpected(Error::INVALID_FILE_SIZE);

    Dictionary::Buffer buffer{};

    if (auto result = load_region(
        indexes_file,
        Dictionary::dict_offset(block_id, dict_id),
        buffer.data(),
        buffer.size(),
        Error::DICTIONARY_NOT_FOUND
    ); !result){
        return std::unexpected(result.error());
    }

    if (!valid_dict_header(buffer))
        return std::unexpected(Error::CORRUPTED_FILE);

    // Os metadados são reconstruídos a partir da posição calculada.
    return Dictionary(block_id, dict_id, buffer);
}


std::expected<void, Error>
FileManager::save_dict(const Dictionary& dict){

    const uint16_t block_id = dict.get_block_id();
    const uint32_t dict_id  = dict.get_dict_id();

    if (!valid_block(block_id) || !valid_dict(dict_id))
        return std::unexpected(Error::INVALID_FILE_SIZE);

    const auto& buffer = dict.raw_data();

    if (!valid_dict_header(buffer) || dict.is_empty())
        return std::unexpected(Error::INVALID_DICTIONARY);

    return write_buffer(
        indexes_file,
        Dictionary::dict_offset(block_id, dict_id),
        buffer.data(),
        buffer.size()
    );
}


std::expected<void, Error>
FileManager::remove_page(uint64_t page_id){

    if (!valid_page(page_id))
        return std::unexpected(Error::INVALID_FILE_SIZE);

    return release_region(
        pages_file,
        Page::page_offset(page_id),
        Page::PAGE_SIZE
    );
}


std::expected<void, Error>
FileManager::remove_dict(uint16_t block_id, uint32_t dict_id){

    if (!valid_block(block_id) || !valid_dict(dict_id))
        return std::unexpected(Error::INVALID_FILE_SIZE);

    return release_region(
        indexes_file,
        Dictionary::dict_offset(block_id, dict_id),
        Dictionary::DICTIONARY_SIZE
    );
}

}