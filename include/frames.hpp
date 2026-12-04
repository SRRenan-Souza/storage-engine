#pragma once

#include <cstdint>
#include <variant>

#include "pagination.hpp"
#include "indexing.hpp"


/*
 *  Identificação
 *  Define os tipos de objetos que podem ser armazenado em um quadro.
 *
 *  PAGE  - página de dados.
 *  INDEX - página de índice.
 *  SERIAL - páginas encadeadas.
 */
enum class FrameType {
    PAGE,
    INDEX
};


/*
 *  Quadro
 *  Representação de um objeto carregado na memória RAM.
 *
 *  type: tipo de objeto (PAGE, INDEX e SERIAL).
 *  id: identificador único do quadro.
 *  dirty: indicador de modificação do quadro.
 * 
 *  Um quadro encapsula o objeto, permitindo um tratamento uniforme.
 */
class Frame {
private:
    FrameType type;
    uint64_t id;
    bool dirty;

    std::variant<Page, Index> data;

public:
    explicit Frame(Page page);
    explicit Frame(Index index);

    uint64_t get_id() const;
    FrameType get_type() const;

    bool is_dirty() const;
    void mark_dirty();
    void mark_clean();

    Page& page();
    Index& index();

    const Page& page() const;
    const Index& index() const;
};
