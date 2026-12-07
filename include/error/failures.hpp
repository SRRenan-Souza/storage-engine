#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace Engine{

/*
 * Etapa do processamento em que o erro ocorre.
 */
enum class Stage : uint8_t{
    ENGINE,
    MEMORY,
    DICTIONARY,
    PAGE,
    FILE
};

/*
 * Tabela única de erros: nome, etapa, gravidade, prefixo e mensagem.
 *
 * fatal = true  : falha que vira resposta "error" com a mensagem da tabela.
 * fatal = false : resultado esperado (registro/mapeamento/dicionário ausente),
 *                 convertido para "not_found".
 *
 *   nome                   etapa                fatal  prefixo       mensagem
 */
#define ERROR_TABLE(X)                                                       \
    /* Falhas à nível do motor. */                                           \
    X(PAGE_NOT_FOUND,        Stage::ENGINE,      true,  "PAGINA",     "Página não encontrada")      \
    X(DICTIONARY_NOT_FOUND,  Stage::ENGINE,      false, "DICIONARIO", "Dicionário não encontrado")  \
                                                                             \
    /* Falhas à nível da memória. */                                         \
    X(DUPLICATED_PAGE,       Stage::MEMORY,      true,  "MEMORIA",    "Página duplicada no cache")  \
    X(DUPLICATED_MAPPING,    Stage::MEMORY,      true,  "MEMORIA",    "Mapeamento duplicado no cache") \
    X(DUPLICATED_DICTIONARY, Stage::MEMORY,      true,  "MEMORIA",    "Dicionário duplicado no cache") \
                                                                             \
    /* Falhas à nível dos dicionários. */                                    \
    X(DICTIONARY_FULL,       Stage::DICTIONARY,  true,  "DICIONARIO", "Dicionário cheio")           \
    X(MAPPING_NOT_FOUND,     Stage::DICTIONARY,  false, "DICIONARIO", "Mapeamento não encontrado")  \
    X(INVALID_DICTIONARY,    Stage::DICTIONARY,  true,  "DICIONARIO", "Dicionário inválido")        \
    X(INVALID_MAPPING,       Stage::DICTIONARY,  true,  "DICIONARIO", "Mapeamento inválido")        \
                                                                             \
    /* Falhas à nível das páginas. */                                        \
    X(PAGE_FULL,             Stage::PAGE,        true,  "PAGINA",     "Página cheia")               \
    X(LARGE_RECORD,          Stage::PAGE,        true,  "REGISTRO",   "Registro maior que a página") \
    X(RECORD_NOT_FOUND,      Stage::PAGE,        false, "REGISTRO",   "Registro não encontrado")    \
    X(INVALID_PAGE,          Stage::PAGE,        true,  "PAGINA",     "Página inválida")             \
    X(INVALID_RECORD,        Stage::PAGE,        true,  "REGISTRO",   "Registro inválido")           \
                                                                             \
    /* Falhas à nível dos arquivos. */                                       \
    X(FILE_NOT_FOUND,        Stage::FILE,        true,  "ARQUIVO",    "Arquivo não encontrado")      \
    X(INVALID_FILE_SIZE,     Stage::FILE,        true,  "ARQUIVO",    "Tamanho de arquivo inválido") \
    X(FILE_ERROR,            Stage::FILE,        true,  "ARQUIVO",    "Erro de arquivo")             \
    X(CORRUPTED_FILE,        Stage::FILE,        true,  "ARQUIVO",    "Arquivo corrompido")          \
    X(READ_ERROR,            Stage::FILE,        true,  "ARQUIVO",    "Erro de leitura")             \
    X(WRITE_ERROR,           Stage::FILE,        true,  "ARQUIVO",    "Erro de escrita")             \
    X(DIRECTORY_ERROR,       Stage::FILE,        true,  "ARQUIVO",    "Erro de diretório")


enum class Error : uint8_t{
#define X(name, stage, fatal, prefix, message) name,
    ERROR_TABLE(X)
#undef X
};


struct ErrorInfo{
    std::string_view name;
    Stage            stage;
    bool             fatal;
    std::string_view prefix;
    std::string_view message;
};


constexpr ErrorInfo error_info(Error error){

    switch (error){
#define X(name, stage, fatal, prefix, message) \
        case Error::name: return {#name, stage, fatal, prefix, message};
        ERROR_TABLE(X)
#undef X
    }

    // Valor fora do enum: tratado como falha fatal.
    return {
        "UNKNOWN_STORAGE_ERROR",
        Stage::ENGINE,
        true,
        "DESCONHECIDO",
        "erro desconhecido"
    };
}


constexpr std::string error_name(Error error){
    return std::string(error_info(error).name);
}

constexpr Stage error_stage(Error error){
    return error_info(error).stage;
}

constexpr bool is_fatal(Error error){
    return error_info(error).fatal;
}

constexpr std::string_view stage_name(Stage stage){

    switch (stage){
        case Stage::ENGINE:     return "ENGINE";
        case Stage::MEMORY:     return "MEMORY";
        case Stage::DICTIONARY: return "DICTIONARY";
        case Stage::PAGE:       return "PAGE";
        case Stage::FILE:       return "FILE";
    }

    return "UNKNOWN";
}

// Mensagem prefixada usada na saída: "PREFIXO: mensagem".
inline std::string error_message(Error error){

    const ErrorInfo info = error_info(error);

    return std::string(info.prefix) + ": " + std::string(info.message);
}

// Descrição para diagnóstico: "NOME (ETAPA): mensagem".
inline std::string describe(Error error){

    const ErrorInfo info = error_info(error);

    return std::string(info.name) + " (" +
           std::string(stage_name(info.stage)) + "): " +
           std::string(info.message);
}

}
