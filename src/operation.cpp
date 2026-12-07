#include "io/operation.hpp"
#include "error/failures.hpp"

std::expected<Operation::Result, Operation::Failure>
Operation::execute(
    const Request& request,
    std::expected<void, Engine::Error> result,
    std::optional<std::string> value
){

    // Operação desconhecida.
    if (request.type == Type::INVALID){
        return Result{
            request.id,
            Status::FAILURE,
            std::nullopt,
            "UNKNOWN_OPERATION: " + request.name
        };
    }

    // Falha de verificação: reportada como erro da própria operação.
    if (request.type == Type::VERIFY && !result){
        return Result{
            request.id,
            Status::FAILURE,
            std::nullopt,
            error_name(result.error())
        };
    }

    // Operação executada com êxito.
    if (result){
        return Result{
            request.id,
            Status::SUCCESS,
            std::move(value),
            std::nullopt
        };
    }

    // Operação não concluída.
    switch (result.error()){

        // Falhas operacionais esperadas.
        case Engine::Error::RECORD_NOT_FOUND:
        case Engine::Error::MAPPING_NOT_FOUND:
        case Engine::Error::DICTIONARY_NOT_FOUND:
            return Result{
                request.id,
                Status::NOT_FOUND,
                std::nullopt,
                std::nullopt
            };

        // Falhas estruturais esperadas.
        case Engine::Error::LARGE_RECORD:
        case Engine::Error::DICTIONARY_FULL:
            return Result{
                request.id,
                Status::FAILURE,
                std::nullopt,
                error_name(result.error())
            };

        // Falhas fatais ou inesperadas.
        default:
            return std::unexpected(Failure{
                result.error(),
                "Falha ao executar " + request.name + ": " 
                + error_name(result.error())
            });
    }
}

