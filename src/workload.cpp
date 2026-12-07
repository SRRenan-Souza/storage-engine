
#include <exception>
#include <utility>

#include "io/workload.hpp"

namespace Workload{

Reader::Reader(const std::filesystem::path& path)
    : file(path),
      path(path)
{
    if (!file.is_open()){
        throw std::ios_base::failure(
            "Não foi possível abrir o workload: " + path.string()
        );
    }
}

// [Acesso]
const std::filesystem::path&
Reader::get_path() const noexcept{
    return path;
}

uint64_t Reader::get_line_number() const noexcept{
    return line_number;
}


// [Validação e conversão]
std::expected<Operation::Request, Error>
Reader::parse(const nlohmann::json& value){

    Error error;
    error.line = line_number;

    // Verifica a estrutura principal.
    if (!value.is_object()){
        error.message = "A operação deve ser um objeto JSON.";
        return std::unexpected(std::move(error));
    }

    // Identificador da operação.
    if (!value.contains("id")){
        error.message = "Campo obrigatório ausente: id.";
        return std::unexpected(std::move(error));
    }

    const auto& id = value["id"];

    if (!id.is_number_unsigned() &&
        !id.is_number_integer()){

        error.message = "O campo id deve ser um inteiro não negativo.";
        return std::unexpected(std::move(error));
    }

    if (id.is_number_integer() && !id.is_number_unsigned()){
        if (id.get<int64_t>() < 0){
            error.message = "O campo id não pode ser negativo.";
            return std::unexpected(std::move(error));
        }
    }

    const uint64_t operation_id = id.get<uint64_t>();
    error.id = operation_id;

    // Nome da operação.
    if (!value.contains("op")){
        error.message = "Campo obrigatório ausente: op.";
        return std::unexpected(std::move(error));
    }

    if (!value["op"].is_string()){
        error.message = "O campo op deve ser uma string.";
        return std::unexpected(std::move(error));
    }

    const std::string name = value["op"].get<std::string>();
    error.operation = name;

    // Inicializa a requisição.
    Operation::Request request{
        .id = operation_id,
        .line = line_number,
        .type = Operation::Type::INVALID,
        .name = name
    };

    // Identifica o tipo de operação.
    if (name == "put"){
        request.type = Operation::Type::PUT;
    }
    else if (name == "get"){
        request.type = Operation::Type::GET;
    }
    else if (name == "delete"){
        request.type = Operation::Type::DELETE;
    }
    else if (name == "verify"){
        request.type = Operation::Type::VERIFY;
        return request;
    }
    else{
        // Operação desconhecida: a main responde com erro.
        return request;
    }
    

    // Avaliação dos campos do workload.
    if (!value.contains("key")){
        error.message = "Campo obrigatório ausente: key.";
        return std::unexpected(std::move(error));
    }

    const auto& key = value["key"];

    if (!key.is_number_unsigned() &&
        !key.is_number_integer()){

        error.message = "O campo key deve ser um inteiro não negativo.";
        return std::unexpected(std::move(error));
    }

    if (key.is_number_integer() && !key.is_number_unsigned()){
        if (key.get<int64_t>() < 0){
            error.message = "o campo key não pode ser negativo.";
            return std::unexpected(std::move(error));
        }
    }

    request.key = key.get<uint64_t>();

    // Valor obrigatório somente para inserção.
    if (request.type == Operation::Type::PUT){

        if (!value.contains("value")){
            error.message = "Campo obrigatório ausente: value.";
            return std::unexpected(std::move(error));
        }

        if (!value["value"].is_string()){
            error.message = "O campo value deve ser uma string.";
            return std::unexpected(std::move(error));
        }

        request.value = value["value"].get<std::string>();
    }

    return request;
}

// Leitura incremental.
std::expected<std::optional<Operation::Request>, Error>
Reader::next(){

    std::string line;

    if (!std::getline(file, line)){
        if (file.bad()){
            Error error;
            error.line = line_number + 1;
            error.message = "Falha de leitura do workload.";

            return std::unexpected(std::move(error));
        }

        return std::optional<Operation::Request>{};
    }

    ++line_number;

    // Não permite linhas vazias ou contendo apenas espaços em branco.
    if (line.find_first_not_of(" \t\r") == std::string::npos){
        Error error;
        error.line = line_number;
        error.message = "A linha do workload não pode estar vazia.";

        return std::unexpected(std::move(error));
    }

    nlohmann::json value;

    // Converte a linha para JSON e trata EOF inesperado separadamente.
    try{
        value = nlohmann::json::parse(line);
    }
    catch (const nlohmann::json::parse_error& exception){
        Error error;
        error.line = line_number;

        if (exception.id == 101){
            error.message = "Fim de arquivo (EOF) inesperado ao analisar JSON.";
        }
        else{
            error.message = "JSON inválido na linha do workload.";
        }

        return std::unexpected(std::move(error));
    }
    catch (const std::exception&){
        Error error;
        error.line = line_number;
        error.message = "Erro inesperado ao analisar JSON.";

        return std::unexpected(std::move(error));
    }

    // Valida e converte para uma requisição.
    auto result = parse(value);

    if (!result)
        return std::unexpected(result.error());

    return std::optional<Operation::Request>{
        std::move(*result)
    };
}

}