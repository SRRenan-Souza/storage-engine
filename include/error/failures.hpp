#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <string_view>

namespace Engine{

enum class Error{
    // Falhas à nível do motor.
    PAGE_NOT_FOUND,
    DICTIONARY_NOT_FOUND,

    // Falhas à nível da memória.
    DUPLICATED_PAGE,
    DUPLICATED_MAPPING,
    DUPLICATED_DICTIONARY,

    // Falhas à nível dos dicionários.
    DICTIONARY_FULL,
    MAPPING_NOT_FOUND,
    INVALID_DICTIONARY,
    INVALID_MAPPING,

    // Falhas à nível das páginas.
    PAGE_FULL,
    LARGE_RECORD,
    RECORD_NOT_FOUND,
    INVALID_PAGE,
    INVALID_RECORD,

    // Falhas à nível dos arquivos.
    FILE_NOT_FOUND,
    INVALID_FILE_SIZE,
    FILE_ERROR,
    CORRUPTED_FILE,
    READ_ERROR,
    WRITE_ERROR,
    DIRECTORY_ERROR,
};

// Gravidade da falha para a resposta ao workload.
enum class Level{
    NON_FATAL,
    FATAL
};

/*
 * Tabela de erros
 * Prefixo, mensagem predefinida e gravidade de cada Engine::Error.
 * A mensagem final é "<prefixo>: <mensagem>".
 */
struct ErrorRule{
    std::string_view prefix;
    std::string_view message;
    Level level;
};

constexpr std::array<ErrorRule, 21> error_table{{
    {"PAGINA",     "Página não encontrada",             Level::FATAL},
    {"DICIONARIO", "Dicionário não encontrado",         Level::NON_FATAL},
    {"MEMORIA",    "Página duplicada no cache",         Level::FATAL},
    {"MEMORIA",    "Mapeamento duplicado no cache",     Level::FATAL},
    {"MEMORIA",    "Dicionário duplicado no cache",     Level::FATAL},
    {"DICIONARIO", "Dicionário cheio",                  Level::FATAL},
    {"DICIONARIO", "Mapeamento não encontrado",         Level::NON_FATAL},
    {"DICIONARIO", "Dicionário inválido",               Level::FATAL},
    {"DICIONARIO", "Mapeamento inválido",               Level::FATAL},
    {"PAGINA",     "Página cheia",                      Level::FATAL},
    {"REGISTRO",   "Registro maior que a página",       Level::FATAL},
    {"REGISTRO",   "Registro não encontrado",           Level::NON_FATAL},
    {"PAGINA",     "Página inválida",                   Level::FATAL},
    {"REGISTRO",   "Registro inválido",                 Level::FATAL},
    {"ARQUIVO",    "Arquivo não encontrado",            Level::FATAL},
    {"ARQUIVO",    "Tamanho de arquivo inválido",       Level::FATAL},
    {"ARQUIVO",    "Erro de arquivo",                   Level::FATAL},
    {"ARQUIVO",    "Arquivo corrompido",                Level::FATAL},
    {"ARQUIVO",    "Erro de leitura",                   Level::FATAL},
    {"ARQUIVO",    "Erro de escrita",                   Level::FATAL},
    {"ARQUIVO",    "Erro de diretório",                 Level::FATAL},
}};

constexpr bool is_fatal(Error error){
    const auto index = static_cast<std::size_t>(error);

    return index < error_table.size()
        ? error_table[index].level == Level::FATAL
        : true;
}

inline std::string error_message(Error error){
    const auto index = static_cast<std::size_t>(error);

    if (index >= error_table.size())
        return "DESCONHECIDO: erro " + std::to_string(index);

    const auto& rule = error_table[index];

    return std::string(rule.prefix) + ": " + std::string(rule.message);
}

constexpr std::string error_name(Error error){
    constexpr std::array names{
        "PAGE_NOT_FOUND",
        "DICTIONARY_NOT_FOUND",
        "DUPLICATED_PAGE",
        "DUPLICATED_MAPPING",
        "DUPLICATED_DICTIONARY",
        "DICTIONARY_FULL",
        "MAPPING_NOT_FOUND",
        "INVALID_DICTIONARY",
        "INVALID_MAPPING",
        "PAGE_FULL",
        "LARGE_RECORD",
        "RECORD_NOT_FOUND",
        "INVALID_PAGE",
        "INVALID_RECORD",
        "FILE_NOT_FOUND",
        "INVALID_FILE_SIZE",
        "FILE_ERROR",
        "CORRUPTED_FILE",
        "READ_ERROR",
        "WRITE_ERROR",
        "DIRECTORY_ERROR"
    };

    const auto index = static_cast<std::size_t>(error);
    return index < names.size() ? names[index] : "UNKNOWN_STORAGE_ERROR";
}

}
