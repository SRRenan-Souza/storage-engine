#pragma once

#include <algorithm>
#include <unordered_map>

#include "arch/files.hpp"
#include "error/failures.hpp"


namespace Engine{

/*
 * Memória (Memory)
 * Entidade que controla a memória disponibilizada ao motor.
 *
 * - Os buffers internos limitam apenas a capacidade de RAM para 
 *   carregar páginas e dicionários do disco, não o consumo real 
 *   das estruturas do programa. 
 * 
 * - A memória opera em consonância com um gerenciador de arquivos,
 *   solicitando o carregamento, remoção ou persistência de dados.
 * 
 */
class Memory{
public:
    // [Cache]: Conteúdo temporário carregado na memória.
    template <typename T>
    struct Cache{
        T object;
        bool dirty = false;
        uint64_t last_access = 0;

        bool is_dirty() const { return dirty; }
    };

    // [Controle]: Contador de acessos à memória (Política LRU).
    uint64_t page_access = 0;
    uint64_t dict_access = 0;

    // [Dados]: Imagem física da memória.
    template <typename K, typename V>
    using Buffer = std::unordered_map<K, Cache<V>>;

private:
    FileManager file_manager;

    Buffer<uint64_t, Page> pages;
    Buffer<uint64_t, Dictionary> dictionaries;

    // [Dados]: Capacidade de memória para processamento dos dados.
    static constexpr size_t MEMORY_BUDGET    = 30 * 1024 * 1024;
    static constexpr size_t PAGE_RATIO       = 90;
    static constexpr size_t DICTIONARY_RATIO = 10;

    static constexpr size_t PAGE_BUFFER_SIZE       = MEMORY_BUDGET * PAGE_RATIO / 100;
    static constexpr size_t DICTIONARY_BUFFER_SIZE = MEMORY_BUDGET * DICTIONARY_RATIO / 100;

    static constexpr size_t PAGE_BUFFER_CAPACITY       = PAGE_BUFFER_SIZE / sizeof(Cache<Page>);
    static constexpr size_t DICTIONARY_BUFFER_CAPACITY = DICTIONARY_BUFFER_SIZE / sizeof(Cache<Dictionary>);
            

    // [Controle]: Desocupação de dados da memória.
    Buffer<uint64_t, Page>::iterator       victim_page();
    Buffer<uint64_t, Dictionary>::iterator victim_dict();

    std::expected<void, Error> evict_page();
    std::expected<void, Error> evict_dict();

    // [Controle]: Busca de páginas alocadas na memória.
    std::expected<Page*, Error>
    find_page(uint64_t page_id);

    // [Controle]: Inserção de dados na memória.
    std::expected<Page*, Error>       
    insert_page(Page page);

    std::expected<Dictionary*, Error> 
    insert_dict(Dictionary dict);


public:
    explicit Memory(const std::filesystem::path& directory);
    std::expected<void, Error> initialize();

    // [Interface]: Manipulação de páginas e dicionários.
    std::expected<Page*, Error>
    get_page(uint64_t key);

    std::expected<Dictionary*, Error>
    get_dict(uint64_t key);

    // [Interface]: Associação de páginas e dicionários.
    std::expected<Page*, Error>
    create_index(Page page, uint64_t key);

    std::expected<Page*, Error>
    associate_index(Page page, uint64_t key);

    std::expected<void, Error>
    disassociate_index(const Page& page, uint64_t key);

    std::expected<void, Error>
    discard_index(Page& page, uint64_t key);

    // [Controle]: Marcação de dados que devem ser persistidos.
    void mark_dirty(Page& page);
    void mark_dirty(Dictionary& dict);

    // [Remoção]: Exclusão de páginas e dicionários do disco.
    std::expected<void, Error>
    remove_page(Page& page);

    std::expected<void, Error>
    remove_dict(Dictionary& dict);

    std::expected<void, Error> close();

    // [Acesso]: Leitura de metadados.
    size_t used_memory() const;
    size_t page_count() const;
    size_t dict_count() const;
};

}