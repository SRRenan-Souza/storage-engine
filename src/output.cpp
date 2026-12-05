#include "output.hpp"
#include "jsonl.hpp"

Output::Output(std::ostream& stream)
    : stream(stream) {}

void Output::success(uint64_t id) {
    jsonl::Json result{
        {"id", id},
        {"status", "ok"}
    };

    jsonl::write(stream, result);
}

void Output::success(uint64_t id, const std::string& value) {
    jsonl::Json result{
        {"id", id},
        {"status", "ok"},
        {"value", value}
    };

    jsonl::write(stream, result);
}

void Output::not_found(uint64_t id) {
    jsonl::Json result{
        {"id", id},
        {"status", "not_found"}
    };

    jsonl::write(stream, result);
}

void Output::error(uint64_t id) {
    jsonl::Json result{
        {"id", id},
        {"status", "error"}
    };

    jsonl::write(stream, result);
}