#pragma once

#include "files.hpp"
#include <algorithm>
#include <unordered_map>


/*
 * Memória (Memory)
 * Entidade que controla a memória disponibilizada ao motor.
 *
 * - Os buffers internos limita apenas a capacidade de RAM para 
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
    struct Cache {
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
    static constexpr size_t PAGE_BUFFER_SIZE       = 27 * 1024 * 1024;
    static constexpr size_t DICTIONARY_BUFFER_SIZE = 3 * 1024 * 1024;

    static constexpr size_t PAGE_BUFFER_CAPACITY       = PAGE_BUFFER_SIZE / sizeof(Page);
    static constexpr size_t DICTIONARY_BUFFER_CAPACITY = DICTIONARY_BUFFER_SIZE / sizeof(Dictionary);
        
    // [Controle]: Desocupação de dados da memória.
    Buffer<uint64_t, Page>::iterator       victim_page();
    Buffer<uint64_t, Dictionary>::iterator victim_dict();

    std::expected<void, StorageError> evict_page();
    std::expected<void, StorageError> evict_dict();

public:
    explicit Memory(const std::filesystem::path& directory);
    std::expected<void, StorageError> initialize();

    // [Acesso]: Manipulação de páginas e dicionários.
    std::expected<Page*, StorageError>       
    get_page(uint64_t page_id);

    std::expected<Dictionary*, StorageError> 
    get_dict(uint16_t block_id, uint64_t dict_id);

    std::expected<Page*, StorageError> find_page(uint64_t key);

    // [Controle]: Inserção de páginas e dicionários na memória.
    std::expected<Page*, StorageError>       
    insert_page(Page page);

    std::expected<Dictionary*, StorageError> 
    insert_dict(Dictionary dict);

    // [Controle]: Marcação de dados que devem ser persistidos.
    void mark_page(uint64_t page_id);
    void mark_dict(uint16_t block_id, uint64_t dict_id);

    // [Remoção]: Exclusão de páginas e dicionários do disco.
    std::expected<void, StorageError> 
    remove_page(uint64_t page_id);

    std::expected<void, StorageError> 
    remove_dict(uint16_t block_id, uint64_t dict_id);

    std::expected<void, StorageError> close();

    // [Acesso]: Leitura de metadados.
    size_t used_memory() const;
    size_t page_count() const;
    size_t dict_count() const;
};
