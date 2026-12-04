#pragma once
#include <string>

int init(const std::string& directory);

int run(
    const std::string& directory,
    const std::string& workload,
    const std::string& results
);

int verify(const std::string& directory);
int describe();