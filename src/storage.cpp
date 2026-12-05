#include "storage.hpp"
#include <utility>

/*
 *  Construtor
 *  Inicializa o gerenciador de memória com o diretório de dados.
 */
Storage::Storage(const std::filesystem::path& directory)
    : memory(directory){}


/*
 *  Inicialização
 *  Delega a inicialização dos recursos ao Memory.
 */
std::expected<void, StorageError>
Storage::initialize(){
    return memory.initialize();
}


/*
 *  Leitura
 *  Localiza a página e solicita o registro pela chave.
 */
std::expected<Record, StorageError>
Storage::get(uint64_t key){
    auto page_result = memory.find_page(key);

    if (!page_result)
        return std::unexpected(page_result.error());

    Page& page = **page_result;

    return page.get_record(key);
}


/*
 *  Inserção
 *  Localiza a página e solicita a inserção do registro.
 */
std::expected<void, StorageError>
Storage::put(uint64_t key, const std::string& value){
    auto page_result = memory.find_page(key);

    if (page_result){
        Page& page = **page_result;
        Record record{key, value};

        if (auto result = page.insert_record(record); !result)
            return result;

        memory.mark_page(page.get_page_id());
        return {};
    }

    switch (page_result.error()){

        case StorageError::MAPPING_NOT_FOUND:
            // TODO: Criar página e associar ao
            // dicionário existente.
            break;

        case StorageError::DICTIONARY_NOT_FOUND:
            // TODO: Criar dicionário, página e associação.
            break;

        default:
            return std::unexpected(page_result.error());
    }
    return {};
}


/*
 *  Remoção
 *  Remove o registro e atualiza o estado da página e do dicionário.
 */
std::expected<void, StorageError>
Storage::remove(uint64_t key){
    auto page_result = memory.find_page(key);

    if (!page_result)
        return std::unexpected(page_result.error());

    Page& page = **page_result;
    const uint64_t page_id = page.get_page_id();

    const uint16_t block_id = Dictionary::resolve_block_id(key);
    const uint64_t dict_id  = Dictionary::resolve_dict_id(key);

    auto dict_result = memory.get_dict(block_id, dict_id);

    if (!dict_result)
        return std::unexpected(dict_result.error());

    Dictionary& dict = **dict_result;

    // Remove o registro da página.
    if (auto result = page.remove_record(key); !result)
        return result;

    memory.mark_page(page_id);

    // Remove o mapeamento do dicionário.
    if (auto result = dict.remove_mapping(key, page_id); !result)
        return result;

    memory.mark_dict(block_id, dict_id);

    // Avaliações independentes.
    if (page.is_empty()){
        if (auto result = memory.remove_page(page_id); !result)
            return result;
    }

    if (dict.is_empty()){
        if (auto result = memory.remove_dict(block_id, dict_id); !result)
            return result;
    }

    return {};
}

/*
 *  Encerramento
 *  Delega a persistência e liberação dos recursos ao Memory.
 */
std::expected<void, StorageError>
Storage::close(){
    return memory.close();
}
