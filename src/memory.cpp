#include "memory.hpp"
#include <utility>

/* [Inicialização] */

Memory::Memory(const std::filesystem::path& directory)
    : file_manager(directory){}


std::expected<void, StorageError>
Memory::initialize(){ 
    return file_manager.initialize(); 
}


// [Acesso e resolução]
std::expected<Page*, StorageError>
Memory::get_page(uint64_t page_id){

    // Verifica se a página já está residente.
    auto it = pages.find(page_id);

    if (it != pages.end()){
        it->second.last_access = ++page_access;
        return &it->second.object;
    }

    // Carrega a página do armazenamento.
    auto loaded = file_manager.load_page(page_id);

    if (!loaded){
        return std::unexpected(loaded.error());
    }
    return insert_page(std::move(*loaded));
}


std::expected<Dictionary*, StorageError>
Memory::get_dict(uint16_t block_id, uint64_t dict_id){

    const uint64_t key = Dictionary::composed_key(block_id, dict_id);

    // Verifica se o Dictionary já está residente.
    auto it = dictionaries.find(key);

    if (it != dictionaries.end()){
        it->second.last_access = ++dict_access;
        return &it->second.object;
    }

    // Carrega o Dictionary do armazenamento.
    auto loaded = file_manager.load_dict(block_id, dict_id);

    if (!loaded){
        return std::unexpected(loaded.error());
    }
    return insert_dict(std::move(*loaded));
}


std::expected<Page*, StorageError>
Memory::find_page(uint64_t key){
    
    const uint16_t block_id = Dictionary::resolve_block_id(key);
    const uint64_t dict_id  = Dictionary::resolve_dict_id(key);
    const uint16_t relative = Dictionary::relative_key(key);

    // Obtém o Dictionary, carregando-o se necessário.
    auto dict_result = get_dict(block_id, dict_id);

    if (!dict_result){
        return std::unexpected(dict_result.error());
    }
    const Dictionary& dict = **dict_result;

    // Procura o intervalo correspondente à chave.
    for (uint16_t i = 0; i < Dictionary::MAX_ENTRIES; ++i){

        if (dict.is_occupied(i)){
            auto entry = dict.read_mapping(i);

            if (!entry)
                return std::unexpected(entry.error());

            if (entry->upper_bound >= relative)
                return get_page(entry->page_id);
        }
    }
    return std::unexpected(StorageError::MAPPING_NOT_FOUND);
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


std::expected<void, StorageError>
Memory::evict_page(){

    auto it = victim_page();

    if (it->second.dirty){
        if (auto result = file_manager.save_page(it->second.object); !result)
            return result;
    }

    pages.erase(it);
    return {};
}


std::expected<void, StorageError>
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
std::expected<Page*, StorageError>
Memory::insert_page(Page page){
    const uint64_t page_id = page.get_page_id();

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
        return std::unexpected(StorageError::DUPLICATED_PAGE);

    return &inserted_it->second.object;
}


std::expected<Dictionary*, StorageError>
Memory::insert_dict(Dictionary dict){

    const uint64_t key = dict.composed_key();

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
    /* VER OS DUPLICADOS */
    if (!inserted){
        return std::unexpected(StorageError::DUPLICATED_DICTIONARY);
    }

    return &it->second.object;
}


// [Controle de modificações]
void Memory::mark_page(uint64_t page_id){
    auto it = pages.find(page_id);

    if (it != pages.end()){
        it->second.dirty = true;
        it->second.last_access = ++page_access;
    }
}

void Memory::mark_dict(uint16_t block_id, uint64_t dict_id){
    const uint64_t key = Dictionary::composed_key(block_id, dict_id);

    auto it = dictionaries.find(key);

    if (it != dictionaries.end()){
        it->second.dirty = true;
        it->second.last_access = ++dict_access;
    }
}

// [Remoção]
std::expected<void, StorageError>
Memory::remove_page(uint64_t page_id){
    auto result = file_manager.remove_page(page_id);

    if (!result)
        return std::unexpected(result.error());

    pages.erase(page_id);

    return {};
}

std::expected<void, StorageError>
Memory::remove_dict(uint16_t block_id, uint64_t dict_id){
    auto result = file_manager.remove_dict(block_id, dict_id);

    if (!result)
        return std::unexpected(result.error());

    dictionaries.erase(Dictionary::composed_key(block_id, dict_id));

    return {};
}


// [Persistência e encerramento]
std::expected<void, StorageError>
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
size_t Memory::used_memory() const{
    return pages.size() * sizeof(Page)
         + dictionaries.size() * sizeof(Dictionary);
}

size_t Memory::page_count() const{
    return pages.size();
}

size_t Memory::dict_count() const{
    return dictionaries.size();
}
