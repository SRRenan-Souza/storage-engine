#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace Engine{

/*
 * Tabela única de erros: nome, gravidade e mensagem.
 */
#define ERROR_TABLE(X)                                                 \
    /* Falhas à nível do motor. */                                     \
    X(PAGE_NOT_FOUND,         true,   "Página não encontrada.")         \
    X(DICTIONARY_NOT_FOUND,   false,  "Dicionário não encontrado.")     \
                                                                       \
    /* Falhas à nível da memória. */                                   \
    X(DUPLICATED_PAGE,        true,   "Página duplicada no cache.")     \
    X(DUPLICATED_MAPPING,     true,   "Mapeamento duplicado no cache.") \
    X(DUPLICATED_DICTIONARY,  true,   "Dicionário duplicado no cache.") \
                                                                       \
    /* Falhas à nível dos dicionários. */                              \
    X(DICTIONARY_FULL,        true,   "Dicionário cheio.")              \
    X(MAPPING_NOT_FOUND,      false,  "Mapeamento não encontrado.")     \
    X(INVALID_DICTIONARY,     true,   "Dicionário inválido.")           \
    X(INVALID_MAPPING,        true,   "Mapeamento inválido.")           \
                                                                       \
    /* Falhas à nível das páginas. */                                  \
    X(PAGE_FULL,              true,   "Página cheia.")                  \
    X(LARGE_RECORD,           true,   "Registro maior que a página.")   \
    X(RECORD_NOT_FOUND,       false,  "Registro não encontrado.")       \
    X(INVALID_PAGE,           true,   "Página inválida.")               \
    X(INVALID_RECORD,         true,   "Registro inválido.")             \
                                                                       \
    /* Falhas à nível dos arquivos. */                                 \
    X(FILE_NOT_FOUND,         true,   "Arquivo não encontrado.")        \
    X(INVALID_FILE_SIZE,      true,   "Tamanho de arquivo inválido.")   \
    X(FILE_ERROR,             true,   "Erro de arquivo.")               \
    X(CORRUPTED_FILE,         true,   "Arquivo corrompido.")            \
    X(READ_ERROR,             true,   "Erro de leitura.")               \
    X(WRITE_ERROR,            true,   "Erro de escrita.")               \
    X(DIRECTORY_ERROR,        true,   "Erro de diretório.")             \


enum class Error : uint8_t{
#define X(name, fatal, message) name,
    ERROR_TABLE(X)
#undef X
};


struct Diagnostic{
    std::string_view name;
    bool             fatal;
    std::string_view message;
};


constexpr Diagnostic error_info(Error error){

    switch (error){
#define X(name, fatal, message) \
        case Error::name: return {#name, fatal, message};
        ERROR_TABLE(X)
#undef X
    }
    return {"UNKNOWN", true, "erro desconhecido"};
}

// Tradução do nome.
constexpr std::string error_name(Error error){
    return std::string(error_info(error).name);
}

// Tradução da gravidade.
constexpr bool is_fatal(Error error){
    return error_info(error).fatal;
}

// Mensagem prefixada de diagnóstico.
inline std::string error_message(Error error){
    const Diagnostic info = error_info(error);
    return std::string(info.message);
}

}
