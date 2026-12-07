#include <nlohmann/json.hpp>
#include <exception>

#include "io/output.hpp"

namespace Output{

    
Writer::Writer(std::ostream& stream)
    : stream(stream){}

/*
 * Escrita de resultado em JSONL
 * Serializa um resultado operacional como objeto JSONL
 * e verifica falhas no fluxo de saída.
 */
std::expected<void, Error>
Writer::write(const Operation::Result& result){

    nlohmann::ordered_json output{
        {"id", result.id}
    };

    switch (result.status){

        case Operation::Status::SUCCESS:
            output["status"] = "ok";

            if (result.value)
                output["value"] = *result.value;

            break;

        case Operation::Status::NOT_FOUND:
            output["status"] = "not_found";
            break;

        case Operation::Status::ERROR:
            output["status"]  = "error";
            output["message"] = result.message.value_or("Erro desconhecido.");
            break;
    }

    try{
        stream << output.dump() << '\n';

        if (!stream){
            throw std::ios_base::failure("Falha de escrita dos resultados.");
        }
    }
    catch (const std::exception& exception){
        return std::unexpected(Error{exception.what()});
    }

    return {};
}

}