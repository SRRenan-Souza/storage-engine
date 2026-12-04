#include "memory.hpp"

#include <utility>
#include <limits>


size_t Memory::Hash::operator()(const Key& key) const {
    size_t type_hash = std::hash<uint8_t>{}(
        static_cast<uint8_t>(key.type)
    );

    size_t id_hash = std::hash<uint64_t>{}(key.id);

    return type_hash ^ (id_hash << 1);
}


Memory::Memory(FileManager& file_manager)
    : file_manager(file_manager) {}


std::expected<Frame, MemoryError> Memory::load(
    FrameType type,
    uint64_t id
) {
    if (type == FrameType::PAGE) {
        auto result = file_manager.load_page(id);

        if (!result)
            return std::unexpected(MemoryError::LOAD_FAILED);

        return Frame(std::move(*result));
    }

    if (id > std::numeric_limits<uint16_t>::max())
        return std::unexpected(MemoryError::LOAD_FAILED);

    auto result = file_manager.load_index(id);

    if (!result)
        return std::unexpected(MemoryError::LOAD_FAILED);

    return Frame(std::move(*result));
}


std::expected<void, MemoryError> Memory::save(Frame& frame) {
    if (!frame.is_dirty())
        return {};

    if (frame.get_type() == FrameType::PAGE) {
        auto result = file_manager.save_page(frame.page());

        if (!result)
            return std::unexpected(MemoryError::SAVE_FAILED);
    }
    else {
        auto result = file_manager.save_index(frame.index());

        if (!result)
            return std::unexpected(MemoryError::SAVE_FAILED);
    }

    frame.mark_clean();

    return {};
}


std::expected<Frame*, MemoryError> Memory::get(
    FrameType type,
    uint64_t id
) {
    const Key key{type, id};

    auto it = frames.find(key);

    if (it != frames.end())
        return &it->second;

    auto result = load(type, id);

    if (!result)
        return std::unexpected(result.error());

    auto [inserted, success] = frames.emplace(
        key,
        std::move(*result));

    if (!success)
        return std::unexpected(MemoryError::LOAD_FAILED);

    return &inserted->second;
}


std::expected<void, MemoryError> Memory::insert(MemoryObject object) {
    
    Frame frame = std::visit(
        [](auto&& value) {
            return Frame(std::move(value));
        },
        std::move(object)
    );

    Key key{frame.get_type(), frame.get_id()};

    if (frames.contains(key))
        return std::unexpected(MemoryError::DUPLICATE_FRAME);

    frame.mark_dirty();
    frames.emplace(key, std::move(frame));

    return {};
}

std::expected<void, MemoryError> Memory::evict(
    FrameType type,
    uint64_t id
) {
    auto it = frames.find(Key{type, id});

    if (it == frames.end())
        return {};

    auto result = save(it->second);

    if (!result)
        return std::unexpected(result.error());

    frames.erase(it);

    return {};
}


std::expected<void, MemoryError> Memory::close() {
    for (auto& [key, entry] : frames) {
        auto result = save(entry);

        if (!result)
            return std::unexpected(result.error());
    }

    frames.clear();

    return {};
}


size_t Memory::used_memory() const {
    size_t total = 0;

    for (const auto& [key, entry] : frames) {
        if (entry.get_type() == FrameType::PAGE)
            total += Page::PAGE_SIZE;
        else
            total += Index::INDEX_SIZE;
    }

    return total;
}


size_t Memory::frame_count() const {
    return frames.size();
}
