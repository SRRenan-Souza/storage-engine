#pragma once

#include <algorithm>
#include <unordered_map>

#include "arch/files.hpp"
#include "error/failures.hpp"

namespace Engine{

/*
 * Gerenciador de Memória (Memory)
 * Entidade responsável pelo gerenciamento da memória disponibilizada
 * ao motor de armazenamento.
 *
 * - Controla os buffers destinados ao carregamento temporário de
 *   páginas e dicionários provenientes do disco.
 *
 * - Limita a quantidade de páginas e dicionários mantidos
 *   simultaneamente em memória, respeitando a capacidade definida
 *   para os buffers.
 *
 * - Coordena o carregamento, a remoção e a persistência dos dados
 *   em conjunto com o Gerenciador de Arquivos (FileManager).
 *
 * - Gerencia a substituição de elementos nos buffers, garantindo
 *   que alterações pendentes sejam persistidas antes da remoção.
 *
 */
class Memory{
public:
    // Conteúdo temporário carregado na memória.
    template <typename T>
    struct Cache{
        T object;
        bool dirty = false;
        uint64_t last_access = 0;

        bool is_dirty() const { return dirty; }
    };

    // Contador de acessos à memória (Política LRU).
    uint64_t page_access = 0;
    uint64_t dict_access = 0;

    // Imagem física da memória.
    template <typename K, typename V>
    using Buffer = std::unordered_map<K, Cache<V>>;

private:
    bool initialized = false;
    FileManager file_manager;

    Buffer<uint64_t, Page> pages;
    Buffer<uint64_t, Dictionary> dictionaries;

    // Capacidade de memória para processamento dos dados.
    static constexpr size_t MEMORY_BUDGET    = 30 * 1024 * 1024;
    static constexpr size_t PAGE_RATIO       = 90;
    static constexpr size_t DICTIONARY_RATIO = 10;

    static constexpr size_t PAGE_BUFFER_SIZE       = MEMORY_BUDGET * PAGE_RATIO / 100;
    static constexpr size_t DICTIONARY_BUFFER_SIZE = MEMORY_BUDGET * DICTIONARY_RATIO / 100;

    static constexpr size_t PAGE_BUFFER_CAPACITY       = PAGE_BUFFER_SIZE / sizeof(Cache<Page>);
    static constexpr size_t DICTIONARY_BUFFER_CAPACITY = DICTIONARY_BUFFER_SIZE / sizeof(Cache<Dictionary>);

    // Desocupação de dados da memória.
    Buffer<uint64_t, Page>::iterator       victim_page();
    Buffer<uint64_t, Dictionary>::iterator victim_dict();

    std::expected<void, Error> evict_page();
    std::expected<void, Error> evict_dict();

    // Marcação de modificações não persistidas.
    void mark_page(uint64_t page_id);
    void mark_dict(uint64_t composed_key);


    // Busca de páginas alocadas na memória.
    std::expected<Page*, Error>
    find_page(uint64_t page_id);

    // Inserção de dados na memória.
    std::expected<Page*, Error>       
    insert_page(Page page);

    std::expected<Dictionary*, Error> 
    insert_dict(Dictionary dict);

    // Persistência de dados no disco.
    std::expected<void, Error>
    store_page(Page page);


public:
    explicit Memory(const std::filesystem::path& directory);
    std::expected<void, Error> initialize();

    // Manipulação de páginas e dicionários.
    std::expected<Page*, Error>
    get_page(uint64_t key);

    std::expected<Dictionary*, Error>
    get_dict(uint64_t key);

    // Associação de páginas e dicionários.
    std::expected<Page*, Error>
    create_index(Page page, uint64_t key);

    std::expected<Page*, Error>
    associate_index(Page page, uint64_t key);

    std::expected<void, Error>
    disassociate_index(const Page& page, uint64_t key);

    std::expected<void, Error>
    discard_index(Page& page, uint64_t key);


    // Atualização das referências nos índices.
    std::expected<void, Error>
    split_index(uint64_t key, Page lower, Page upper);

    std::expected<void, Error>
    refresh_index(const Page& page, uint64_t key);

    // Marcação de modificações não persistidas.
    void mark_dirty(Page& page);
    void mark_dirty(Dictionary& dict);

    // Exclusão de páginas e dicionários do disco.
    std::expected<void, Error>
    remove_page(Page& page);

    std::expected<void, Error>
    remove_dict(Dictionary& dict);

    std::expected<void, Error> close();

    // Leitura de metadados.
    size_t used_memory() const;
    size_t page_count() const;
    size_t dict_count() const;
};

}