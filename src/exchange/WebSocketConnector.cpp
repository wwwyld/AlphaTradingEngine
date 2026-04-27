#include "exchange/WebSocketConnector.h"
#include <curl/curl.h>
#include <vector>

CurlWebSocketConnector::CurlWebSocketConnector() : curlHandle(nullptr), connected(false) {}

CurlWebSocketConnector::~CurlWebSocketConnector() {
    disconnect();
}

bool CurlWebSocketConnector::connect(const std::string& url) {
    disconnect();

    CURL* curl = curl_easy_init();
    if (!curl) {
        return false;
    }

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_CONNECT_ONLY, 2L); // websocket connect-only mode

    const auto rc = curl_easy_perform(curl);
    if (rc != CURLE_OK) {
        curl_easy_cleanup(curl);
        return false;
    }

    curlHandle = curl;
    connected = true;
    return true;
}

bool CurlWebSocketConnector::sendText(const std::string& text) {
    if (!connected || !curlHandle) return false;

    auto* curl = static_cast<CURL*>(curlHandle);
    size_t sent = 0;
    const auto rc = curl_ws_send(curl,
                                 text.data(),
                                 text.size(),
                                 &sent,
                                 0,
                                 CURLWS_TEXT);
    return rc == CURLE_OK && sent == text.size();
}

bool CurlWebSocketConnector::pollText(std::string& out) {
    out.clear();
    if (!connected || !curlHandle) return false;

    auto* curl = static_cast<CURL*>(curlHandle);
    std::vector<char> buf(16 * 1024);
    size_t nrecv = 0;
    const struct curl_ws_frame* meta = nullptr;
    const auto rc = curl_ws_recv(curl, buf.data(), buf.size(), &nrecv, &meta);

    if (rc == CURLE_AGAIN) {
        return false;
    }

    if (rc != CURLE_OK) {
        connected = false;
        return false;
    }

    if (nrecv == 0) {
        return false;
    }

    out.assign(buf.data(), nrecv);
    return true;
}

void CurlWebSocketConnector::disconnect() {
    if (curlHandle) {
        curl_easy_cleanup(static_cast<CURL*>(curlHandle));
        curlHandle = nullptr;
    }
    connected = false;
}

bool CurlWebSocketConnector::isConnected() const {
    return connected;
}

std::unique_ptr<IWebSocketConnector> makeDefaultWebSocketConnector() {
    return std::make_unique<CurlWebSocketConnector>();
}
