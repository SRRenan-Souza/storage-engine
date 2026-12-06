#pragma once

#include <optional>
#include <string>

#include "parser.hpp"

// Argumentos do programa principal.
struct Arguments{
    std::string data_dir;
    std::string input;
    std::string output;
};

std::optional<Arguments> 
parse_arguments(int argc, char* argv[]){

    Arguments args;

    // Validação estrutural da entrada.
    for (int i = 1; i < argc; i += 2){
        if (i + 1 >= argc)
            return std::nullopt;

        const std::string option = argv[i];
        const std::string value = argv[i + 1];

        if (value.empty())
            return std::nullopt;

        if (option == "--data-dir")
            args.data_dir = value;
        else if (option == "--input")
            args.input = value;
        else if (option == "--output")
            args.output = value;
        else
            return std::nullopt;
    }

    if (args.data_dir.empty() ||
        args.input.empty() ||
        args.output.empty())
        return std::nullopt;

    return args;
}