#include <utility>

#include "arch/memory.hpp"

namespace Engine{

/* [Inicialização] */
Memory::Memory(const std::filesystem::path& directory)
    : file_manager(directory){}


std::expected<void, Error>
Memory::initialize(){ 
    return file_manager.initialize(); 
}


std::expected<Page*, Error>
Memory::find_page(uint64_t page_id){

    // Verifica se a página já está residente.
    auto it = pages.find(page_id);

    if (it != pages.end()){
        it->second.last_access = ++page_access;
        return &it->second.object;
    }

    // Carrega a página do armazenamento.
    auto loaded = file_manager.load_page(page_id);

    if (!loaded)
        return std::unexpected(loaded.error());

    return insert_page(std::move(*loaded));
}


std::expected<Dictionary*, Error>
Memory::get_dict(uint64_t key){

    const uint16_t block_id = Dictionary::resolve_block_id(key);
    const uint32_t dict_id  = Dictionary::resolve_dict_id(key);

    const uint64_t composed_key =
        Dictionary::composed_key(block_id, dict_id);

    // Verifica se o Dictionary já está residente.
    auto it = dictionaries.find(composed_key);

    if (it != dictionaries.end()){
        it->second.last_access = ++dict_access;
        return &it->second.object;
    }

    // Carrega o Dictionary do armazenamento.
    auto loaded = file_manager.load_dict(block_id, dict_id);

    if (!loaded)
        return std::unexpected(loaded.error());

    return insert_dict(std::move(*loaded));
}


std::expected<Page*, Error>
Memory::get_page(uint64_t key){

    const uint16_t relative = Dictionary::relative_key(key);

    // Obtém o Dictionary correspondente.
    auto dict_result = get_dict(key);

    if (!dict_result)
        return std::unexpected(dict_result.error());

    const Dictionary& dict = **dict_result;

    // Procura o intervalo correspondente à chave.
    const uint16_t count = dict.get_mapping_count();

    for (uint16_t i = 0; i < count; ++i){

        auto entry = dict.read_mapping(i);

        if (!entry)
            return std::unexpected(entry.error());

        if (entry->upper_bound >= relative)
            return find_page(entry->page_id);
    }

    return std::unexpected(Error::MAPPING_NOT_FOUND);
}



Memory::Buffer<uint64_t, Page>::iterator 
Memory::victim_page(){
    return std::min_element(
        pages.begin(), pages.end(),
        [](const auto& a, const auto& b) {
            return a.second.last_access < b.second.last_access;
        }
    );
}


Memory::Buffer<uint64_t, Dictionary>::iterator 
Memory::victim_dict(){
    return std::min_element(
        dictionaries.begin(), dictionaries.end(),
        [](const auto& a, const auto& b) {
            return a.second.last_access < b.second.last_access;
        }
    );
}


std::expected<void, Error>
Memory::evict_page(){

    auto it = victim_page();

    if (it->second.dirty){
        if (auto result = file_manager.save_page(it->second.object); !result)
            return result;
    }

    pages.erase(it);
    return {};
}


std::expected<void, Error>
Memory::evict_dict(){
    
    auto it = victim_dict();

    if (it->second.dirty){
        if (auto result = file_manager.save_dict(it->second.object); !result)
            return result;
    }

    dictionaries.erase(it);
    return {};
}



// [Inserção]
std::expected<Page*, Error>
Memory::insert_page(Page page){
    const uint64_t page_id = page.get_page_id();

    if (pages.contains(page_id))
        return std::unexpected(Error::DUPLICATED_PAGE);

    if (pages.size() >= PAGE_BUFFER_CAPACITY){
        if (auto result = evict_page(); !result)
            return std::unexpected(result.error());
    }

    auto [inserted_it, inserted] = pages.emplace(
        page_id,
        Cache<Page>{
            .object = std::move(page),
            .dirty = false,
            .last_access = ++page_access
        }
    );

    if (!inserted)
        return std::unexpected(Error::DUPLICATED_PAGE);

    return &inserted_it->second.object;
}


std::expected<Dictionary*, Error>
Memory::insert_dict(Dictionary dict){

    const uint64_t key = dict.composed_key();

    if (dictionaries.contains(key))
        return std::unexpected(Error::DUPLICATED_DICTIONARY);

    if (dictionaries.size() >= DICTIONARY_BUFFER_CAPACITY){
        if (auto result = evict_dict(); !result)
            return std::unexpected(result.error());
    }

    auto [it, inserted] = dictionaries.emplace(
        key,
        Cache<Dictionary>{
            .object = std::move(dict),
            .dirty = false,
            .last_access = ++dict_access
        }
    );

    if (!inserted){
        return std::unexpected(Error::DUPLICATED_DICTIONARY);
    }

    return &it->second.object;
}



// Controle de modificações
void Memory::mark_dirty(Page& page){

    auto it = pages.find(page.get_page_id());
    if (it != pages.end()){
        it->second.dirty = true;
        it->second.last_access = ++page_access;
    }
}


void Memory::mark_dirty(Dictionary& dict){

    auto it = dictionaries.find(dict.composed_key());
    if (it != dictionaries.end()){
        it->second.dirty = true;
        it->second.last_access = ++dict_access;
    }
}



std::expected<void, Error>
Memory::remove_page(Page& page){

    const uint64_t page_id = page.get_page_id();

    auto result = file_manager.remove_page(page_id);
    if (!result)
        return std::unexpected(result.error());

    pages.erase(page_id);

    return {};
}


std::expected<void, Error>
Memory::remove_dict(Dictionary& dict){

    const uint64_t key = dict.composed_key();

    auto result = file_manager.remove_dict(
        dict.get_block_id(),
        dict.get_dict_id()
    );

    if (!result)
        return std::unexpected(result.error());

    dictionaries.erase(key);

    return {};
}



// [Persistência e encerramento]
std::expected<void, Error>
Memory::close(){

    // Persiste as páginas modificadas.
    for (const auto& [page_id, cache] : pages){
        if (cache.is_dirty()){
    
            auto result = file_manager.save_page(cache.object);
            if (!result){
                return std::unexpected(result.error());
            }
        }
    }

    // Persiste os Dictionaries modificados.
    for (const auto& [composed_key, cache] : dictionaries){
        if (cache.is_dirty()){
        
            auto result = file_manager.save_dict(cache.object);
            if (!result){
                return std::unexpected(result.error());
            }
        }
    }
    // Libera os buffers somente após todas as gravações.
    pages.clear();
    dictionaries.clear();

    return{};
}

// [Informação]
size_t Memory::used_memory() const {
    return pages.size() * sizeof(Cache<Page>)
         + dictionaries.size() * sizeof(Cache<Dictionary>);
}

size_t Memory::page_count() const{
    return pages.size();
}

size_t Memory::dict_count() const{
    return dictionaries.size();
}



std::expected<Page*, Error>
Memory::create_index(Page page, uint64_t key){

    const uint64_t page_id = page.get_page_id();

    // Cria o dicionário e prepara o primeiro mapa.
    const uint16_t block_id = Dictionary::resolve_block_id(key);
    const uint32_t dict_id  = Dictionary::resolve_dict_id(key);

    Dictionary dict{block_id, dict_id};

    if (auto result = dict.insert_mapping(key, page_id); !result)
        return std::unexpected(result.error());

    // Insere a página na memória.
    auto page_result = insert_page(std::move(page));

    if (!page_result)
        return std::unexpected(page_result.error());

    // Insere o dicionário na memória.
    auto dict_result = insert_dict(std::move(dict));

    if (!dict_result){
        // Rollback da página.
        pages.erase(page_id);
        return std::unexpected(dict_result.error());
    }

    mark_dirty(**page_result);
    mark_dirty(**dict_result);

    return *page_result;
}



std::expected<Page*, Error>
Memory::associate_index(Page page, uint64_t key){

    // Recupera o dicionário existente.
    auto dict_result = get_dict(key);

    if (!dict_result)
        return std::unexpected(dict_result.error());

    // Prepara o novo mapa em uma cópia.
    Dictionary* dict = *dict_result;
    Dictionary  dict_copy = *dict;

    const uint64_t page_id = page.get_page_id();

    if (auto result = dict_copy.insert_mapping(key, page_id); !result)
        return std::unexpected(result.error());

    // Insere a página na memória.
    auto page_result = insert_page(std::move(page));

    if (!page_result)
        return std::unexpected(page_result.error());

    // Atualiza o dicionário.
    *dict = std::move(dict_copy);

    mark_dirty(**page_result);
    mark_dirty(*dict);

    return *page_result;
}


std::expected<void, Error>
Memory::disassociate_index(const Page& page, uint64_t key){

    const uint64_t page_id = page.get_page_id();

    // Recupera o dicionário existente.
    auto dict_result = get_dict(key);

    if (!dict_result)
        return std::unexpected(dict_result.error());

    // Prepara o mapa antigo em uma cópia.
    Dictionary* dict = *dict_result;
    Dictionary dict_copy = *dict;

    if (auto result = dict_copy.remove_mapping(key, page_id); !result)
        return std::unexpected(result.error());

    // Atualiza o dicionário.
    *dict = std::move(dict_copy);

    mark_dirty(*dict);

    return {};
}


/*
 * Descarte do índice
 * Remove a página vazia e o dicionário, caso também esteja vazio.
 */
std::expected<void, Error>
Memory::discard_index(Page& page, uint64_t key){

    const uint64_t page_id = page.get_page_id();

    // Recupera o dicionário existente.
    auto dict_result = get_dict(key);

    if (!dict_result)
        return std::unexpected(dict_result.error());

    Dictionary* dict = *dict_result;

    // Prepara o dicionário para rollback.
    const bool discard_dict = dict->is_empty();
    Dictionary dict_copy = *dict;

    // Restaura o mapeamento na cópia.
    if (auto result = dict_copy.insert_mapping(key, page_id); !result)
        return std::unexpected(result.error());

    // Remove o dicionário caso esteja vazio.
    if (discard_dict){
        if (auto result = remove_dict(*dict); !result){

            // Rollback do mapa.
            *dict = std::move(dict_copy);
            mark_dirty(*dict);

            return result;
        }
    }

    // Remove a página.
    if (auto result = remove_page(page); !result){

        // Rollback do dicionário.
        if (discard_dict){
            auto restore_result = insert_dict(std::move(dict_copy));

            if (!restore_result)
                return std::unexpected(restore_result.error());

            mark_dirty(**restore_result);
        }
        else {
            *dict = std::move(dict_copy);
            mark_dirty(*dict);
        }

        return result;
    }
    return {};
}

}