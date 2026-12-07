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
 * - key: identificador de registro de 64 bits.
 *
 * - block_id: identificador de bloco de 16 bits
 *   (valores de 0 a 2^16 - 1).
 *
 * - Deslocamento: key >> 48.
 *   Extrai os bits [63 ... 48], identificando o bloco.
 *
 * - Cada bloco possui capacidade para 2^31 dicionários,
 *   cada um responsável por 2^13 posições de chave.
 *
 * - Os bits [47 ... 44] são reservados e devem permanecer zerados.
 *
 * [Bloco B]: base = B * 2^48
 *            região válida = base ... base + 2^44 - 1
 *
 * Ex.: key = 2^48 + 2:
 *      block_id = 1.
 *
 */
uint16_t Dictionary::resolve_block_id(uint64_t key){
    return static_cast<uint16_t>(key >> (64 - BLOCK_BITS));
}


/*
 * Resolução de identificadores
 * Escalonamento da chave de um registro em relação aos dicionários.
 *
 * - Deslocamento: key >> 13.
 *   Remove os 13 bits inferiores, responsáveis pela posição
 *   relativa dentro do dicionário.
 *
 * - Máscara: (1ULL << 31) - 1.
 *   Cria uma máscara de 31 bits.
 *
 * - Extração: (key >> 13) & ((1ULL << 31) - 1).
 *   Extrai os bits [43 ... 13], identificando o dicionário
 *   dentro do bloco.
 *
 * - Cada bloco possui capacidade para 2^31 dicionários,
 *   identificados de 0 até 2^31 - 1.
 *
 * [Dicionário D, no Bloco B]:
 *      início = B * 2^48 + D * 2^13
 *      fim    = B * 2^48 + (D + 1) * 2^13 - 1
 *
 * Ex.: key = 2^48 + 2:
 *      (key >> 13) & Máscara = 0.
 *      dict_id = 0.
 *
 */
uint32_t Dictionary::resolve_dict_id(uint64_t key){
    return static_cast<uint32_t>
    (key >> MAPPING_BITS) & ((1ULL << DICTIONARY_BITS) - 1);
}


/*
 * Resolução de identificadores
 * Escalonamento da chave de um registro em relação aos mapas.
 *
 * - Máscara: (1ULL << 13) - 1.
 *   Cria uma máscara de 13 bits.
 *
 * - Extração: key & ((1ULL << 13) - 1).
 *   Extrai os bits [12 ... 0], identificando a posição
 *   relativa dentro do dicionário.
 *
 * - Cada dicionário possui capacidade para 2^13 entradas,
 *   identificadas de 0 até 8191.
 *
 * [Posição M]:
 *      início = M * 2^13
 *      fim    = (M + 1) * 2^13 - 1
 *
 * Ex.: key = 2^48 + 2:
 *      relative_key = 2.
 *
 */
uint16_t Dictionary::relative_key(uint64_t key){
    return static_cast<uint16_t>(key & ((1ULL << MAPPING_BITS) - 1));
}


/*
 * Composição de chaves
 * Gera uma chave composta para identificação de dicionários
 * na memória e nos buffers internos.
 *
 * [Layout]:
 * [ block_id (16 bits) ][ dict_id (31 bits) ]
 *
 * - block_id ocupa os bits [46 ... 31].
 * - dict_id ocupa os bits [30 ... 0].
 *
 * - Capacidade total: 2^47 combinações.
 * - Os 17 bits superiores da chave composta permanecem zerados.
 *
 * A chave composta identifica um dicionário específico.
 * A posição relativa da entrada é armazenada separadamente.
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
 * Quantidade de mapas ocupados.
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

bool Dictionary::is_empty() const{
    return get_mapping_count() == 0;
}


bool Dictionary::is_occupied(uint16_t position) const{
    return position < get_mapping_count();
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


/*
 * Leitura de mapas
 * Extrai o conteúdo do mapa.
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
 * Modifica o conteúdo do mapa.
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
 * Insere um mapa mantendo no dicionário, gerenciando os limites 
 * em ordem crescente e incrementando a quantidade no cabeçalho.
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

    // Desloca os mapas posteriores para alocar o novo mapa.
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
 * Remoção de mapa
 * Remove o mapa da página, compactando os posteriores para manter
 * a ordenação do dicionário conforme o 'upper_bound' de cada mapa.
 *
 * Quando a maior chave de uma página é removida, o limite passa a 
 * ser a segunda maior, e assim por diante. A faixa liberada passa 
 * a ser coberta pelo mapa seguinte.
 * 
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

        // Desloca os mapas posteriores para preencher o vácuo.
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
 * Atualização de intervalos
 * Verifica a necessidade do intervalo do mapa ser atualizado
 * após a inserção ou remoção de registros na memória.
 *
 * - Se a chave removida representava o antigo intervalo superior,
 *   atualiza esse intervalo com base no intervalo posterior.
 *
 * - Se a chave inserida representa um novo intervalo superior,
 *   atualiza esse intervalo com base no intervalo anterior.
 */
std::expected<bool, Error>
Dictionary::update_upper_bound(uint64_t page_id, uint16_t upper_bound){
    const uint16_t count = get_mapping_count();

    // Validação do intervalo.
    if (upper_bound >= (1u << MAPPING_BITS))
        return std::unexpected(Error::INVALID_MAPPING);

    // Busca o mapa referente a página.
    for (uint16_t position = 0; position < count; ++position){
        auto current = read_mapping(position);

        if (!current)
            return std::unexpected(current.error());

        // Localiza o mapa associado.
        if (current->page_id == page_id){
            
            // Idempotência, não atualiza o intervalo.
            if (current->upper_bound == upper_bound)
                return false;

            // Validação dos mapas anteriores e posteriores.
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
            
            // Atualização do intervalo com o novo limite.
            if (auto result = write_mapping(position, Mapping{
                    .upper_bound = upper_bound,
                    .page_id = page_id
                }); !result)
                return std::unexpected(result.error());
        }

        return true;
    }

    return std::unexpected(Error::MAPPING_NOT_FOUND);
}


const Dictionary::Buffer& Dictionary::raw_data() const{
    return buffer;
}

}
