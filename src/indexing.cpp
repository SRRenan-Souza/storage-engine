#include "indexing.hpp"
#include "binary-utils.hpp"


/*
*  Construção
*  Inicializa um índice vazio com o identificador informado.
*/
Index::Index(uint16_t index_id) {
    write_header({index_id, 0});
}


/*
*  Construção
*  Reconstrói um índice a partir de sua representação binária.
*/
Index::Index(const std::array<std::byte, INDEX_SIZE>& raw_data)
    : buffer(raw_data) {}


/*
*  Leitura
*  Reconstrói o cabeçalho a partir dos campos binários.
*/
IndexHeader Index::read_header() const {
    return {
        load_value<uint16_t>(buffer.data() + INDEX_ID_OFFSET),
        load_value<uint16_t>(buffer.data() + ENTRY_COUNT_OFFSET)
    };
}


/*
*  Escrita
*  Atualiza os metadados do cabeçalho nos respectivos campos binários.
*/
void Index::write_header(const IndexHeader& header) {
    store_value(buffer.data() + INDEX_ID_OFFSET, header.index_id);
    store_value(buffer.data() + ENTRY_COUNT_OFFSET, header.entry_count);
}


/*
*  Leitura
*  Reconstrói uma entrada do dicionário a partir dos campos binários.
*/
Dictionary Index::read_entry(uint16_t entry_id) const {
    const size_t offset =
        HEADER_SIZE + static_cast<size_t>(entry_id) * DICTIONARY_SIZE;

    return {
        load_value<uint64_t>(buffer.data() + offset),
        load_value<uint64_t>(buffer.data() + offset + sizeof(uint64_t))
    };
}


/*
*  Escrita
*  Armazena uma entrada do dicionário na posição indicada.
*/
void Index::write_entry(uint16_t entry_id, const Dictionary& entry) {
    const size_t offset =
        HEADER_SIZE + static_cast<size_t>(entry_id) * DICTIONARY_SIZE;

    store_value(buffer.data() + offset, entry.upper_bound);
    store_value(buffer.data() + offset + sizeof(uint64_t), entry.page_id);
}


/*
*  Acesso
*  Retorna o limite superior da entrada localizada na posição informada.
*/
uint64_t Index::upper_bound_at(uint16_t entry_id) const {
    return read_entry(entry_id).upper_bound;
}


/*
*  Acesso
*  Retorna o identificador do índice.
*/
uint16_t Index::index_id() const {
    return read_header().index_id;
}


/*
*  Controle
*  Retorna a quantidade de entradas armazenadas no índice.
*/
uint16_t Index::entry_count() const {
    return read_header().entry_count;
}


/*
 *  Busca
 *  Localiza a página que armazena uma chave informada, 
 *  utilizando os limites superiores das entradas.
 * 
 *  Retorna o identificador da página correspondente.
 */
std::expected<uint64_t, IndexError> Index::find(uint64_t key) const {
    const uint16_t count = entry_count();

    const size_t position = lower_bound_index(
        count,
        key,
        [this](size_t i) {
            return upper_bound_at(static_cast<uint16_t>(i));
        }
    );

    if (position >= count) {
        return std::unexpected(IndexError::ENTRY_NOT_FOUND);
    }

    return read_entry(static_cast<uint16_t>(position)).page_id;
}


/*
*  Inserção
*  Adiciona uma nova entrada ao dicionário, preservando
*  a ordenação crescente dos limites superiores.
*/
std::expected<void, IndexError> Index::insert(const Dictionary& entry) {
    IndexHeader header = read_header();

    if (header.entry_count >= MAX_ENTRIES) {
        return std::unexpected(IndexError::INDEX_FULL);
    }

    const size_t position = lower_bound_index(
        header.entry_count,
        entry.upper_bound,
        [this](size_t i) {
            return upper_bound_at(static_cast<uint16_t>(i));
        }
    );

    if (position < header.entry_count &&
        upper_bound_at(static_cast<uint16_t>(position)) == entry.upper_bound) {
        return std::unexpected(IndexError::DUPLICATE_ENTRY);
    }

    // Move the following entries one position to the right.
    const size_t destination =
        HEADER_SIZE + (position + 1) * DICTIONARY_SIZE;

    const size_t source =
        HEADER_SIZE + position * DICTIONARY_SIZE;

    const size_t bytes_to_move =
        (header.entry_count - position) * DICTIONARY_SIZE;

    std::memmove(
        buffer.data() + destination,
        buffer.data() + source,
        bytes_to_move
    );

    write_entry(static_cast<uint16_t>(position), entry);

    ++header.entry_count;
    write_header(header);

    return {};
}


/*
 *  Remoção
 *  Remove a entrada identificada pelo limite superior informado,
 *  reorganizando as entradas para preservar a continuidade do dicionário.
 */
bool Index::remove(uint64_t upper_bound) {
    IndexHeader header = read_header();

    const size_t position = lower_bound_index(
        header.entry_count,
        upper_bound,
        [this](size_t i) {
            return upper_bound_at(static_cast<uint16_t>(i));
        }
    );

    if (position >= header.entry_count ||
        upper_bound_at(static_cast<uint16_t>(position)) != upper_bound) {
        return false;
    }

    const size_t destination =
        HEADER_SIZE + position * DICTIONARY_SIZE;

    const size_t source =
        destination + DICTIONARY_SIZE;

    const size_t bytes_to_move =
        (header.entry_count - position - 1) * DICTIONARY_SIZE;

    std::memmove(
        buffer.data() + destination,
        buffer.data() + source,
        bytes_to_move
    );

    --header.entry_count;
    write_header(header);

    return true;
}


/*
 *  Atualização
 *  Substitui uma entrada existente por outra, 
 *  permitindo atualizar sua página associada.
*/
bool Index::update(const Dictionary& entry) {
    const uint16_t count = entry_count();

    const size_t position = lower_bound_index(
        count,
        entry.upper_bound,
        [this](size_t i) {
            return upper_bound_at(static_cast<uint16_t>(i));
        }
    );

    if (position >= count ||
        upper_bound_at(static_cast<uint16_t>(position)) != entry.upper_bound) {
        return false;
    }

    write_entry(static_cast<uint16_t>(position), entry);

    return true;
}
