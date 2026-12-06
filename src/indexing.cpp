#include <cstring>

#include "meta/indexing.hpp"

namespace Engine{


Dictionary::Dictionary(uint16_t block_id, uint32_t dict_id)
    : block_id(block_id),
      dict_id(dict_id){}


Dictionary::Dictionary(uint16_t block_id,uint32_t dict_id,const Buffer& data)
    : buffer(data),
      block_id(block_id),
      dict_id(dict_id){}


/*
 * Resolução de identificadores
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
 * Resolução de identificadores
 * Escalonamento da chave de um registro em relação aos dicionários.
 *
 * - Deslocamento: key >> 13,
 *   particionando o espaço de chaves em faixas 
 *   contínuas de 2^13 chaves por dicionário.
 * 
 * - Máscara: (1ULL << 31) - 1,
 *   Cria uma máscara binária de 31 LSB.
 * 
 * - Extração:  (key >> 13) & ((1ULL << 31) - 1).
 *   Extrai os bits [13 ... 43] da chave.
 *
 *  [Dicionário 0]: chaves de        0 ... 2^13 - 1
 *  [Dicionário 1]: chaves de     2^31 ... (2*2^13 - 1)
 *       ...
 *  [Dicionário D]: chaves de (D*2^31) ... ((D+1)*2^13 - 1)
 * 
 *  - Ex.: Uma chave de 2^48 + 2 é agrupada no Dicionário 0,
 *         pois (2^48 + 2) >> 13 = 2^35; 2^35 & Máscara = 0. 
 */
uint32_t Dictionary::resolve_dict_id(uint64_t key){
    return static_cast<uint32_t>
    (key >> MAPPING_BITS) & ((1ULL << DICTIONARY_BITS) - 1);
}

/*
 * Resolução de identificadores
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



/*
 * Composição de chaves
 * Gera uma chave composta para localização 
 * de páginas e dicionários na memória.
 *
 * [Layout]:
 * [block_id][dict_id][key]
 * 
 */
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
void Dictionary::increment_mapping_count(){
    uint16_t count = get_mapping_count();

    if (count < MAPPING_LIMIT){

        ++count;

        std::memcpy(
            buffer.data(),
            &count,
            MAPPING_COUNT_SIZE
        );
    }
}


/*
 * Acesso
 * Decrementa a quantidade de mappings ocupados.
 */
void Dictionary::decrement_mapping_count(){
    uint16_t count = get_mapping_count();

    if (count > 0){

        --count;

        std::memcpy(
            buffer.data(),
            &count,
            MAPPING_COUNT_SIZE
        );
    }
}


/*
 * Deslocamento
 * Computa o deslocamento para localização de um dicionário.
 */
uint64_t Dictionary::dict_offset(uint16_t block_id, uint32_t dict_id){

    const uint64_t global_id =
        (static_cast<uint64_t>(block_id)
        << Dictionary::DICTIONARY_BITS) | dict_id;

    return global_id * DICTIONARY_SIZE;
}

bool Dictionary::is_empty() const{
    return get_mapping_count() == 0;
}


/*
 * Ocupação do dicionário
 * Os mapas ocupam as primeiras 'count' posições, em ordem crescente
 * de limite. A ocupação vem do contador, e não do conteúdo da posição.
 * 
 */
bool Dictionary::is_occupied(uint16_t position) const{
    return position < get_mapping_count();
}


/*
 * Leitura de mapas
 * Os mapas ocupam as primeiras 'count' posições, em ordem crescente
 * de limite. A ocupação vem do contador, e não do conteúdo da posição.
 * 
 */
std::expected<Mapping, Error>
Dictionary::read_mapping(uint16_t position) const{

    if (!is_occupied(position))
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


/*
 * Escrita de mapas
 * Serializa 'mapping.upper_bound' e 'mapping.page_id' no
 * buffer do dicionário a partir da posição informada.
 * 
 */
std::expected<void, Error>
Dictionary::write_mapping(uint16_t position, const Mapping& mapping){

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

    return {};
}



/*
 * Inserção de mapa
 * Insere um mapa mantendo os limites em ordem crescente.
 *
 * O limite é a chave relativa da maior chave da página, e acompanha o
 * conteúdo dela: nasce com a primeira chave, é reajustado por um 'split' 
 * e diminui quando a maior chave é removida ('update_upper_bound').
 *
 */
std::expected<void, Error>
Dictionary::insert_mapping(uint16_t upper_bound, uint64_t page_id){
    const uint16_t count = get_mapping_count();

    if (count >= MAPPING_LIMIT)
        return std::unexpected(Error::DICTIONARY_FULL);

    if (upper_bound >= (1u << MAPPING_BITS))
        return std::unexpected(Error::INVALID_MAPPING);

    uint16_t position = 0;

    while (position < count){
        auto current = read_mapping(position);

        if (!current)
            return std::unexpected(current.error());

        if (current->upper_bound == upper_bound)
            return std::unexpected(Error::INVALID_MAPPING);

        if (current->upper_bound > upper_bound)
            break;

        ++position;
    }

    // Abre espaço para o novo mapping.
    std::memmove(
        buffer.data() + mapping_offset(position + 1),
        buffer.data() + mapping_offset(position),
        static_cast<std::size_t>(count - position) * MAPPING_SIZE
    );

    if (auto result = write_mapping(position, Mapping{
            .upper_bound = upper_bound,
            .page_id = page_id
        }); !result)
        return result;

    increment_mapping_count();

    return {};
}


std::expected<Mapping, Error>
Dictionary::find_mapping(uint16_t relative) const{
    const uint16_t count = get_mapping_count();

    for (uint16_t position = 0; position < count; ++position){
        auto current = read_mapping(position);

        if (!current)
            return std::unexpected(current.error());

        if (current->upper_bound >= relative)
            return *current;
    }

    return std::unexpected(Error::MAPPING_NOT_FOUND);
}



/*
 * Remoção
 * Remove o mapping da página, compactando os posteriores.
 *
 * A faixa de chaves da página removida passa a ser coberta pelo
 * mapping seguinte (ou fica sem mapping, se era o último).
 */
std::expected<void, Error>
Dictionary::remove_mapping(uint64_t page_id){
    const uint16_t count = get_mapping_count();

    for (uint16_t position = 0; position < count; ++position){
        auto current = read_mapping(position);

        if (!current)
            return std::unexpected(current.error());

        if (current->page_id != page_id)
            continue;

        // Desloca os mappings posteriores para preencher a posição.
        std::memmove(
            buffer.data() + mapping_offset(position),
            buffer.data() + mapping_offset(position + 1),
            static_cast<std::size_t>(count - position - 1) * MAPPING_SIZE
        );

        // Limpa a última posição ocupada.
        if (auto result = write_mapping(count - 1, Mapping{}); !result)
            return result;

        decrement_mapping_count();
        return {};
    }

    return std::unexpected(Error::MAPPING_NOT_FOUND);
}


/*
 * Atualização
 * Reajusta o limite do mapping de uma página ao conteúdo atual dela.
 *
 * Quando a maior chave de uma página é removida, o limite passa a ser a
 * segunda maior, e assim por diante. A faixa liberada passa a ser coberta
 * pelo mapping seguinte.
 *
 * - Valida a ordem estrita dos limites ANTES de escrever; em caso de
 *   erro o dicionário não é alterado.
 * - Retorna true se o limite mudou (o dicionário deve ser marcado dirty)
 *   e false se já estava correto.
 *
 * Erros: MAPPING_NOT_FOUND, INVALID_MAPPING.
 */
std::expected<bool, Error>
Dictionary::update_upper_bound(uint64_t page_id, uint16_t upper_bound){
    const uint16_t count = get_mapping_count();

    if (upper_bound >= (1u << MAPPING_BITS))
        return std::unexpected(Error::INVALID_MAPPING);

    for (uint16_t position = 0; position < count; ++position){
        auto current = read_mapping(position);

        if (!current)
            return std::unexpected(current.error());

        if (current->page_id != page_id)
            continue;

        if (current->upper_bound == upper_bound)
            return false;

        if (position > 0){
            auto previous = read_mapping(static_cast<uint16_t>(position - 1));

            if (!previous)
                return std::unexpected(previous.error());

            if (previous->upper_bound >= upper_bound)
                return std::unexpected(Error::INVALID_MAPPING);
        }

        if (position + 1 < count){
            auto next = read_mapping(static_cast<uint16_t>(position + 1));

            if (!next)
                return std::unexpected(next.error());

            if (next->upper_bound <= upper_bound)
                return std::unexpected(Error::INVALID_MAPPING);
        }

        if (auto result = write_mapping(position, Mapping{
                .upper_bound = upper_bound,
                .page_id = page_id
            }); !result)
            return std::unexpected(result.error());

        return true;
    }

    return std::unexpected(Error::MAPPING_NOT_FOUND);
}


const Dictionary::Buffer& Dictionary::raw_data() const{
    return buffer;
}

}
