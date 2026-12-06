#pragma once

#include <array>
#include <string>

namespace Engine{

enum class Error{
    // [Falhas]: Nível do motor.
    PAGE_NOT_FOUND,
    DICTIONARY_NOT_FOUND,

    // [Falhas]: Nível da memória.
    DUPLICATED_PAGE,
    DUPLICATED_MAPPING,
    DUPLICATED_DICTIONARY,

    // [Falhas]: Nível dos dicionários.
    DICTIONARY_FULL,
    MAPPING_NOT_FOUND,
    INVALID_DICTIONARY,
    INVALID_MAPPING,

    // [Falhas]: Nível das páginas.
    PAGE_FULL,
    LARGE_RECORD,
    RECORD_NOT_FOUND,
    INVALID_PAGE,
    INVALID_RECORD,

    // [Falhas]: Nível dos arquivos.
    FILE_NOT_FOUND,
    INVALID_FILE_SIZE,
    FILE_ERROR,
    CORRUPTED_FILE,
    READ_ERROR,
    WRITE_ERROR,
    DIRECTORY_ERROR,
};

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