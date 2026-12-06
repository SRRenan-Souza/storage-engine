#include <utility>

#include "arch/storage.hpp"

namespace Engine{
    
/*
 *  Construtor
 *  Inicializa o gerenciador de memória com o diretório de dados.
 */
Storage::Storage(const std::filesystem::path& directory)
    : memory(directory),
      identifier(directory){}

/*
 *  Inicialização
 *  Delega a inicialização dos recursos ao Memory.
 */
std::expected<void, Error>
Storage::initialize(){

    if (auto result = memory.initialize(); !result)
        return result;

    if (auto result = identifier.initialize(); !result)
        return result;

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
 * Inserção
 * Localiza a página e solicita a inserção do registro.
 */
std::expected<void, Error>
Storage::put(uint64_t key, const std::string& value){

    auto page_result = memory.get_page(key);

    if (page_result){

        Page& page = **page_result;
        Record record{key, value};

        // Tenta inserir normalmente.
        if (auto result = page.insert_record(record); result){

            memory.mark_dirty(page);
            return {};
        }
        else if (result.error() != Error::PAGE_FULL){
            return result;
        }

        // A página está cheia: prepara o split.
        auto split_result = page.split(record);

        if (!split_result)
            return std::unexpected(split_result.error());

        Page& original   = split_result->first;
        Page& split_page = split_result->second;

        // Gera o identificador da nova página.
        auto id_result = identifier.allocate_id();

        if (!id_result)
            return std::unexpected(id_result.error());

        const uint64_t split_id = *id_result;
        split_page.set_page_id(split_id);

        // Associa a nova página ao intervalo inferior.
        auto associated = memory.associate_index(
            std::move(split_page), key);

        if (!associated){
            identifier.release_id(split_id);
            return std::unexpected(associated.error());
        }

        // Atualiza a página original residente.
        page = std::move(original);
        memory.mark_dirty(page);
        
        return {};
    }

    switch (page_result.error()){

        // Existe um dicionário, mas o registro não está mapeado.
        case Error::MAPPING_NOT_FOUND:{
            auto id_result = identifier.allocate_id();

            if (!id_result)
                return std::unexpected(id_result.error());

            // Armazena o identificador gerado.
            const uint64_t page_id = *id_result;

            // Cria um novo registro.
            Page page{page_id};
            Record record{key, value};

            // Insere um registro na página.
            if (auto result = page.insert_record(record); !result){
                identifier.release_id(page_id);
                return std::unexpected(result.error());
            }
            
            // Mapeia o registro no próprio dicionário.
            auto associated = memory.associate_index(std::move(page), key);

            if (!associated){
                identifier.release_id(page_id);
                return std::unexpected(associated.error());
            }
            return {};
        }

        // Não existe nem dicionário, nem mapeamento do registro.
        case Error::DICTIONARY_NOT_FOUND:{

            auto id_result = identifier.allocate_id();

            if (!id_result)
                return std::unexpected(id_result.error());

            // Armazena o identificador gerado.
            const uint64_t page_id = *id_result;

            // Cria um novo registro.
            Page page{page_id};
            Record record{key, value};

            // Insere um registro na página.
            if (auto result = page.insert_record(record); !result){
                identifier.release_id(page_id);
                return std::unexpected(result.error());
            }

            // Cria um dicionário e mapeia o registro.
            auto created = memory.create_index(std::move(page), key);

            if (!created){
                identifier.release_id(page_id);
                return std::unexpected(created.error());
            }
            return {};
        }

        default:
            return std::unexpected(page_result.error());
    }
}


/*
 * Remoção
 * Remove o registro e atualiza o estado da página e do dicionário.
 */
std::expected<void, Error>
Storage::remove(uint64_t key){

    // Localiza a página correspondente à chave.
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

    // Prepara uma cópia da página.
    Page& page = **page_result;
    Page page_copy = page;

    const uint64_t page_id = page.get_page_id();

    // Remove o registro.
    if (auto result = page.remove_record(key); !result)
        return result;

    // Remove o mapeamento da chave.
    if (auto result = memory.disassociate_index(page, key); !result){
        page = std::move(page_copy);
        return result;
    }

    // Descarta o dicionários e páginas vazias.
    if (page.is_empty()){

        if (auto result = memory.discard_index(page, key); !result){
            page = std::move(page_copy);
            memory.mark_dirty(page);
            return result;
        }
        identifier.release_id(page_id);
    }
    else {
        memory.mark_dirty(page);
    }

    return {};
}

/*
 *  Delega a persistência e liber
 *  Encerramentoação dos recursos ao Memory.
 */
std::expected<void, Error>
Storage::close(){
    return memory.close();
}

}