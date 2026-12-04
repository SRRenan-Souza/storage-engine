#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>

#include "errors.hpp"


/*
 *  Dicionário
 *  Representação de uma associação entre o limite superior de um
 *  intervalo de chaves e a página responsável por armazená-lo.
 * 
 *  upper_bound: limite superior do intervalo de chaves.
 *  page_id: identificador único da página.
 *
 */
struct Dictionary {
    uint64_t upper_bound;
    uint64_t page_id;

    static constexpr size_t serialized_size() {
        return sizeof(uint64_t) + sizeof(uint64_t);
    }
};


/*
 *  Cabeçalho
 *  Armazena os metadados necessários para identificar um
 *  índice e determinar quantas entradas estão armazenadas.
 */
struct IndexHeader {
    uint16_t index_id;
    uint16_t entry_count;

    static constexpr size_t serialized_size() {
        return sizeof(uint16_t) + sizeof(uint16_t);
    }
};


/*
 *  Índice
 *  Representa uma estrutura de indexação composta por um
 *  cabeçalho e um dicionário de entradas ordenadas.
 *
 *  Cada entrada associa o limite superior de um subintervalo ao
 *  identificador da página responsável por armazenar suas chaves.
 *
 *  Os subintervalos são mantidos em ordem crescente de limite superior,
 *  permitindo localizar a página correspondente por busca binária.
 *
 *  Layout:
 *  [IndexHeader][Dictionary...][Espaço livre]
 */
class Index {
public:
    // Layout do cabeçalho.
    static constexpr size_t INDEX_SIZE = 8192;
    static constexpr size_t INDEX_ID_OFFSET    = 0;
    static constexpr size_t ENTRY_COUNT_OFFSET = 2;

    // Tamanhos físicos.
    static constexpr size_t HEADER_SIZE     = IndexHeader::serialized_size();
    static constexpr size_t DICTIONARY_SIZE = Dictionary::serialized_size();

    // Máximo de entradas de dicionário.
    static constexpr size_t MAX_ENTRIES =
        (INDEX_SIZE - HEADER_SIZE) / DICTIONARY_SIZE;

private:
    std::array<std::byte, INDEX_SIZE> buffer{};

    IndexHeader read_header() const;
    void write_header(const IndexHeader& header);

    Dictionary read_entry(uint16_t entry_id) const;
    void write_entry(uint16_t entry_id, const Dictionary& entry);

    uint64_t upper_bound_at(uint16_t entry_id) const;

public:
    explicit Index(uint16_t index_id);
    explicit Index(const std::array<std::byte, INDEX_SIZE>& raw_data);

    uint16_t index_id() const;
    uint16_t entry_count() const;

    std::expected<uint64_t, IndexError> find(uint64_t key) const;
    std::expected<void, IndexError> insert(const Dictionary& entry);

    bool remove(uint64_t upper_bound);
    bool update(const Dictionary& entry);

    const std::array<std::byte, INDEX_SIZE>& raw_data() const {
        return buffer;
    }
};
