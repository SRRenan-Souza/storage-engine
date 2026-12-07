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
 * Tabela única de erros: define o enum e seus metadados no mesmo lugar,
 * então nome, etapa e gravidade nunca ficam dessincronizados.
 *
 * fatal = true  : estado inconsistente ou falha de E/S; se o erro chegar
 *                 ao nível da operação, a execução deve parar. Erros que o
 *                 motor trata internamente (ex.: PAGE_FULL, PAGE_NOT_FOUND)
 *                 só são fatais quando vazam até lá.
 * fatal = false : resultado esperado da operação (ex.: registro inexistente,
 *                 dicionário cheio); vira resultado e a execução segue.
 *
 *   nome                   etapa                fatal
 */
#define ERROR_TABLE(X)                                       \
    /* Falhas à nível do motor. */                            \
    X(PAGE_NOT_FOUND,        Stage::ENGINE,      true )       \
    X(DICTIONARY_NOT_FOUND,  Stage::ENGINE,      false)       \
                                                              \
    /* Falhas à nível da memória. */                          \
    X(DUPLICATED_PAGE,       Stage::MEMORY,      true )       \
    X(DUPLICATED_MAPPING,    Stage::MEMORY,      true )       \
    X(DUPLICATED_DICTIONARY, Stage::MEMORY,      true )       \
                                                              \
    /* Falhas à nível dos dicionários. */                     \
    X(DICTIONARY_FULL,       Stage::DICTIONARY,  false)       \
    X(MAPPING_NOT_FOUND,     Stage::DICTIONARY,  false)       \
    X(INVALID_DICTIONARY,    Stage::DICTIONARY,  true )       \
    X(INVALID_MAPPING,       Stage::DICTIONARY,  true )       \
                                                              \
    /* Falhas à nível das páginas. */                         \
    X(PAGE_FULL,             Stage::PAGE,        false)       \
    X(LARGE_RECORD,          Stage::PAGE,        true )       \
    X(RECORD_NOT_FOUND,      Stage::PAGE,        false)       \
    X(INVALID_PAGE,          Stage::PAGE,        true )       \
    X(INVALID_RECORD,        Stage::PAGE,        true )       \
                                                              \
    /* Falhas à nível dos arquivos. */                        \
    X(FILE_NOT_FOUND,        Stage::FILE,        true )       \
    X(INVALID_FILE_SIZE,     Stage::FILE,        true )       \
    X(FILE_ERROR,            Stage::FILE,        true )       \
    X(CORRUPTED_FILE,        Stage::FILE,        true )       \
    X(READ_ERROR,            Stage::FILE,        true )       \
    X(WRITE_ERROR,           Stage::FILE,        true )       \
    X(DIRECTORY_ERROR,       Stage::FILE,        true )


enum class Error : uint8_t{
#define X(name, stage, fatal) name,
    ERROR_TABLE(X)
#undef X
};


struct ErrorInfo{
    std::string_view name;
    Stage            stage;
    bool             fatal;
};


constexpr ErrorInfo error_info(Error error){

    switch (error){
#define X(name, stage, fatal) \
        case Error::name: return {#name, stage, fatal};
        ERROR_TABLE(X)
#undef X
    }

    // Valor fora do enum: tratado como falha fatal.
    return {"UNKNOWN_STORAGE_ERROR", Stage::ENGINE, true};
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

// Descrição para mensagens: "NOME (ETAPA)".
inline std::string describe(Error error){

    const ErrorInfo info = error_info(error);

    return std::string(info.name) + " (" +
           std::string(stage_name(info.stage)) + ")";
}

}