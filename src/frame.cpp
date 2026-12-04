#include <utility>

#include "frames.hpp"

/*
*  Construção
*  Cria um quadro a partir de uma página.
*/
Frame::Frame(Page page)
    : type(FrameType::PAGE),
      id(page.page_id()),
      dirty(false),
      data(std::move(page)) {}


/*
 *  Construção
 *  Cria um quadro a partir de um índice.
 */
Frame::Frame(Index index)
    : type(FrameType::INDEX),
      id(index.index_id()),
      dirty(false),
      data(std::move(index)) {}


/* 
 *  Acesso
 *  Retorna o identificador do objeto armazenado.
 */
uint64_t Frame::get_id() const {
    return id;
}

/* 
 *  Acesso
 *  Retorna o tipo do objeto armazenado.
 */
FrameType Frame::get_type() const {
    return type;
}

/* 
 *  Acesso
 *  Indica se o objeto foi modificado desde sua última
 */
bool Frame::is_dirty() const {
    return dirty;
}

/* 
 *  Controle
 *  Marca o objeto como modificado, indicando que suas
 *  alterações precisam ser persistidas.
 */
void Frame::mark_dirty() {
    dirty = true;
}

/* 
 *  Controle
 *  Marca o objeto como sincronizado com o armazenamento,
 *  removendo a indicação de alterações pendentes.
 */
void Frame::mark_clean() {
    dirty = false;
}

/* 
 *  Acesso
 *  Retorna uma referência mutável à página armazenada.
 */
Page& Frame::page() {
    return std::get<Page>(data);
}

/* 
 *  Acesso
 *  Retorna uma referência mutável ao índice armazenado.
 */
Index& Frame::index() {
    return std::get<Index>(data);
}

/* 
 *  Acesso
 *etorna uma referência constante à página armazenada.
 */
const Page& Frame::page() const {
    return std::get<Page>(data);
}

/* 
 *  Acesso
 *  Retorna uma referência constante ao índice armazenado.
 */
const Index& Frame::index() const {
    return std::get<Index>(data);
}
