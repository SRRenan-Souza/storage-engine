#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <expected>
#include "errors.hpp"

/*  Compartimento
 *  Metadado que controla um registro armazenado na heap.
 *
 *  offset: posição inicial do registro na página.
 *  size: quantidade de bytes ocupados pelo registro.
 */
struct Slot {
    uint16_t offset;        
    uint16_t size;          

    static constexpr uint16_t serialized_size() {
        return 2 * sizeof(uint16_t);
    }
};


/*
 *  Registro
 *  Representação lógica de um registro.
 *
 *  key: identificador único do registro.
 *  value: conteúdo variável, armazenado como UTF-8.
 */
struct Record {
    uint64_t key;
    std::string value; 

    size_t size() const {
        return sizeof(key) + value.size();
    }
};


/*
 *  Cabeçalho
 *  Metadados que descrevem o estado físico da página.
 *
 *  page_id: identificador da página.
 *  free_end: início da região livre contígua, considerando o crescimento da heap.
 *  fragmention: espaço livre fragmentado pela página.
 *  slot_count: quantidade de Slots presentes na página.
 */
struct PageHeader {
    uint64_t page_id;
    uint16_t free_end;
    uint16_t fragmention;
    uint16_t slot_count;

    static constexpr uint16_t serialized_size() {
        return sizeof(uint64_t) + 3 * sizeof(uint16_t);
    }
};



/*
 *  Página
 *  Representação de uma página física de tamanho fixo.
 *
 *  Layout:
 *  [PageHeader][Slots ...][Espaço livre][Records ...]
 *
 *  Os compartimentos são mantidos ordenados por chave, enquanto os
 *  registros são armazenados desordenadamente na heap da página.
 */
class Page {
public:
    // Layout do cabeçalho.
    static constexpr size_t PAGE_ID_OFFSET = 0;
    static constexpr size_t FREE_END_OFFSET = 8;
    static constexpr size_t FRAGMENTION_OFFSET = 10;
    static constexpr size_t SLOT_COUNT_OFFSET = 12;

    // Tamanhos físicos.
    static constexpr uint16_t PAGE_SIZE = 8192;
    static constexpr uint16_t HEADER_SIZE = PageHeader::serialized_size();
    static constexpr uint16_t SLOT_SIZE = Slot::serialized_size();

    // Máximo de compartimentos.
    static constexpr uint16_t MAX_SLOTS =
        (PAGE_SIZE - HEADER_SIZE) / (SLOT_SIZE + sizeof(uint64_t));

private:
    // Imagem física da página.
    std::array<std::byte, PAGE_SIZE> buffer{};

    PageHeader read_header() const;
    void write_header(const PageHeader& header);

    Slot read_slot(uint16_t slot_id) const;
    void write_slot(uint16_t slot_id, const Slot& slot);

    uint64_t key_at(uint16_t slot_id) const;

    uint16_t allocate_record(const Record& record);
    uint16_t allocate_slot(const Record& record);

public:
    explicit Page(uint64_t page_id);
    explicit Page(const std::array<std::byte, PAGE_SIZE>& raw_data);

    uint64_t page_id() const;
    uint64_t min_key() const;
    uint64_t max_key() const;

    uint16_t available_space() const;
    uint16_t contiguous_space() const;

    std::expected<uint16_t, PageError> find(uint64_t key) const;
    std::expected<uint16_t, PageError> insert(const Record& record);
    bool read(uint16_t slot_id, Record& record) const;
    bool remove(uint16_t slot_id);

    void compact();

    // Acesso à imagem física para persistência.
    const std::array<std::byte, PAGE_SIZE>& raw_data() const {
        return buffer;
    }
};



/*
 *  SerialPage
 *  Descritor de uma cadeia de páginas físicas contíguas.
 *
 *  key: identificador único do registro.
 *  id: identificador da primeira página da cadeia.
 *  size: quantidade de bytes ocupados pelo registro.
 *  page_count: quantidade total de páginas na cadeia.
 *
 *  Não representa uma página física, apenas um descritor para
 *  registros que não cabem em uma única página.
 */
struct SerialPage {
    uint64_t key;
    uint64_t id;
    uint64_t size;
    uint32_t page_count;

    static constexpr uint16_t serialized_size() {
        return 3 * sizeof(uint64_t) + sizeof(uint32_t);
    }
};