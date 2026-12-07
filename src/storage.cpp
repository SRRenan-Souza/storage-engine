#include <utility>
#include <optional>
#include "arch/storage.hpp"

namespace Engine{

/*
 *  Construtor
 *  Inicializa o gerenciador de memória e o identificador de páginas.
 */
Storage::Storage(const std::filesystem::path& directory)
    : memory(directory),
      identifier(directory),
      verifier(directory){}


/*
 *  Inicialização
 *  Delega a inicialização dos recursos ao Memory e ao Identifier.
 */
std::expected<void, Error>
Storage::initialize(){

    if (initialized)
        return {};

    if (auto result = memory.initialize(); !result)
        return result;

    if (auto result = identifier.initialize(); !result){
        std::optional<Error> error = result.error();

        if (auto close_result = memory.close(); !close_result && !error)
            error = close_result.error();

        return std::unexpected(*error);
    }

    initialized = true;
    return {};
}

/*
 * Leitura
 * Localiza a página e solicita o registro pela chave.
 */
std::expected<Record, Error>
Storage::get(uint64_t key){

    auto page_result = memory.get_page(key);

    if (!page_result){
        switch (page_result.error()){
            case Error::DICTIONARY_NOT_FOUND:
            case Error::MAPPING_NOT_FOUND:
                return std::unexpected(Error::RECORD_NOT_FOUND);

            default:
                return std::unexpected(page_result.error());
        }
    }

    return (*page_result)->get_record(key);
}


/*
 * Inserção / Atualização
 *
 * 1. Página encontrada: insere (ou substitui) o registro.
 * 2. Página cheia: divide a página (split_index mantém Memory coerente).
 * 3. Sem mapping/dicionário: cria a página e o índice.
 *
 * Após qualquer chamada que insira no cache, `page` não é mais usada.
 */
std::expected<void, Error>
Storage::put(uint64_t key, const std::string& value){

    auto page_result = memory.get_page(key);

    if (page_result){

        Page& page = **page_result;
        const Record record{key, value};

        auto inserted = page.insert_record(record);

        if (inserted){
            memory.mark_dirty(page);
            return {};
        }

        if (inserted.error() != Error::PAGE_FULL)
            return std::unexpected(inserted.error());

        // A página está cheia: gera duas páginas a partir dela.
        // `original` fica com a metade superior (mantém o id e o mapping);
        // `split_page` recebe a metade inferior e um id novo.
        auto split_result = page.split(record);

        if (!split_result)
            return std::unexpected(split_result.error());

        Page& original   = split_result->first;
        Page& split_page = split_result->second;

        auto id_result = identifier.allocate_id();

        if (!id_result)
            return std::unexpected(id_result.error());

        const uint64_t split_id = *id_result;
        split_page.set_page_id(split_id);

        // Registra as duas páginas e o novo mapping de forma coordenada.
        if (auto result = memory.split_index(
                key, std::move(split_page), std::move(original)); !result){
            identifier.release_id(split_id);
            return std::unexpected(result.error());
        }

        return {};
    }

    // Cria uma página nova com o registro e a registra no índice.
    auto create_page = [&](auto&& register_index) -> std::expected<void, Error> {

        auto id_result = identifier.allocate_id();

        if (!id_result)
            return std::unexpected(id_result.error());

        const uint64_t page_id = *id_result;

        Page page{page_id};

        if (auto result = page.insert_record(Record{key, value}); !result){
            identifier.release_id(page_id);
            return std::unexpected(result.error());
        }

        if (auto result = register_index(std::move(page)); !result){
            identifier.release_id(page_id);
            return std::unexpected(result.error());
        }

        return {};
    };

    switch (page_result.error()){

        // Existe um dicionário, mas nenhum intervalo cobre a chave.
        case Error::MAPPING_NOT_FOUND:
            return create_page([&](Page page){
                return memory.associate_index(std::move(page), key);
            });

        // Não existe nem dicionário, nem mapeamento da chave.
        case Error::DICTIONARY_NOT_FOUND:
            return create_page([&](Page page){
                return memory.create_index(std::move(page), key);
            });

        default:
            return std::unexpected(page_result.error());
    }
}


/*
 * Remoção
 *
 * O limite do mapping é a maior chave da página, então o índice só muda em
 * dois casos:
 *   - a maior chave foi removida: o limite diminui para a nova maior chave;
 *   - a página esvaziou: mapping, página e (se vazio) dicionário saem.
 * Nos demais casos, só a página é alterada.
 */
std::expected<void, Error>
Storage::remove(uint64_t key){

    auto page_result = memory.get_page(key);

    if (!page_result){

        switch (page_result.error()){
            case Error::DICTIONARY_NOT_FOUND:
            case Error::MAPPING_NOT_FOUND:
                return std::unexpected(Error::RECORD_NOT_FOUND);

            default:
                return std::unexpected(page_result.error());
        }
    }

    Page& page = **page_result;
    const uint64_t page_id = page.get_page_id();

    // Única etapa que pode falhar por causa da chave: nada mudou ainda.
    if (auto result = page.remove_record(key); !result)
        return std::unexpected(result.error());

    // A página mudou, esteja ou não vazia.
    memory.mark_dirty(page);

    if (!page.is_empty()){

        // A chave removida era a maior da página se todas as restantes
        // são menores que ela: o limite do mapping acompanha a nova maior.
        if (key > page.max_key()){
            if (auto result = memory.refresh_index(page, key); !result)
                return std::unexpected(result.error());
        }

        return {};
    }

    // Página vazia: mapping, página e dicionário (se vazio) saem juntos.
    // Depois de sucesso, `page` não pode mais ser usada.
    if (auto result = memory.discard_index(page, key); !result)
        return std::unexpected(result.error());

    if (auto result = identifier.release_id(page_id); !result)
        return std::unexpected(result.error());

    return {};
}



/*
 *  Verificação
 *  Verifica os arquivos diretamente, sem carregar páginas no cache.
 */
std::expected<void, Error>
Storage::verify(){

    if (!initialized)
        return std::unexpected(Error::FILE_ERROR);

    return verifier.run();
}



/*
 *  Encerramento
 *  Delega a persistência e liberação dos recursos ao memória.
 */
std::expected<void, Error>
Storage::close(){

    if (!initialized)
        return {};

    std::optional<Error> error;

    if (auto result = memory.close(); !result && !error)
        error = result.error();

    if (auto result = identifier.close(); !result && !error)
        error = result.error();

    initialized = false;

    if (error)
        return std::unexpected(*error);

    return {};
}


}