#pragma once

enum class StorageError{
    // [Falhas]: Nível do motor.
    PAGE_NOT_FOUND,
    DICTIONARY_NOT_FOUND,

    // [Falhas]: Nível da memória.
    DUPLICATED_PAGE,
    DUPLICATED_MAPPING,
    DUPLICATED_DICTIONARY,
    
    // [Falhas]: Nível dos dicionário.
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
    READ_ERROR,
    WRITE_ERROR,
    DIRECTORY_ERROR
};