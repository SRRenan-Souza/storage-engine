
#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <string>

#include "error/failures.hpp"

namespace Operation{

enum class Type{
    PUT,
    GET,
    DELETE,
    VERIFY,
    INVALID
};

enum class Status{
    SUCCESS,
    NOT_FOUND,
    FAILURE
};

struct Request{
    uint64_t id;
    uint64_t line;

    Type type;
    std::string name;

    std::optional<uint64_t> key;
    std::optional<std::string> value;
};

struct Result{
    uint64_t id;
    Status status;

    std::optional<std::string> value;
    std::optional<std::string> error;
};

struct Failure{
    std::optional<Engine::Error> error;
    std::string message;
};

std::expected<Result, Failure>
execute(
    const Request& request,
    std::expected<void, Engine::Error> result,
    std::optional<std::string> value = std::nullopt
);

}
