#pragma once
#include "Client.h"
#include <string>

namespace llmt {

struct Settings {
    bool enabled = true;
    bool strictGuard = true;
    size_t maxSourceLength = 800;
    std::string blacklistPath;
    std::wstring databasePath;
    ClientConfig client;

    static Settings Load();
};

} // namespace llmt
