#include <cstring>
#include "indexing.hpp"

/*
 *  Construtor
 *  Cria um dicionário.
 */
Dictionary::Dictionary(uint16_t block_id, uint64_t dict_id)
    : block_id(block_id),
      dict_id(dict_id){}


/*
 *  Construtor
 *  Reconstrói um dicionário a partir de sua imagem binária.
 */
Dictionary::Dictionary(uint16_t block_id,uint64_t dict_id,const Buffer& data)
    : buffer(data),
      block_id(block_id),
      dict_id(dict_id){}


/*
 * Acesso
 * Escalonamento da chave de um registro em relação aos blocos.
 *
 * - key: identificador de registro de 64 bits   (valores de 0 a 2^64 - 1).
 * - block_id: identificador de bloco de 16 bits (valores de 0 a 2^16 - 1).
 *
 * - Deslocamento: key >> (64 - 16) = key >> 48,
 *   particionando o espaço de chaves em faixas 
 *   contínuas de 2^48 chaves por bloco.
 *  
 * - Registros com chaves dentro do intervalo são 
 *   agrupados em blocos específicos.
 *
 *  [Bloco 0]: chaves de        0 ... 2^48 - 1
 *  [Bloco 1]: chaves de     2^48 ... (2*2^48 - 1)
 *      ...
 *  [Bloco K]: chaves de (K*2^48) ... ((K+1)*2^48 - 1)
 * 
 *  - Ex.: Uma chave de 2^48 + 2 é agrupada no Bloco 1,
 *         com chave relativa ao bloco igual a 2, pois
 *         (2^48 + 2) >> 48 = 2.
 */
uint16_t Dictionary::resolve_block_id(uint64_t key){
    return static_cast<uint16_t>(key >> (64 - BLOCK_BITS));
}


/*
 * Acesso
 * Escalonamento da chave de um registro em relação aos dicionários.
 *
 * - Deslocamento: key >> 13,
 *   particionando o espaço de chaves em faixas 
 *   contínuas de 2^13 chaves por dicionário.
 * 
 * - Máscara: (1ULL << 30) - 1,
 *   Cria uma máscara binária de 30 LSB.
 * 
 * - Extração:  (key >> 13) & ((1ULL << 30) - 1).
 *   Extrai os bits [13 ... 42] da chave.
 *
 *  [Dicionário 0]: chaves de        0 ... 2^13 - 1
 *  [Dicionário 1]: chaves de     2^30 ... (2*2^13 - 1)
 *       ...
 *  [Dicionário D]: chaves de (D*2^30) ... ((D+1)*2^13 - 1)
 * 
 *  - Ex.: Uma chave de 2^48 + 2 é agrupada no Dicionário 0,
 *         pois (2^48 + 2) >> 13 = 2^35; 2^35 & Máscara = 0. 
 */
uint64_t Dictionary::resolve_dict_id(uint64_t key){
    return (key >> MAPPING_BITS) & ((1ULL << DICTIONARY_BITS) - 1);
}

/*
 * Acesso
 * Escalonamento da chave de um registro em relação aos mapas.
 * 
 * - Máscara: (1ULL << 13) - 1,
 *   Cria uma máscara binária de 13 LSB.
 * 
 * - Extração: (key) & ((1ULL << 13) - 1).
 *   Extrai os bits [0 ... 12] significativos da chave.
 *
 *  [Mapa 0]: chaves de        0 ... 8191
 *  [Mapa 1]: chaves de     8192 ... 16383
 *     ...
 *  [Mapa M]: chaves de (M*8192) ... (M+1)*8192 - 1
 * 
 *  - Ex.: Uma chave de 2^48 + 2 é agrupada na posição no Mapa 2,
 *         pois (2^48 + 2) & Máscara = 2. 
 */
uint16_t Dictionary::relative_key(uint64_t key){
    return static_cast<uint16_t>(key & ((1ULL << MAPPING_BITS) - 1));
}


uint64_t Dictionary::composed_key(uint16_t block_id, uint64_t dict_id){
    return (static_cast<uint64_t>(block_id) << DICTIONARY_BITS) | dict_id;
}

uint64_t Dictionary::composed_key() const{
    return composed_key(block_id, dict_id);
}

uint16_t Dictionary::get_block_id() const{
    return block_id;
}

uint64_t Dictionary::get_dict_id() const{
    return dict_id;
}


uint64_t Dictionary::dict_offset(uint16_t block_id, uint64_t dict_id){

    const uint64_t global_id =
        (static_cast<uint64_t>(block_id)
        << Dictionary::DICTIONARY_BITS) | dict_id;

    return global_id * DICTIONARY_SIZE;
}


/* Resolver isso */
bool Dictionary::is_empty() const{
    for (uint16_t i = 0; i < MAPPING_LIMIT; ++i){
        if (is_occupied(i))
            return false;
    }
    return true;
}

/* Outra forma de testar*/
bool Dictionary::is_occupied(uint16_t position) const{
    if (position >= MAPPING_LIMIT)
        return false;

    Mapping mapping{};

    std::memcpy(
        &mapping,
        buffer.data() + mapping_offset(position),
        MAPPING_SIZE
    );

    return mapping.upper_bound != 0;
}


std::expected<Mapping, StorageError>
Dictionary::read_mapping(uint16_t position) const{
    if (position >= MAPPING_LIMIT || !is_occupied(position))
        return std::unexpected(StorageError::MAPPING_NOT_FOUND);

    Mapping mapping{};

    const std::byte* source = buffer.data() + mapping_offset(position);

    std::memcpy(&mapping.upper_bound, source, sizeof(mapping.upper_bound));
    std::memcpy(
        &mapping.page_id,
        source + sizeof(mapping.upper_bound),
        sizeof(mapping.page_id)
    );

    return mapping;
}


std::expected<void, StorageError>
Dictionary::write_mapping(uint16_t position, const Mapping& mapping){

    if (position >= MAPPING_LIMIT || is_occupied(position))
        return std::unexpected(StorageError::INVALID_MAPPING);

    std::byte* destination = buffer.data() + mapping_offset(position);

    std::memcpy(
        destination,
        &mapping.upper_bound,
        sizeof(mapping.upper_bound)
    );

    std::memcpy(
        destination + sizeof(mapping.upper_bound),
        &mapping.page_id,
        sizeof(mapping.page_id)
    );

    // Atualizar o controle de ocupação.

    return{};
}


std::expected<void, StorageError> 
Dictionary::insert_mapping(uint64_t key, uint64_t page_id){

}

std::expected<void, StorageError> 
Dictionary::remove_mapping(uint64_t key, uint64_t page_id){

}


bool Dictionary::update(uint16_t position, const Mapping& mapping){

    if (position >= MAPPING_LIMIT || !is_occupied(position))
        return false;

    std::memcpy(
        buffer.data() + mapping_offset(position),
        &mapping,
        MAPPING_SIZE
    );

    return true;
}


std::expected<void, StorageError> 
Dictionary::clear_mapping(uint16_t position){

    if (position >= MAPPING_LIMIT || !is_occupied(position))
        return std::unexpected(StorageError::INVALID_MAPPING);

    std::memset(
        buffer.data() + mapping_offset(position),
        0,
        MAPPING_SIZE
    );
    return{};
}


const Dictionary::Buffer& Dictionary::raw_data() const{
    return buffer;
}