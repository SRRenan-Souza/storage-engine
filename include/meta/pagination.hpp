#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <utility>

#include "error/failures.hpp"

namespace Engine{

/*
 * Compartimento (Slot)
 * Metadado que controla um registro armazenado na heap.
 *
 * - offset: posição inicial do registro na página.
 * - size: quantidade de bytes ocupados pelo registro.
 */
struct Slot{
    uint16_t offset;
    uint16_t size;

    static constexpr uint16_t serialized_size(){
        return 2 * sizeof(uint16_t);
    }
};


/*
 * Registro (Record)
 * Representação lógica de um registro.
 *
 * - key: identificador único do registro.
 * - value: conteúdo variável, armazenado como UTF-8.
 * 
 */
struct Record{
    uint64_t key;
    std::string value;

    size_t size() const{
        return sizeof(key) + value.size();
    }
};


/*
 * Cabeçalho (PageHeader)
 * Metadados que descrevem o estado físico da página.
 *
 * - page_id: identificador da página.
 * - free_end: menor offset ocupado pela heap (fim do espaço livre contíguo).
 * - fragmentation: bytes de registros removidos ainda presentes na heap.
 * - slot_count: quantidade de Slots presentes na página.
 * 
 */
struct PageHeader{
    uint64_t page_id;
    uint16_t free_end;
    uint16_t fragmentation;
    uint16_t slot_count;

    static constexpr uint16_t serialized_size(){
        return sizeof(uint64_t) + 3 * sizeof(uint16_t);
    }
};


/*
 * Página (Page)
 * Representação lógica de uma página de tamanho fixo.
 *
 * Layout:
 * [PageHeader][Slots ...][Espaço livre][... Records]
 *
 * - Os Slots crescem para cima, logo após o cabeçalho, 
 *   e são mantidos ordenados por chave. 
 * 
 * - Os registros crescem para baixo, a partir do
 *   fim da página, formando uma heap interna.
 * 
 */
class Page{
public:
    // [Dados]: Deslocamentos dos cabeçalhos.
    static constexpr size_t PAGE_ID_OFFSET     = 0;
    static constexpr size_t FREE_END_OFFSET    = 8;
    static constexpr size_t FRAGMENTION_OFFSET = 10;
    static constexpr size_t SLOT_COUNT_OFFSET  = 12;

    // [Dados]: Tamanhos físicos das estruturas.
    static constexpr uint16_t PAGE_SIZE   = 8192;
    static constexpr uint8_t PAGE_BITS    = 50;
    static constexpr uint16_t HEADER_SIZE = PageHeader::serialized_size();
    static constexpr uint16_t SLOT_SIZE   = Slot::serialized_size();


    static uint64_t page_offset(uint64_t page_id);

    using Buffer = std::array<std::byte, PAGE_SIZE>;
    using Split = std::pair<Page, Page>;
    
private:
    // [Dados]: Imagem física da página.
    Buffer buffer{};

    // [Acesso]: Manipulação do cabeçalho.
    PageHeader read_header() const;
    void write_header(const PageHeader& header);

    // [Acesso]: Manipulação dos compartimentos.
    Slot read_slot(uint16_t slot_id) const;
    void write_slot(uint16_t slot_id, const Slot& slot);

    uint64_t get_key(uint16_t slot_id) const;

    // [Registros]: Operações internas no conteúdo da página.
    std::expected<uint16_t, Error>
    find_record(uint64_t key) const;

    std::expected<Record, Error>
    read_record(uint16_t slot_id) const;

    std::expected<void, Error>
    remove_slot(uint16_t slot_id);

    // [Alocação]: Materialização física do conteúdo da página.
    void allocate_slot(const Record& record);

public:
    explicit Page(uint64_t page_id);
    explicit Page(const Buffer& data);

    // [Acesso]: Leitura de metadados.
    bool is_empty() const;
    uint64_t get_page_id() const;
    uint16_t get_slot_count() const;
    void set_page_id(uint64_t page_id);

    uint64_t min_key() const;
    uint64_t max_key() const;

    // [Controle]: Espaço disponível na página.
    uint16_t available_space() const;
    uint16_t contiguous_space() const;

    // [Interface]: Operações fornecidas ao motor.
    std::expected<Record, Error>
    get_record(uint64_t key) const;

    std::expected<void, Error>
    insert_record(const Record& record);

    std::expected<void, Error>
    remove_record(uint64_t key);

    std::expected<Split, Error> split(const Record& record) const;

    // [Limpeza]: Desfragmentação interna da página.
    void compact();

    const Buffer& raw_data() const;
};

}