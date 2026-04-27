#pragma once
#include <string>

class Signer {
public:
    static std::string hmacSha256Hex(const std::string& key, const std::string& data);
};
