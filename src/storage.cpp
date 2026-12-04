#include "storage.hpp"

Storage::Storage(Memory& memory): memory(memory) {}

std::expected<uint64_t, StorageError> Storage::find_page(uint64_t key) {

    uint64_t index_id = key / INTERVAL;

    auto frame = memory.get(FrameType::INDEX, index_id);

    if (!frame)
        return std::unexpected(StorageError::MEMORY_ERROR);

    auto page_id = frame.value()->index().find(key);

    if (!page_id)
        return std::unexpected(StorageError::INDEX_ERROR);

    return page_id.value();
}


std::expected<Record, StorageError> Storage::get(uint64_t key) {

    auto page_id = find_page(key);

    if (!page_id)
        return std::unexpected(page_id.error());

    auto frame = memory.get(FrameType::PAGE, page_id.value());

    if (!frame)
        return std::unexpected(StorageError::MEMORY_ERROR);

    auto& page = frame.value()->page();

    auto slot = page.find(key);

    if (!slot)
        return std::unexpected(StorageError::KEY_NOT_FOUND);

    Record record;

    if (!page.read(slot.value(), record))
        return std::unexpected(StorageError::PAGE_ERROR);

    return record;
}


std::expected<void, StorageError>Storage::put(uint64_t key, const std::string& value) {
    auto page_id = find_page(key);

    if (!page_id)
        return std::unexpected(page_id.error());

    auto frame = memory.get(FrameType::PAGE, page_id.value());

    if (!frame)
        return std::unexpected(StorageError::MEMORY_ERROR);

    auto& page = frame.value()->page();

    if (page.find(key))
        return std::unexpected(StorageError::DUPLICATE_KEY);

    Record record{key, value};

    auto result = page.insert(record);

    if (!result)
        return std::unexpected(StorageError::PAGE_ERROR);

    memory.mark_dirty(FrameType::PAGE, page_id.value());

    return {};
}


std::expected<void, StorageError> Storage::remove(uint64_t key) {
    auto page_id = find_page(key);

    if (!page_id)
        return std::unexpected(page_id.error());

    auto frame = memory.get(FrameType::PAGE, page_id.value());

    if (!frame)
        return std::unexpected(StorageError::MEMORY_ERROR);

    auto& page = frame.value()->page();

    auto slot = page.find(key);

    if (!slot)
        return std::unexpected(StorageError::KEY_NOT_FOUND);

    if (!page.remove(slot.value()))
        return std::unexpected(StorageError::PAGE_ERROR);

    memory.mark_dirty(FrameType::PAGE, page_id.value());

    return {};
}   