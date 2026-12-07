#include <algorithm>
#include <optional>
#include <utility>

#include "arch/memory.hpp"

namespace Engine{


/*
 * [Sincronização]
 *
 * Toda operação de índice ('create'/'associate'/'split'/'discard') 
 * trabalha com chaves e identificadores, nunca com ponteiros recebidos 
 * do chamador, assim impedindo endereçamentos inválidos.
 *
 * Etapas que podem falhar (inserção de mapas e remoção de arquivos) 
 * acontecem antes de qualquer alteração residente. A efetivação das
 * modificações das páginas e dicionários é sempre a última etapa.
 * 
 * Todo objeto alterado é marcado como 'dirty' dentro da própria 
 * operação que o alterou, permitindo sua identificação.
 *
 */


Memory::Memory(const std::filesystem::path& directory)
    : file_manager(directory){}


/*
 * Inicialização
 * Associa o gerenciador de arquivos ao diretório informado.
 */
std::expected<void, Error>
Memory::initialize(){
    return file_manager.initialize();
}


/*
 * Busca de dicionário
 * Resolve bloco e dicionário a partir da chave, retornando o cache
 * residente ou carregando do disco quando ausente.
 */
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



/*
 * Busca de página
 * Retorna a página residente atualizando LRU ou carrega 
 * do disco e insere no cache caso não esteja presente.
 * 
 */
std::expected<Page*, Error>
Memory::get_page(uint64_t key){

    auto dict_result = get_dict(key);

    if (!dict_result)
        return std::unexpected(dict_result.error());

    auto mapping = (*dict_result)->find_mapping(Dictionary::relative_key(key));

    if (!mapping)
        return std::unexpected(mapping.error());

    return find_page(mapping->page_id);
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


std::expected<Page*, Error>
Memory::insert_page(Page page){
    const uint64_t page_id = page.get_page_id();

    if (pages.contains(page_id))
        return std::unexpected(Error::DUPLICATED_PAGE);

    if (pages.size() >= PAGE_BUFFER_CAPACITY){
        if (auto result = evict_page(); !result)
            return std::unexpected(result.error());
    }

    auto [it, inserted] = pages.emplace(
        page_id,
        Cache<Page>{
            .object = std::move(page),
            .dirty = false,
            .last_access = ++page_access
        }
    );

    if (!inserted)
        return std::unexpected(Error::DUPLICATED_PAGE);

    return &it->second.object;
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

    if (!inserted)
        return std::unexpected(Error::DUPLICATED_DICTIONARY);

    return &it->second.object;
}


/*
 * Marcação de página e dicionários
 * Sinaliza que a objetos residente foi modificada 
 * e atualiza seu acesso.
 * 
 */
void Memory::mark_page(uint64_t page_id){
    auto it = pages.find(page_id);

    if (it != pages.end()){
        it->second.dirty = true;
        it->second.last_access = ++page_access;
    }
}

void Memory::mark_dict(uint64_t composed_key){
    auto it = dictionaries.find(composed_key);

    if (it != dictionaries.end()){
        it->second.dirty = true;
        it->second.last_access = ++dict_access;
    }
}

void Memory::mark_dirty(Page& page){
    mark_page(page.get_page_id());
}

void Memory::mark_dirty(Dictionary& dict){
    mark_dict(dict.composed_key());
}



/*
 * Vítima de página e dicionários
 * Localiza um objeto residente com menor 
 * contador de último acesso.
 * 
 */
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



/*
 * Evicção de páginas e dicionários
 * Remove objetos menos recentemente usada do cache,
 * persistindo-a antes caso esteja marcada como 'dirty'.
 * 
 */
std::expected<void, Error>
Memory::evict_page(){

    if (pages.empty())
        return {};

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

    if (dictionaries.empty())
        return {};

    auto it = victim_dict();

    if (it->second.dirty){
        if (auto result = file_manager.save_dict(it->second.object); !result)
            return result;
    }

    dictionaries.erase(it);
    return {};
}



/*
 * Substituição de páginas
 * Grava o conteúdo de uma página no cache, pelo identificador.
 * Se a página estiver residente, é sobrescrita no lugar; se tiver
 * sido evictada, é reinserida. Nos dois casos fica marcada como 'dirty'.
 */
std::expected<void, Error>
Memory::store_page(Page page){
    const uint64_t page_id = page.get_page_id();

    auto it = pages.find(page_id);

    if (it != pages.end()){
        it->second.object = std::move(page);
        it->second.dirty = true;
        it->second.last_access = ++page_access;
        return {};
    }

    auto inserted = insert_page(std::move(page));

    if (!inserted)
        return std::unexpected(inserted.error());

    mark_page(page_id);
    return {};
}



/*
 * Remoção de páginas e dicionários
 * Libera a região dos objetos no armazenamento e, em caso 
 * de sucesso, remove a entrada residente do cache.
 * 
 */
std::expected<void, Error>
Memory::remove_page(Page& page){

    const uint64_t page_id = page.get_page_id();

    // Em caso de falha a página permanece residente e intacta.
    if (auto result = file_manager.remove_page(page_id); !result)
        return std::unexpected(result.error());

    pages.erase(page_id);   // `page` deixa de ser válida.

    return {};
}

std::expected<void, Error>
Memory::remove_dict(Dictionary& dict){

    const uint64_t key = dict.composed_key();

    // Em caso de falha o dicionário permanece residente e intacto.
    if (auto result = file_manager.remove_dict(
            dict.get_block_id(), dict.get_dict_id()); !result)
        return std::unexpected(result.error());

    dictionaries.erase(key);   // `dict` deixa de ser válido.

    return {};
}


/*
 * Consumo estimado em memória
 * Calcula o tamanho total ocupado pelos 
 * caches de páginas e dicionários.
 */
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


/*
 * Criação de índice
 *
 * [Condição]: Primeiro dicionário.
 * Cria o dicionário, um mapa, e associa à página.
 *
 * - O limite do mapa é a chave do único registro na página.
 * 
 * - Insere a página e o dicionário no cache, com 'rollback'
 *   da página caso a inserção do dicionário falhe.
 *
 */
std::expected<Page*, Error>
Memory::create_index(Page page, uint64_t key){

    const uint64_t page_id = page.get_page_id();
    const uint16_t bound   = Dictionary::relative_key(page.max_key());

    Dictionary dict{
        Dictionary::resolve_block_id(key),
        Dictionary::resolve_dict_id(key)
    };

    // Inserção o novo mapa no dicionário criado.
    if (auto result = dict.insert_mapping(bound, page_id); !result)
        return std::unexpected(result.error());

    const uint64_t dict_key = dict.composed_key();

    // Inserção da página na memória.
    auto page_result = insert_page(std::move(page));

    if (!page_result)
        return std::unexpected(page_result.error());
        
    // Inserção do dicionário na memória.
    auto dict_result = insert_dict(std::move(dict));

    if (!dict_result){
        pages.erase(page_id); // Rollback da página.
        return std::unexpected(dict_result.error());
    }

    // Marcação das modificações.
    mark_page(page_id);
    mark_dict(dict_key);

    return *page_result;
}


/*
 * Associação de índice 
 *
 * [Condição]: Página em dicionário.
 * Mapeia uma nova página à um dicionário já existente resgatado,
 * ou da memória, ou do disco.
 *
 * - O limite do mapa é a maior chave relativa da página.
 * 
 * - Usada quando nenhum mapa cobre a chave, ou seja, a 
 *   chave está acima do último limite.
 * 
 */
std::expected<Page*, Error>
Memory::associate_index(Page page, uint64_t key){

    const uint64_t page_id = page.get_page_id();
    const uint16_t bound   = Dictionary::relative_key(page.max_key());

    // Recuperação do dicionário da memória ou disco.
    auto dict_result = get_dict(key);

    if (!dict_result)
        return std::unexpected(dict_result.error());

    Dictionary* dict = *dict_result;

    // O novo mapa é preparado em uma cópia.
    Dictionary dict_copy = *dict;

    if (auto result = dict_copy.insert_mapping(bound, page_id); !result)
        return std::unexpected(result.error());

    // Inserção da página na memória.
    auto page_result = insert_page(std::move(page));

    if (!page_result)
        return std::unexpected(page_result.error());

    // Propagação das modificações no dicionário.
    *dict = std::move(dict_copy);

    mark_page(page_id);
    mark_dict(dict->composed_key());

    return *page_result;
}


/*
 * Descarte de índices
 *
 * [Condição]: Dicionário vazio.
 * Remove o mapa, a página e, se ficar vazio, o dicionário.
 *
 * - Remove o mapa em uma cópia do dicionário antes de remover a página.
 * 
 * - Em caso de erro nas duas primeiras etapas, nada residente foi alterado.
 * 
 */
std::expected<void, Error>
Memory::discard_index(Page& page, uint64_t key){

    const uint64_t page_id = page.get_page_id();

    // Recuperação do dicionário da memória ou disco.
    auto dict_result = get_dict(key);

    if (!dict_result)
        return std::unexpected(dict_result.error());

    Dictionary* dict = *dict_result;

    // 1. O mapping sai de uma cópia do dicionário.
    Dictionary dict_copy = *dict;

    if (auto result = dict_copy.remove_mapping(page_id); !result)
        return std::unexpected(result.error());

    // 2. A página sai do disco e do cache; se falhar, o dicionário
    //    permanece intacto e a página continua mapeada.
    if (auto result = remove_page(page); !result)
        return result;

    // 3. Efetivação (não falha).
    *dict = std::move(dict_copy);
    mark_dict(dict->composed_key());

    // 4. Dicionário vazio não precisa existir.
    if (dict->is_empty())
        return remove_dict(*dict);

    return {};
}



/*
 * Divisão de índices
 *
 * [Condição]: Págia em dicionário.
 * Divide uma página em duas e atualiza os mappings correspondentes.
 *
 * - lower: nova página com a metade inferior; recebe um mapping novo cujo
 *          limite é a maior chave dela.
 * 
 * - upper: metade superior, com o id da página original; mantém o seu
 *          mapping, com o limite reajustado à sua maior chave, e
 *          substitui o conteúdo antigo.
 * 
 * - Prepara os mappings em uma cópia, insere 'lower' e substitui 'upper'
 *   fazendo 'rollback' de 'lower' se 'store_page' falhar.
 * 
 * - Efetiva o dicionário e marca 'lower', 'upper' e o dicionário como 'dirty'.
 * 
 */
std::expected<void, Error>
Memory::split_index(uint64_t key, Page lower, Page upper){

    const uint64_t lower_id = lower.get_page_id();
    const uint64_t upper_id = upper.get_page_id();

    // Limites calculados antes de as páginas serem movidas.
    const uint16_t lower_bound = Dictionary::relative_key(lower.max_key());
    const uint16_t upper_bound = Dictionary::relative_key(upper.max_key());

    auto dict_result = get_dict(key);

    if (!dict_result)
        return std::unexpected(dict_result.error());

    Dictionary* dict = *dict_result;

    // 1. Os dois mappings são preparados em uma cópia: o da metade inferior
    //    é criado e o da superior é reajustado ao seu conteúdo.
    Dictionary dict_copy = *dict;

    if (auto result = dict_copy.insert_mapping(lower_bound, lower_id); !result)
        return std::unexpected(result.error());

    if (auto result = dict_copy.update_upper_bound(upper_id, upper_bound); !result)
        return std::unexpected(result.error());

    // 2. A página nova entra no cache (pode evictar outra página).
    auto lower_result = insert_page(std::move(lower));

    if (!lower_result)
        return std::unexpected(lower_result.error());

    // 3. A original é substituída pelo id.
    if (auto result = store_page(std::move(upper)); !result){
        pages.erase(lower_id);   // Rollback: o dicionário ainda não mudou.
        return std::unexpected(result.error());
    }

    // 4. Efetivação (não falha): insert_page/store_page só evictam páginas.
    *dict = std::move(dict_copy);

    mark_page(lower_id);
    mark_page(upper_id);
    mark_dict(dict->composed_key());

    return {};
}



/*
 * Reajuste do limite
 *
 * 
 * Atualiza o 'upper_bound' do mapping de 'page' para sua maior chave atual.
 *
 * - O limite do mapping é a maior chave da página. Quando ela é removida, o
 *   limite passa a ser a segunda maior (e assim por diante); a faixa liberada
 *   passa a ser coberta pelo mapping seguinte.
 * - Só altera o dicionário (validação antes da escrita), e só o marca como
 *   dirty se o limite realmente mudou.
 * - Pré-condição: a página não está vazia.
 * 
 */
std::expected<void, Error>
Memory::refresh_index(const Page& page, uint64_t key){

    auto dict_result = get_dict(key);

    if (!dict_result)
        return std::unexpected(dict_result.error());

    Dictionary* dict = *dict_result;

    auto changed = dict->update_upper_bound(
        page.get_page_id(),
        Dictionary::relative_key(page.max_key())
    );

    if (!changed)
        return std::unexpected(changed.error());

    if (*changed)
        mark_dict(dict->composed_key());

    return {};
}


/*
 * Encerramento e persistência
 * Grava páginas 'dirty' antes dos dicionários 'dirty' e limpa os 
 * buffers apenas após todas as escritas concluírem sem erro.
 */
std::expected<void, Error>
Memory::close(){

    std::optional<Error> error;

    for (const auto& [page_id, cache] : pages){
        if (cache.is_dirty()){
            if (auto result = file_manager.save_page(cache.object); !result && !error)
                error = result.error();
        }
    }

    for (const auto& [composed_key, cache] : dictionaries){
        if (cache.is_dirty()){
            if (auto result = file_manager.save_dict(cache.object); !result && !error)
                error = result.error();
        }
    }

    // Liberação dos buffers.
    pages.clear();
    dictionaries.clear();

    if (error)
        return std::unexpected(*error);

    return {};
}
}

}