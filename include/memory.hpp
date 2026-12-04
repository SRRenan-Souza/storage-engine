#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <unordered_map>

#include "frames.hpp"
#include "files.hpp"
#include "errors.hpp"


class Memory {
private:
    struct Key {
        FrameType type;
        uint64_t id;

        bool operator==(const Key& other) const {
            return type == other.type && id == other.id;
        }
    };

    struct Hash {
        size_t operator()(const Key& key) const;
    };

    FileManager& file_manager;

    std::unordered_map<Key, Frame, Hash> frames;

    std::expected<void, MemoryError> save(Frame& frame);

    std::expected<Frame, MemoryError> load(
        FrameType type,
        uint64_t id
    );

    
public:
    explicit Memory(FileManager& file_manager);

    std::expected<Frame*, MemoryError> get(
        FrameType type,
        uint64_t id
    );

    using MemoryObject = std::variant<Page, Index>;
    std::expected<void, MemoryError> insert(MemoryObject object);
   
    void mark_dirty(FrameType type, uint64_t id);

    std::expected<void, MemoryError> evict(
        FrameType type,
        uint64_t id
    );

    std::expected<void, MemoryError> close();

    size_t used_memory() const;
    size_t frame_count() const;
};
