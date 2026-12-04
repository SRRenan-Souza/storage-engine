#pragma once

enum class PageError {
    PAGE_FULL,
    LARGE_RECORD,
    RECORD_NOT_FOUND
};

enum class RecordError {
    LARGE_VALUE
};

enum class IndexError {
    INDEX_FULL,
    DUPLICATE_ENTRY,
    ENTRY_NOT_FOUND
};

enum class FileError {
    FILE_NOT_FOUND,
    INVALID_FILE_SIZE,
    READ_ERROR,
    WRITE_ERROR,
    DIRECTORY_ERROR
};

enum class MemoryError {
    LOAD_FAILED,
    SAVE_FAILED,
    DUPLICATE_FRAME
};

enum class StorageError {
    KEY_NOT_FOUND,
    DUPLICATE_KEY,
    INDEX_NOT_FOUND,
    PAGE_NOT_FOUND,
    INDEX_ERROR,
    PAGE_ERROR,
    MEMORY_ERROR
};
