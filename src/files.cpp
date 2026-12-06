
#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <system_error>

#include "arch/files.hpp"
#include "utils/sparce.hpp"

namespace Engine{

/* [Limitações]:
 *
 * Overhead do Header e Slots nas páginas restringe
 * a quantidade total de páginas no pior caso, quando
 * sua capacidade é consumida por um único registro.
 *
 * - Páginas válidas     : 2^51 páginas de 8 KB.
 * - Blocos válidos      : 2^16 blocos contendo 2^31 dicionários.
 * - Dicionários válidos : 2^47 dicionários de 81.922 bytes (80KB + 2).
 *
 * [Arquivos]:
 *
 * Os arquivos são acessados com 'pread/pwrite' para preservar
 * a esparsidade. Escritas ampliam o tamanho lógico sem exigir
 * alocação física contígua, otimizando o uso de disco.
 * Uma região com bytes nulos significa "inexistente".
 *
 */

FileManager::FileManager(const std::filesystem::path& directory)
    : directory(directory),
      pages_file(directory / "pages.db"),
      indexes_file(directory / "indexes.db"){}

/*
 * Inicialização
 * Configura o diretório base e os caminhos do banco de dados.
 * Arquivos de páginas 'pages.db' e dicionários 'indexes.db'.
 */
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
 * Validação de identificadores
 * Verifica se o identificador de página, bloco ou dicionário
 * está dentro do limite máximo permitido.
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



/*
 * Validação de cabeçalhos
 * Verifica a integridade estrutural do cabeçalho da página 
 * (identificador, slots, área livre e fragmentação) e do 
 * dicionário (limite de mapeamentos).
 * 
 */
bool FileManager::valid_page_header(
    const Page::Buffer& buffer,
    uint64_t expected_page_id
){
    uint64_t page_id;
    uint16_t free_end;
    uint16_t fragmentation;
    uint16_t slot_count;

    // Extração do cabeçalho da página.
    std::memcpy(&page_id,       buffer.data() + Page::PAGE_ID_OFFSET,
                sizeof(page_id));
    std::memcpy(&free_end,      buffer.data() + Page::FREE_END_OFFSET,
                sizeof(free_end));
    std::memcpy(&fragmentation, buffer.data() + Page::FRAGMENTION_OFFSET,
                sizeof(fragmentation));
    std::memcpy(&slot_count,    buffer.data() + Page::SLOT_COUNT_OFFSET,
                sizeof(slot_count));

    // Avaliação da capacidade máxima.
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

    // Extração do cabeçalho do dicionário.
    uint16_t mapping_count;

    // Avaliação da capacidade máxima.
    std::memcpy(&mapping_count, buffer.data(), sizeof(mapping_count));
    return mapping_count <= Dictionary::MAPPING_LIMIT;
}


/*
 * Validação do offset
 * Verifica se a região ['offset', 'offset' + 'size') é 
 * representável para o 'off_t' usado em pread/pwrite.
 * 
 */
bool FileManager::valid_offset(uint64_t offset, size_t size){
    constexpr uint64_t max =
        static_cast<uint64_t>(std::numeric_limits<off_t>::max());

    return offset <= max && size <= max - offset;
}



/*
 * Carregamento em Lote
 * Leitura de 'size' bytes a partir de 'offset', indicando uma região
 * for nula ou inalcançável. Também trata interrupções do sistema.
 * 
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

    // Gerenciamento de erros de leitura.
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
 * Liberação de região
 * Libera os blocos físicos de ['offset', 'offset' + 'size') dentro do 
 * tamanho lógico do arquivo via 'fallocate' e aplicando, como padrão,
 * o fallback quando não suportado pelo sistema.
 * 
 */
std::expected<void, Error>
FileManager::release_region(
    const std::filesystem::path& path,
    uint64_t offset,
    size_t size
){
    if (size == 0)
        return {};

    // Gerenciamento de erros.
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

    // Limitação do tamanho físico.
    const uint64_t length = std::min<uint64_t>(size, file_size - offset);

    // Desalocação dos bytes em uma região.
    int dealloc;
    do{
        dealloc = ::fallocate(
            fd.get(),
            FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE,
            static_cast<off_t>(offset),
            static_cast<off_t>(length)
        );
    } while (dealloc == -1 && errno == EINTR);

    if (dealloc == 0)
        return {};

    if (errno == EOPNOTSUPP || errno == ENOSYS){
        if (!zero_region(fd.get(), offset, length))
            return std::unexpected(Error::WRITE_ERROR);

        return {};
    }
    
    return std::unexpected(Error::WRITE_ERROR);
}


/*
 * Escrita binária
 * Escreve 'size' bytes de 'buffer' em 'offset' via pwrite_all, 
 * deixando buraco esparso automaticamente se 'offset' exceder 
 * o fim atual do arquivo.
 * 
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



/*
 * Sincronização em disco
 * Força o descarregamento de 'pages.db' e 'indexes.db' para o 
 * armazenamento via fsync, garantindo durabilidade dos dados.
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


/*
 * Carregamento de página
 * Valida 'page_id', lê a região correspondente em 'pages.db', 
 * verifica o cabeçalho da página e uma página carregada.
 * 
 */
std::expected<Page, Error>
FileManager::load_page(uint64_t page_id){

    if (!valid_page(page_id))
        return std::unexpected(Error::INVALID_FILE_SIZE);

    Page::Buffer buffer{};

    // Carregamento da página.
    if (auto r = load_region(
        pages_file,
        Page::page_offset(page_id),
        buffer.data(),
        buffer.size(),
        Error::PAGE_NOT_FOUND
    ); !r){
        return std::unexpected(r.error());
    }

    if (!valid_page_header(buffer, page_id))
        return std::unexpected(Error::CORRUPTED_FILE);

    return Page(buffer);
}


/*
 * Salvamento de página
 * Valida 'page_id', o cabeçalho e a presença de slots em 'page',
 * e grava os dados brutos na posição correspondente de 'pages.db'.
 * 
 */
std::expected<void, Error>
FileManager::save_page(const Page& page){

    const uint64_t page_id = page.get_page_id();

    if (!valid_page(page_id))
        return std::unexpected(Error::INVALID_FILE_SIZE);

    const auto& buffer = page.raw_data();

    if (!valid_page_header(buffer, page_id) ||
        page.get_slot_count() == 0)
        return std::unexpected(Error::INVALID_PAGE);

    // Salvamento da página.
    return write_buffer(
        pages_file,
        Page::page_offset(page_id),
        buffer.data(),
        buffer.size()
    );
}



/*
 * Carregamento de dicionário
 * Valida 'block_id' e 'dict_id', lê a região correspondente em 
 * 'indexes.db', verifica o cabeçalho e reconstrói um dicionário.
 * 
 */
std::expected<Dictionary, Error>
FileManager::load_dict(uint16_t block_id, uint32_t dict_id){

    if (!valid_block(block_id) || !valid_dict(dict_id))
        return std::unexpected(Error::INVALID_FILE_SIZE);

    Dictionary::Buffer buffer{};

    // Carregamento do dicionário.
    if (auto r = load_region(
        indexes_file,
        Dictionary::dict_offset(block_id, dict_id),
        buffer.data(),
        buffer.size(),
        Error::DICTIONARY_NOT_FOUND
    ); !r){
        return std::unexpected(r.error());
    }

    if (!valid_dict_header(buffer))
        return std::unexpected(Error::CORRUPTED_FILE);

    return Dictionary(block_id, dict_id, buffer);
}


/*
 * Salvamento de dicionário
 * Valida 'block_id', 'dict_id', o cabeçalho e se 'dict' não está vazio,
 * gravando os dados bruots na posição correspondente de 'indexes.db'.
 * 
 */
std::expected<void, Error>
FileManager::save_dict(const Dictionary& dict){

    const uint16_t block_id = dict.get_block_id();
    const uint32_t dict_id  = dict.get_dict_id();

    if (!valid_block(block_id) || !valid_dict(dict_id))
        return std::unexpected(Error::INVALID_FILE_SIZE);

    const auto& buffer = dict.raw_data();

    if (!valid_dict_header(buffer) || dict.is_empty())
        return std::unexpected(Error::INVALID_DICTIONARY);

    // Salvamento do dicionário.
    return write_buffer(
        indexes_file,
        Dictionary::dict_offset(block_id, dict_id),
        buffer.data(),
        buffer.size()
    );
}


/*
 * Remoção de página
 * Valida 'page_id' e libera a região física correspondente 
 * em 'pages.db' mantendo o tamanho lógico do arquivo.
 */
std::expected<void, Error>
FileManager::remove_page(uint64_t page_id){

    if (!valid_page(page_id))
        return std::unexpected(Error::INVALID_FILE_SIZE);

    // Liberação dos dados.
    return release_region(
        pages_file,
        Page::page_offset(page_id),
        Page::PAGE_SIZE
    );
}


/*
 * Remoção de dicionário
 * Valida 'block_id' e 'dict_id' e libera a região física 
 * correspondente em 'indexes.db' mantendo o tamanho lógico
 * do arquivo.
 * 
 */
std::expected<void, Error>
FileManager::remove_dict(uint16_t block_id, uint32_t dict_id){

    if (!valid_block(block_id) || !valid_dict(dict_id))
        return std::unexpected(Error::INVALID_FILE_SIZE);

    // Liberação dos dados.
    return release_region(
        indexes_file,
        Dictionary::dict_offset(block_id, dict_id),
        Dictionary::DICTIONARY_SIZE
    );
}

}