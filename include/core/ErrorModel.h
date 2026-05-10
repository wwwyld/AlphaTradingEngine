#pragma once
#include <string>

struct ErrorModel {
    std::string module;
    std::string code;
    std::string message;
    std::string traceId;
    bool retryable = false;

    std::string toAction() const {
        return "error|module=" + module + "|code=" + code + "|retryable=" +
               std::string(retryable ? "true" : "false") + "|traceId=" + traceId + "|msg=" + message;
    }
};
