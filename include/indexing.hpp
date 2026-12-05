#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include "errors.hpp"

/*
 * Mapa
 * Índice que mapeia a localização de um registro.
 *
 * - upper_bound: intervalo superior de chaves na página.
 * - page_id: página que o registro está alocado.
 * 
 * - O upper_bound permite que registros com intervalos de
 *   chave abaixo do limite sejam armazenados no mesmo local.
 * 
 */
struct Mapping{
    uint16_t upper_bound;
    uint64_t page_id;

    static constexpr uint16_t serialized_size(){
        return sizeof(uint16_t) + sizeof(uint64_t);
    }
};


/*
 * Dicionário
 * Representação lógica um conjunto de registros mapeados.
 *
 * - block_id: posição lógica do dicionário no arquivo de índices.
 * - dict_id: posição relativa do dicionário no arquivo de índices.
 * 
 * Layout:
 * [Bloco][Dicionários ...][Mapas...]
 * 
 * - O arquivo de índices em disco é segmentado em blocos lógicos, cada 
 *   bloco contém vários dicionários e, por sua vez, cada dicionário 
 *   comporta diversos mapas guardando ponteiros para páginas.
 * 
 */
class Dictionary{
public:
    // [Dados]: Tamanhos físicos das estruturas.
    static constexpr size_t DICTIONARY_SIZE = 80 * 1024;
    static constexpr size_t MAPPING_SIZE    = Mapping::serialized_size();
    static constexpr size_t MAPPING_LIMIT   = DICTIONARY_SIZE / MAPPING_SIZE;

    // [Dados]: Tamanho dos lógicos do Layout.
    static constexpr uint8_t BLOCK_BITS      = 16;
    static constexpr uint8_t DICTIONARY_BITS = 30;
    static constexpr uint8_t MAPPING_BITS    = 13;

    // [Metadados]: Resolução de identificadores relativos.
    static uint16_t resolve_block_id(uint64_t key);
    static uint64_t resolve_dict_id(uint64_t key);
    static uint16_t relative_key(uint64_t key);
    static constexpr uint64_t composed_key(uint16_t block_id, uint64_t dict_id);

    // [Dados]: Posição do dicionário no arquivo de índices.
    static uint64_t dict_offset(uint16_t block_id,uint64_t dict_id);

    using Buffer = std::array<std::byte, DICTIONARY_SIZE>;

private:
    // [Dados]: Imagem física do dicionário.
    Buffer buffer{};
    
    uint16_t block_id;
    uint64_t dict_id;

    static constexpr size_t mapping_offset(uint16_t position){
        return static_cast<size_t>(position) * MAPPING_SIZE;
    }

public:
    explicit Dictionary(uint16_t block_id, uint64_t dict_id);
    explicit Dictionary(uint16_t block_id, uint64_t dict_id, const Buffer& data);

    // [Acesso]: Leitura de metadados.
    uint64_t composed_key() const;
    uint16_t get_block_id() const;
    uint64_t get_dict_id() const;
    
    bool is_empty() const;
    bool is_occupied(uint16_t position) const;
    
    // [Mapas]: Operações internas no conteúdo da dicionário.
    std::expected<Mapping, StorageError> 
    read_mapping(uint16_t position) const;

    std::expected<void, StorageError> 
    write_mapping(uint16_t position, const Mapping& mapping);

    // [Interface]: Operações fornecidas ao motor.
    std::expected<void, StorageError> 
    remove_mapping(uint64_t key, uint64_t page_id);

    std::expected<void, StorageError> 
    insert_mapping(uint64_t key, uint64_t page_id);

    bool update(uint16_t position, const Mapping& mapping);
    std::expected<void, StorageError>
    clear_mapping(uint16_t position);

    const Buffer& raw_data() const;
};