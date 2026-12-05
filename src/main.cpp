#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>

#include "storage.hpp"
#include "output.hpp"
#include "jsonl.hpp"


int main(){
    const std::string directory = "data";
    const std::string workload = "data/input/workload.jsonl";
    const std::string results = "data/output/results.jsonl";

    std::ifstream input(workload);

    if (!input) {
        std::cerr << "Erro: não foi possível abrir o workload.\n";
        return 1;
    }

    std::ofstream output_file(results, std::ios::trunc);

    if (!output_file) {
        std::cerr << "Erro: não foi possível abrir o arquivo de resultados.\n";
        return 1;
    }

    Storage storage(directory);
    Output output(output_file);

    try {
        jsonl::Json operation;

        while (jsonl::read(input, operation)) {
            const uint64_t id =
                operation.at("id").get<uint64_t>();

            const std::string op =
                operation.at("op").get<std::string>();

            if (op == "put") {
                const uint64_t key =
                    operation.at("key").get<uint64_t>();

                const std::string value =
                    operation.at("value").get<std::string>();

                auto result = storage.put(key, value);

                if (result)
                    output.success(id);
                else
                    output.error(id);
            }
            else if (op == "get"){
                const uint64_t key =
                    operation.at("key").get<uint64_t>();

                auto result = storage.get(key);

                if (result)
                    output.success(id, result->value);
                else if (result.error() == StorageError::RECORD_NOT_FOUND)
                    output.not_found(id);
                else
                    output.error(id);
            }
            else if (op == "delete"){
                const uint64_t key =
                    operation.at("key").get<uint64_t>();

                auto result = storage.remove(key);

                if (result)
                    output.success(id);
                else if (result.error() == StorageError::RECORD_NOT_FOUND)
                    output.not_found(id);
                else
                    output.error(id);
            }
            else{
                output.error(id);
            }
        }
    }
    catch (const std::exception& error){
        std::cerr << "Erro durante o processamento: "
                  << error.what() << '\n';

        auto closed = storage.close();

        if (!closed)
            std::cerr << "Erro ao fechar o armazenamento.\n";

        return 1;
    }

    auto closed = storage.close();

    while (!closed) {
        std::cerr << "Erro ao persistir os dados. Tentando novamente...\n";
        closed = storage.close();
    }

    return 0;
}