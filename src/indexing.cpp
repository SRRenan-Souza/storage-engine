#include <cstring>

#include "meta/indexing.hpp"

namespace Engine{

/*
 *  Construtor
 *  Cria um dicionário.
 */
Dictionary::Dictionary(uint16_t block_id, uint32_t dict_id)
    : block_id(block_id),
      dict_id(dict_id){}


/*
 *  Construtor
 *  Reconstrói um dicionário a partir de sua imagem binária.
 */
Dictionary::Dictionary(uint16_t block_id,uint32_t dict_id,const Buffer& data)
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
uint32_t Dictionary::resolve_dict_id(uint64_t key){
    return static_cast<uint32_t>
    (key >> MAPPING_BITS) & ((1ULL << DICTIONARY_BITS) - 1);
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


uint64_t Dictionary::composed_key(uint16_t block_id, uint32_t dict_id){
    return (static_cast<uint64_t>(block_id) << DICTIONARY_BITS) | dict_id;
}

uint64_t Dictionary::composed_key() const{
    return composed_key(block_id, dict_id);
}

uint16_t Dictionary::get_block_id() const{
    return block_id;
}

uint32_t Dictionary::get_dict_id() const{
    return dict_id;
}


/*
 * Acesso
 * Recupera a quantidade de mappings ocupados.
 */
uint16_t Dictionary::get_mapping_count() const{
    uint16_t count;

    std::memcpy(
        &count,
        buffer.data(),
        MAPPING_COUNT_SIZE
    );

    return count;
}


/*
 * Acesso
 * Incrementa a quantidade de mappings ocupados.
 */
bool Dictionary::increment_mapping_count(){
    uint16_t count = get_mapping_count();

    if (count >= MAPPING_LIMIT){
        return false;
    }

    ++count;

    std::memcpy(
        buffer.data(),
        &count,
        MAPPING_COUNT_SIZE
    );

    return true;
}


/*
 * Acesso
 * Decrementa a quantidade de mappings ocupados.
 */
bool Dictionary::decrement_mapping_count(){
    uint16_t count = get_mapping_count();

    if (count == 0){
        return false;
    }

    --count;

    std::memcpy(
        buffer.data(),
        &count,
        MAPPING_COUNT_SIZE
    );

    return true;
}


uint64_t Dictionary::dict_offset(uint16_t block_id, uint32_t dict_id){

    const uint64_t global_id =
        (static_cast<uint64_t>(block_id)
        << Dictionary::DICTIONARY_BITS) | dict_id;

    return global_id * DICTIONARY_SIZE;
}


bool Dictionary::is_empty() const{
    return get_mapping_count() == 0;
}


bool Dictionary::is_occupied(uint16_t position) const{
    if (position >= MAPPING_LIMIT)
        return false;

    if (position == 0)
        return get_mapping_count() > 0;

    const std::byte* mapping =
        buffer.data() + mapping_offset(position);

    uint64_t page_id;
    uint16_t upper_bound;

    std::memcpy(&upper_bound, mapping, sizeof(upper_bound));
    std::memcpy(&page_id, mapping + sizeof(upper_bound), sizeof(page_id));

    return (upper_bound | page_id) != 0;
}


std::expected<Mapping, Error>
Dictionary::read_mapping(uint16_t position) const{
    if (position >= MAPPING_LIMIT || !is_occupied(position))
        return std::unexpected(Error::MAPPING_NOT_FOUND);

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


std::expected<void, Error>
Dictionary::write_mapping(uint16_t position, const Mapping& mapping){

    if (position >= MAPPING_LIMIT || is_occupied(position))
        return std::unexpected(Error::INVALID_MAPPING);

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

    if (!increment_mapping_count())
        return std::unexpected(Error::INVALID_MAPPING);

    return{};
}



std::expected<void, Error>
Dictionary::insert_mapping(uint64_t key, uint64_t page_id){

    const uint16_t upper_bound = relative_key(key);
    const uint16_t count       = get_mapping_count();

    // Localiza a posição de inserção.
    uint16_t position = 0;

    while(position < count){

        auto result = read_mapping(position);
        if(!result)
            return std::unexpected(result.error());

        const Mapping& current = *result;

        // Mapping já existente: atualiza a página.
        if(current.upper_bound == upper_bound){
            Mapping mapping{upper_bound, page_id};

            if(!update(position, mapping))
                return std::unexpected(Error::INVALID_MAPPING);
            return {};
        }

        // Encontrou o primeiro limite superior maior.
        if(current.upper_bound > upper_bound)
            break;

        ++position;
    }

    // Verifica a capacidade do dicionário.
    if(count >= MAPPING_LIMIT)
        return std::unexpected(Error::INVALID_MAPPING);

    // Atualiza a quantidade antes de modificar os mappings.
    if(!increment_mapping_count())
        return std::unexpected(Error::INVALID_MAPPING);

    // Desloca os mappings posteriores para abrir espaço.
    for(uint16_t i = count; i > position; --i){
        std::memcpy(
            buffer.data() + mapping_offset(i),
            buffer.data() + mapping_offset(i - 1),
            MAPPING_SIZE
        );
    }

    // Escreve o novo mapping.
    Mapping mapping{upper_bound, page_id};

    std::memcpy(
        buffer.data() + mapping_offset(position),
        &mapping.upper_bound,
        sizeof(mapping.upper_bound)
    );

    std::memcpy(
        buffer.data() + mapping_offset(position) + sizeof(mapping.upper_bound),
        &mapping.page_id,
        sizeof(mapping.page_id)
    );
    return {};
}


std::expected<void, Error>
Dictionary::remove_mapping(uint64_t key, uint64_t page_id){

    const uint16_t upper_bound = relative_key(key);
    const uint16_t count       = get_mapping_count();

    // Localiza o mapping.
    uint16_t position = 0;

    while(position < count){

        auto result = read_mapping(position);
        if(!result)
            return std::unexpected(result.error());

        const Mapping& current = *result;

        if(current.upper_bound == upper_bound){

            // Confirma se o mapping pertence à página informada.
            if(current.page_id != page_id)
                return std::unexpected(Error::INVALID_MAPPING);

            break;
        }

        if(current.upper_bound > upper_bound)
            return std::unexpected(Error::MAPPING_NOT_FOUND);

        ++position;
    }

    if(position == count)
        return std::unexpected(Error::MAPPING_NOT_FOUND);

    // Atualiza a quantidade.
    if(!decrement_mapping_count())
        return std::unexpected(Error::INVALID_MAPPING);

    // Desloca os mappings seguintes para preencher a posição.
    for(uint16_t i = position; i < count - 1; ++i){
        std::memcpy(
            buffer.data() + mapping_offset(i),
            buffer.data() + mapping_offset(i + 1),
            MAPPING_SIZE
        );
    }

    // Limpa a última posição, que ficou desocupada.
    std::memset(
        buffer.data() + mapping_offset(count - 1),
        0,
        MAPPING_SIZE
    );

    return {};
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


std::expected<void, Error> 
Dictionary::clear_mapping(uint16_t position){

    if (position >= MAPPING_LIMIT || !is_occupied(position))
        return std::unexpected(Error::INVALID_MAPPING);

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

}