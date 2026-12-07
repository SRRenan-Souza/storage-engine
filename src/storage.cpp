#include <utility>
#include "arch/storage.hpp"
#include "arch/verify.hpp"

namespace Engine{

/*
 *  Construtor
 *  Inicializa o gerenciador de memória e o identificador de páginas.
 */
Storage::Storage(const std::filesystem::path& directory)
    : directory(directory),
      memory(directory),
      identifier(directory){}


/*
 *  Inicialização
 *  Delega a inicialização dos recursos ao Memory e ao Identifier.
 */
std::expected<void, Error>
Storage::initialize(){

    if (initialized)
        return {};

    if (auto r = memory.initialize(); !r)
        return r;

    if (auto r = identifier.initialize(); !r){
        if(auto c = memory.close(); !c){
            return c;
        }
        return r;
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

    auto page_r = memory.get_page(key);

    if (!page_r){
        switch (page_r.error()){
            case Error::DICTIONARY_NOT_FOUND:
            case Error::MAPPING_NOT_FOUND:
                return std::unexpected(Error::RECORD_NOT_FOUND);

            default:
                return std::unexpected(page_r.error());
        }
    }

    return (*page_r)->get_record(key);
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

    auto page_r = memory.get_page(key);

    if (page_r){

        Page& page = **page_r;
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
        auto split_r = page.split(record);

        if (!split_r)
            return std::unexpected(split_r.error());

        Page& original   = split_r->first;
        Page& split_page = split_r->second;

        auto id_r = identifier.allocate_id();

        if (!id_r)
            return std::unexpected(id_r.error());

        const uint64_t split_id = *id_r;
        split_page.set_page_id(split_id);

        // Registra as duas páginas e o novo mapping de forma coordenada.
        if (auto r = memory.split_index(
                key, std::move(split_page), std::move(original)); !r){
            identifier.release_id(split_id);
            return std::unexpected(r.error());
        }

        return {};
    }

    // Cria uma página nova com o registro e a registra no índice.
    auto create_page = [&](auto&& register_index) -> std::expected<void, Error> {

        auto id_r = identifier.allocate_id();

        if (!id_r)
            return std::unexpected(id_r.error());

        const uint64_t page_id = *id_r;

        Page page{page_id};

        if (auto r = page.insert_record(Record{key, value}); !r){
            identifier.release_id(page_id);
            return std::unexpected(r.error());
        }

        if (auto r = register_index(std::move(page)); !r){
            identifier.release_id(page_id);
            return std::unexpected(r.error());
        }

        return {};
    };

    switch (page_r.error()){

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
            return std::unexpected(page_r.error());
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

    auto page_r = memory.get_page(key);

    if (!page_r){

        switch (page_r.error()){
            case Error::DICTIONARY_NOT_FOUND:
            case Error::MAPPING_NOT_FOUND:
                return std::unexpected(Error::RECORD_NOT_FOUND);

            default:
                return std::unexpected(page_r.error());
        }
    }

    Page& page = **page_r;
    const uint64_t page_id = page.get_page_id();

    // Única etapa que pode falhar por causa da chave: nada mudou ainda.
    if (auto r = page.remove_record(key); !r)
        return std::unexpected(r.error());

    // A página mudou, esteja ou não vazia.
    memory.mark_dirty(page);

    if (!page.is_empty()){

        // A chave removida era a maior da página se todas as restantes
        // são menores que ela: o limite do mapping acompanha a nova maior.
        if (key > page.max_key()){
            if (auto r = memory.refresh_index(page, key); !r)
                return std::unexpected(r.error());
        }

        return {};
    }

    // Página vazia: mapping, página e dicionário (se vazio) saem juntos.
    // Depois de sucesso, `page` não pode mais ser usada.
    if (auto r = memory.discard_index(page, key); !r)
        return std::unexpected(r.error());

    if (auto r = identifier.release_id(page_id); !r)
        return std::unexpected(r.error());

    return {};
}


/*
 *  Verificação
 *  Lê os arquivos diretamente, sem carregar páginas no cache.
 */
std::expected<void, Error>
Storage::verify(){

    if (!initialized)
        return std::unexpected(Error::FILE_ERROR);

    return Verifier(directory).run();
}


/*
 *  Encerramento
 *  Delega a persistência e liberação dos recursos ao Memory.
 */
std::expected<void, Error>
Storage::close(){
    
    auto memory_r     = memory.close();
    auto identifier_r = identifier.close();

    initialized = false;

    if (!memory_r)
        return std::unexpected(memory_r.error());

    if (!identifier_r)
        return std::unexpected(identifier_r.error());

    return {};
}

}