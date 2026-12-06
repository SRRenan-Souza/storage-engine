#include <algorithm>
#include <cstddef>
#include <cstring>
#include <utility>

#include "meta/pagination.hpp"
#include "utils/binary.hpp"

namespace Engine{

/*
 *  Auxiliar
 *  Posição do Slot em bytes dentro da página.
 */
static constexpr size_t slot_position(size_t slot_id){
    return Page::HEADER_SIZE + slot_id * Page::SLOT_SIZE;
}


/*
 *  Construtor
 *  Cria uma página vazia.
 */
Page::Page(uint64_t page_id){
    write_header(PageHeader{page_id, PAGE_SIZE, 0, 0});
}


/*
 *  Construtor
 *  Reconstrói uma página a partir de sua imagem binária.
 */
Page::Page(const Buffer& data)
    : buffer(data){}


/*
 *  Leitura
 *  Recupera os metadados do cabeçalho.
 */
PageHeader Page::read_header() const{
    PageHeader header{};

    header.page_id     = load_value<uint64_t>(buffer.data() + PAGE_ID_OFFSET);
    header.free_end    = load_value<uint16_t>(buffer.data() + FREE_END_OFFSET);
    header.fragmentation = load_value<uint16_t>(buffer.data() + FRAGMENTION_OFFSET);
    header.slot_count  = load_value<uint16_t>(buffer.data() + SLOT_COUNT_OFFSET);

    return header;
}


/*
 *  Escrita
 *  Persiste os metadados do cabeçalho.
 */
void Page::write_header(const PageHeader& header){
    store_value(buffer.data() + PAGE_ID_OFFSET,     header.page_id);
    store_value(buffer.data() + FREE_END_OFFSET,    header.free_end);
    store_value(buffer.data() + FRAGMENTION_OFFSET, header.fragmentation);
    store_value(buffer.data() + SLOT_COUNT_OFFSET,  header.slot_count);
}


/*
 *  Leitura
 *  Recupera os metadados de um Slot.
 */
Slot Page::read_slot(uint16_t slot_id) const{
    const size_t pos = slot_position(slot_id);

    Slot slot{};
    slot.offset = load_value<uint16_t>(buffer.data() + pos);
    slot.size   = load_value<uint16_t>(buffer.data() + pos + sizeof(uint16_t));

    return slot;
}


/*
 *  Escrita
 *  Atualiza os metadados de um Slot.
 */
void Page::write_slot(uint16_t slot_id, const Slot& slot){
    const size_t pos = slot_position(slot_id);

    store_value(buffer.data() + pos, slot.offset);
    store_value(buffer.data() + pos + sizeof(uint16_t), slot.size);
}


uint64_t Page::page_offset(uint64_t page_id){
    return page_id * PAGE_SIZE;
}


/*
 *  Leitura
 *  Recupera a chave do registro apontado pelo Slot.
 */
uint64_t Page::get_key(uint16_t slot_id) const{
    const Slot slot = read_slot(slot_id);
    return load_value<uint64_t>(buffer.data() + slot.offset);
}

/*
 *  Acesso
 *  Retorna o identificador da página.
 */
uint64_t Page::get_page_id() const{
    return read_header().page_id;
}

/*
 *  Acesso
 *  Retorna o quantidade de Slots.
 */
uint16_t Page::get_slot_count() const{
    return read_header().slot_count;
}



void Page::set_page_id(uint64_t page_id){
    PageHeader header = read_header();
    header.page_id = page_id;
    write_header(header);
}



/* Mudar isso */
bool Page::is_empty() const{
    return read_header().slot_count == 0;
}




uint64_t Page::min_key() const{
    const uint16_t count = get_slot_count();
    
    if (count == 0)
        return 0;

    return get_key(0);
}


uint64_t Page::max_key() const{
    const uint16_t count = get_slot_count();

    if (count == 0)
        return 0;

    return get_key(count - 1);
}


/*
 *  Controle
 *  Calcula o espaço livre contíguos dentro da página.
 * 
 * [PageHeader][Slots ...][Espaço livre][Records... ]
 *                       ^             ^
 *                  Free_start      free_end
 * 
 *  - free_start = posição do último Slot na página.
 *  - free_end   = posição do primeiro registro na página.
 */
uint16_t Page::contiguous_space() const{
    const PageHeader header = read_header();
    const size_t free_start = slot_position(header.slot_count);
    if (header.free_end < free_start) return 0;
    return static_cast<uint16_t>(header.free_end - free_start);
}


/*
 *  Controle
 *  Calcula o espaço livre total (contíguo + fragmentado).
 */
uint16_t Page::available_space() const{
    return static_cast<uint16_t>(
        contiguous_space() + read_header().fragmentation
    );
}


/*
 *  Busca
 *  Localiza uma chave através dos Slots ordenados.
 */
std::expected<uint16_t, Error>
Page::find_record(uint64_t key) const{
    const uint16_t count = get_slot_count();

    // Busca binária no conjunto de Slots.
    const size_t position = lower_bound_index(
        count, key,
        [this](size_t i){
            return get_key(static_cast<uint16_t>(i));
        }
    );

    // Verifica se o registro foi localizado.
    if (position >= count ||
        get_key(static_cast<uint16_t>(position)) != key)
        return std::unexpected(Error::RECORD_NOT_FOUND);

    return static_cast<uint16_t>(position);
}


/*
 *  Leitura
 *  Reconstrói um registro a partir de seu Slot.
 */
std::expected<Record, Error>
Page::read_record(uint16_t slot_id) const{
    const PageHeader header = read_header();

    if (slot_id >= header.slot_count)
        return std::unexpected(Error::RECORD_NOT_FOUND);

    const Slot slot = read_slot(slot_id);

    // Registros contém uma chave e um valor mínimo. 
    if (slot.size <= sizeof(uint64_t))
        return std::unexpected(Error::INVALID_RECORD);

    // Ponteiro inválido para uma região sem registros.
    if (slot.offset < header.free_end ||
        static_cast<size_t>(slot.offset) + slot.size > PAGE_SIZE)
        return std::unexpected(Error::INVALID_RECORD);

    Record record{};

    std::memcpy(
        &record.key,
        buffer.data() + slot.offset,
        sizeof(record.key)
    );

    const size_t value_size = slot.size - sizeof(record.key);

    record.value.assign(
        reinterpret_cast<const char*>(
            buffer.data() + slot.offset + sizeof(record.key)
        ),
        value_size
    );

    return record;
}



/*
 *  Alocação
 *  Grava o registro na heap e insere o Slot na posição ordenada.
 */
void Page::allocate_slot(const Record& record){
    PageHeader header = read_header();

    const size_t position = lower_bound_index(
        header.slot_count,
        record.key,
        [this](size_t i){
            return get_key(static_cast<uint16_t>(i));
        }
    );

    const uint16_t record_size = static_cast<uint16_t>(record.size());
    const uint16_t offset      = static_cast<uint16_t>(header.free_end - record_size);

    std::memcpy(buffer.data() + offset, &record.key, sizeof(record.key));

    if (!record.value.empty()){
        std::memcpy(
            buffer.data() + offset + sizeof(record.key),
            record.value.data(),
            record.value.size()
        );
    }

    // Abre espaço na região de Slots para gravar um novo.
    std::memmove(
        buffer.data() + slot_position(position + 1),
        buffer.data() + slot_position(position),
        (header.slot_count - position) * SLOT_SIZE
    );

    write_slot(static_cast<uint16_t>(position), Slot{offset, record_size});

    header.free_end = offset;
    ++header.slot_count;
    write_header(header);
}



/*
 *  Interface
 *  Recupera um registro a partir de sua chave.
 */
std::expected<Record, Error>
Page::get_record(uint64_t key) const{
    auto slot = find_record(key);

    if (!slot)
        return std::unexpected(slot.error());

    return read_record(*slot);
}



/*
 *  Remoção
 *  Remove um Slot, preservando a ordenação.
 *
 *  - Os bytes do registro removido são zerados imediatamente.
 *  - O espaço liberado é contabilizado como fragmentação,
 *    para recuperação posterior por compactação.
 */
std::expected<void, Error>
Page::remove_slot(uint16_t slot_id){
    PageHeader header = read_header();

    if (slot_id >= header.slot_count)
        return std::unexpected(Error::RECORD_NOT_FOUND);

    const Slot slot = read_slot(slot_id);

    // Zera imediatamente os bytes do registro removido.
    std::memset(
        buffer.data() + slot.offset,
        0,
        slot.size
    );

    // Contabiliza o espaço liberado como fragmentação.
    header.fragmentation = static_cast<uint16_t>(
        header.fragmentation + slot.size
    );

    // Desloca os Slots seguintes uma posição para cima.
    std::memmove(
        buffer.data() + slot_position(slot_id),
        buffer.data() + slot_position(slot_id + 1),
        (header.slot_count - slot_id - 1) * SLOT_SIZE
    );

    --header.slot_count;
    write_header(header);

    return {};
}


/*
 *  Interface
 *  Insere um novo registro ou substitui um existente.
 */
std::expected<void, Error>
Page::insert_record(const Record& record){
    const size_t record_size = record.size();

    // Verifica se o registro é maior do que a página.
    if (record_size > PAGE_SIZE - HEADER_SIZE - SLOT_SIZE)
        return std::unexpected(Error::LARGE_RECORD);

    const size_t required_space = record_size + SLOT_SIZE;

    // Substituição do registro antigo.
    auto existing = find_record(record.key);

    const size_t reclaimed = existing
        ? read_slot(*existing).size + SLOT_SIZE : 0;

    // Verifica se a página pode conter um novo registro.
    if (available_space() + reclaimed < required_space)
        return std::unexpected(Error::PAGE_FULL);

    // Validação da remoção do Slot associado ao registro.
    if (existing){
        if (auto result = remove_slot(*existing); !result)
            return result;}

    // Verifica se é necessário compactar a página.
    if (contiguous_space() < required_space)
        compact();

    allocate_slot(record);

    return {};
}


/*
 *  Interface
 *  Remove um registro a partir de sua chave.
 */
std::expected<void, Error>
Page::remove_record(uint64_t key){
    auto slot = find_record(key);

    if (!slot)
        return std::unexpected(slot.error());

    return remove_slot(*slot);
}


/*
 *  Divisão
 *  Divide a página em duas, preservando a página original.
 *
 *  - A página original permanece com os registros de maiores chaves.
 *  - A nova página recebe os registros de menores chaves.
 *  - O corte busca equilibrar a ocupação efetiva, considerando
 *    também o registro que provocou a divisão.
 */
std::expected<Page::Split, Error>
Page::split(const Record& record) const{

    const uint16_t count = get_slot_count();

    if(count < 2)
        return std::unexpected(Error::INVALID_PAGE);

    const size_t record_size  = record.size() + SLOT_SIZE;
    const size_t max_occupation =  PAGE_SIZE - HEADER_SIZE;

    // Calcula a ocupação efetiva da página.
    size_t effective_occupation = 0;

    for(uint16_t i = 0; i < count; ++i){
        const Slot slot = read_slot(i);
        effective_occupation += slot.size + SLOT_SIZE;
    }

    // Localiza o ponto de corte mais adequado.
    size_t current_occupation = 0;
    size_t best_difference = max_occupation;
    uint16_t    split_position = 0;

    for(uint16_t i = 0; i < count - 1; ++i){
        const Slot slot = read_slot(i);
        current_occupation += slot.size + SLOT_SIZE;

        const size_t lower_occupation =
            current_occupation +
            (record.key <= get_key(i) ? record_size : 0);

        const size_t upper_occupation =
            effective_occupation - current_occupation +
            (record.key > get_key(i) ? record_size : 0);

        if(lower_occupation <= max_occupation &&
        upper_occupation <= max_occupation){

            const size_t difference =
                lower_occupation > upper_occupation
                ? lower_occupation - upper_occupation
                : upper_occupation - lower_occupation;

            if(difference < best_difference){
                best_difference = difference;
                split_position = i + 1;
            }
        }
    }

    if(split_position == 0)
        return std::unexpected(Error::INVALID_PAGE);

    // Cria as duas cópias.
    Page original(*this);
    Page split_page(0);

    // Transfere o intervalo inferior para a nova página.
    for(uint16_t i = 0; i < split_position; ++i){

        auto record = original.read_record(0);
        if(!record)
            return std::unexpected(record.error());

        if(auto result = split_page.insert_record(*record); !result)
            return std::unexpected(result.error());

        if(auto result = original.remove_record(record->key); !result)
            return std::unexpected(result.error());
    }

    // Insere o registro que provocou a divisão.
    Page& target_page =
        record.key 
        <= split_page.max_key()
        ? split_page
        : original;

    if(auto result = target_page.insert_record(record); !result)
        return std::unexpected(result.error());

    // Elimina a fragmentação deixada pelas remoções.
    original.compact();
    split_page.compact();

    return Split{
        std::move(original),
        std::move(split_page)
    };
}



/*
 *  Compactação
 *  Reagrupa os registros no fim da página, eliminando a fragmentação.
 */
void Page::compact(){
    const Buffer old = buffer;
    PageHeader   header = read_header();

    // Limpa a região de registros da página.
    std::memset(
        buffer.data() + header.free_end,
        0,
        PAGE_SIZE - header.free_end
    );

    // Reinicia a pilha de registros.
    uint16_t new_free_end = PAGE_SIZE;

    for (uint16_t i = 0; i < header.slot_count; ++i){
        const Slot slot = read_slot(i);

        // Para cada registro apontado pelo Slot, empilha no fim da página.
        new_free_end = static_cast<uint16_t>(new_free_end - slot.size);

        std::memcpy(
            buffer.data() + new_free_end,
            old.data() + slot.offset,
            slot.size
        );

        // Atualiza as informações no Slot.
        write_slot(i, Slot{new_free_end, slot.size});
    }

    header.free_end = new_free_end;
    header.fragmentation = 0;
    write_header(header);
}




/*
 *  Acesso
 *  Retorna a imagem física da página.
 */
const Page::Buffer& Page::raw_data() const{
    return buffer;
}

}