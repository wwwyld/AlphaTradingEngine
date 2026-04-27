#pragma once
#include <string>
#include <vector>

class HttpClient {
public:
    static std::string get(const std::string& url, const std::vector<std::string>& headers = {});
    static std::string post(const std::string& url,
                            const std::string& body = "",
                            const std::vector<std::string>& headers = {});
    static std::string put(const std::string& url,
                           const std::string& body = "",
                           const std::vector<std::string>& headers = {});

private:
    static std::string request(const std::string& method,
                               const std::string& url,
                               const std::string& body,
                               const std::vector<std::string>& headers);
};
