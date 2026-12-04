#include "pagination.hpp"
#include "binary-utils.hpp"


/*  Construtor
 *  Cria uma página vazia, inicializando seu cabeçalho
 *  com o identificador da página, o início da heap,
 *  fragmentação nula e nenhum Slot registrado.
 */
Page::Page(uint64_t page_id){
    write_header(PageHeader{page_id, PAGE_SIZE, 0, 0});
}


/*  Construtor
 *  Reconstrói uma página a partir de sua imagem binária,
 *  preservando integralmente os dados recebidos.
 */
Page::Page(const std::array<std::byte, PAGE_SIZE>& raw_data)
    : buffer(raw_data) {}


/*  Leitura
 *  Recupera os metadados do cabeçalho a partir dos campos binários.
 */
PageHeader Page::read_header() const {
    PageHeader header{};

    header.page_id     = load_value<uint64_t>(buffer.data() + PAGE_ID_OFFSET);
    header.free_end    = load_value<uint16_t>(buffer.data() + FREE_END_OFFSET);
    header.fragmention = load_value<uint16_t>(buffer.data() + FRAGMENTION_OFFSET);
    header.slot_count  = load_value<uint16_t>(buffer.data() + SLOT_COUNT_OFFSET);

    return header;
}


/*  Escrita
 *  Persiste os metadados do cabeçalho nos respectivos campos binários.
 */
void Page::write_header(const PageHeader& header) {
    store_value(buffer.data() + PAGE_ID_OFFSET, header.page_id);
    store_value(buffer.data() + FREE_END_OFFSET, header.free_end);
    store_value(buffer.data() + FRAGMENTION_OFFSET, header.fragmention);
    store_value(buffer.data() + SLOT_COUNT_OFFSET, header.slot_count);
}



/*  Leitura
 *  Recupera os metadados de um compartimento a partir de sua posição na página.
 */
Slot Page::read_slot(uint16_t slot_id) const {
    Slot slot{};
    const std::size_t offset =
        HEADER_SIZE + static_cast<std::size_t>(slot_id) * SLOT_SIZE;

    slot.offset = load_value<uint16_t>(buffer.data() + offset);
    slot.size = load_value<uint16_t>(buffer.data() + offset + sizeof(uint16_t));

    return slot;
}


/*  Escrita
 *  Atualiza os metadados de um compartimento no topo da página.
 */
void Page::write_slot(uint16_t slot_id, const Slot& slot) {
    const std::size_t offset =
        HEADER_SIZE + static_cast<std::size_t>(slot_id) * SLOT_SIZE;

    store_value(buffer.data() + offset, slot.offset);
    store_value(buffer.data() + offset + sizeof(uint16_t), slot.size);
}


/*  Leitura
 *  Recupera a chave do registro apontado pelo compartimento informado.
 */
uint64_t Page::key_at(uint16_t slot_id) const {
    const Slot slot = read_slot(slot_id);
    return load_value<uint64_t>(buffer.data() + slot.offset);
}


/*  Acesso 
 *  Retorna o identificador persistido no cabeçalho da página.
 */
uint64_t Page::page_id() const {
    return read_header().page_id;
}


/*  Acesso
 *  Retorna a menor chave armazenada.
 *  Como os compartimentos são ordenados por chave, corresponde à chave do topo.
 *  Retorna zero quando a página está vazia.
 */
uint64_t Page::min_key() const {
    const PageHeader header = read_header();
    if (header.slot_count == 0)
        return 0;

    return key_at(0);
}


/*  Acesso
 *  Retorna a maior chave armazenada.
 *  Como os compartimentos são ordenados por chave, corresponde à chave da base.
 *  Retorna zero quando a página está vazia.
 */
uint64_t Page::max_key() const {
    const PageHeader header = read_header();
    if (header.slot_count == 0)
        return 0;

    return key_at(static_cast<uint16_t>(header.slot_count - 1));
}


/*  Controle 
 *  Calcula o espaço livre contíguo entre na página desconsiderando fragmentação.
 */
uint16_t Page::contiguous_space() const {
    const PageHeader header = read_header();
    const std::size_t free_start =
        HEADER_SIZE + static_cast<std::size_t>(header.slot_count) * SLOT_SIZE;

    if (header.free_end < free_start)
        return 0;

    return static_cast<uint16_t>(header.free_end - free_start);
}


/*  Controle
 *  Calcula o espaço livre total da página, somando o espaço
 *  contíguo disponível aos espaços fragmentados recuperáveis.
 */
uint16_t Page::available_space() const {
    const PageHeader header = read_header();
    return static_cast<uint16_t>(contiguous_space() + header.fragmention);
}


/*  Busca 
 *  Localiza a posição de uma chave através dos compartimentos utilizando
 *  busca binária, aproveitando a ordenação natural dos registros.
 */
std::expected<uint16_t, PageError> Page::find(uint64_t key) const {
    auto header = read_header();

    std::size_t position = lower_bound_index(
        header.slot_count,
        key,
        [this](std::size_t i) {
            return key_at(static_cast<uint16_t>(i));
        }
    );

    if (position >= header.slot_count)
        return std::unexpected(PageError::RECORD_NOT_FOUND);

    if (key_at(static_cast<uint16_t>(position)) != key)
        return std::unexpected(PageError::RECORD_NOT_FOUND);

    return static_cast<uint16_t>(position);
}


/*  Remoção
 *  Remove um compartimento, reorganizando os seguintes para preservar a ordenação.
 *
 *  Os registros removidos não são deslocados imediatamente.
 *  Seu espaço é contabilizado como fragmentação para recuperação posterior.
 */
bool Page::remove(uint16_t slot_id) {
    PageHeader header = read_header();

    if (slot_id >= header.slot_count)
        return false;

    const Slot removed = read_slot(slot_id);
    header.fragmention =
        static_cast<uint16_t>(header.fragmention + removed.size);

    for (uint16_t i = slot_id; i + 1 < header.slot_count; ++i)
        write_slot(i, read_slot(static_cast<uint16_t>(i + 1)));

    --header.slot_count;
    write_header(header);

    return true;
}


/*  Inserção
 *  Verifica os limites físicos da página e a disponibilidade
 *  de espaço antes de inserir um registro.
 *
 *  Quando o espaço contíguo é insuficiente, mas o espaço total 
 *  é suficiente, realiza a compactação da página antes de prosseguir.
 */
std::expected<uint16_t, PageError> Page::insert(const Record& record) {
    const std::size_t record_size = record.size();
    const std::size_t required_space = record_size + SLOT_SIZE;

    if (record_size > PAGE_SIZE - HEADER_SIZE - SLOT_SIZE)
        return std::unexpected(PageError::LARGE_RECORD);

    const PageHeader header = read_header();
    if (header.slot_count >= MAX_SLOTS)
        return std::unexpected(PageError::PAGE_FULL);

    if (contiguous_space() < required_space) {
        if (available_space() < required_space)
            return std::unexpected(PageError::PAGE_FULL);

        compact();
    }

    return allocate_slot(record);
}


/*  Leitura
 *  Recupera um registro a partir de sua posição nos compartimentos.
 *
 *  Valida os limites do compartimento e da região ocupada pelo registro
 *  antes de reconstruir sua chave e seu valor.
 */
bool Page::read(uint16_t slot_id, Record& record) const {
    const PageHeader header = read_header();

    if (slot_id >= header.slot_count)
        return false;

    const Slot slot = read_slot(slot_id);

    if (slot.size < sizeof(uint64_t))
        return false;

    if (slot.offset < header.free_end ||
        static_cast<std::size_t>(slot.offset) + slot.size > PAGE_SIZE)
        return false;

    std::memcpy(&record.key, buffer.data() + slot.offset, sizeof(record.key));

    const std::size_t value_size = slot.size - sizeof(record.key);
    record.value.assign(
        reinterpret_cast<const char*>(
            buffer.data() + slot.offset + sizeof(record.key)
        ),
        value_size
    );

    return true;
}


/*  Alocação
 *  Armazena o registro na heap.
 *  Retorna o deslocamento inicial do registro armazenado.
 */
uint16_t Page::allocate_record(const Record& record) {
    PageHeader header = read_header();
    const uint16_t record_size = static_cast<uint16_t>(record.size());
    const uint16_t offset = static_cast<uint16_t>(header.free_end - record_size);

    std::memcpy(buffer.data() + offset, &record.key, sizeof(record.key));

    if (!record.value.empty()) {
        std::memcpy(
            buffer.data() + offset + sizeof(record.key),
            record.value.data(),
            record.value.size()
        );
    }

    return offset;
}


/*  Alocação
 *  Encontra a posição ordenada do novo registro e
 *  insere um novo Slot, deslocando os seguintes.
 */
uint16_t Page::allocate_slot(const Record& record) {
    PageHeader header = read_header();

    const std::size_t position = lower_bound_index(
        header.slot_count,
        record.key,
        [this](std::size_t index) {
            return key_at(static_cast<uint16_t>(index));
        }
    );

    const uint16_t offset = allocate_record(record);
    const uint16_t record_size = static_cast<uint16_t>(record.size());

    for (std::size_t i = header.slot_count; i > position; --i) {
        write_slot(
            static_cast<uint16_t>(i),
            read_slot(static_cast<uint16_t>(i - 1))
        );
    }

    write_slot(
        static_cast<uint16_t>(position),
        Slot{offset, record_size}
    );

    header.free_end = static_cast<uint16_t>(header.free_end - record_size);
    ++header.slot_count;
    write_header(header);

    return static_cast<uint16_t>(position);
}


/*  Compactação
 *  Reorganiza os registros na heap para eliminar espaços
 *  fragmentados, preservando a ordem dos Slots e dos demais registros.
 *
 *  Ao final, atualiza o limite da heap e zera a fragmentação acumulada.
 */
void Page::compact() {
    const PageHeader old_header = read_header();
    std::array<std::byte, PAGE_SIZE> compacted{};

    // Preserva o cabeçalho e a tabela de Slots.
    std::memcpy(compacted.data(), buffer.data(), HEADER_SIZE);

    const std::size_t slots_bytes =
        static_cast<std::size_t>(old_header.slot_count) * SLOT_SIZE;
    if (slots_bytes > 0) {
        std::memcpy(
            compacted.data() + HEADER_SIZE,
            buffer.data() + HEADER_SIZE,
            slots_bytes
        );
    }

    uint16_t new_free_end = PAGE_SIZE;

    for (uint16_t i = 0; i < old_header.slot_count; ++i) {
        Slot slot = read_slot(i);
        new_free_end = static_cast<uint16_t>(new_free_end - slot.size);

        std::memcpy(
            compacted.data() + new_free_end,
            buffer.data() + slot.offset,
            slot.size
        );

        const std::size_t slot_offset =
            HEADER_SIZE + static_cast<std::size_t>(i) * SLOT_SIZE;

        store_value(compacted.data() + slot_offset, new_free_end);
        store_value(
            compacted.data() + slot_offset + sizeof(uint16_t),
            slot.size
        );
    }

    buffer.swap(compacted);

    PageHeader new_header = old_header;
    new_header.free_end = new_free_end;
    new_header.fragmention = 0;
    write_header(new_header);
}