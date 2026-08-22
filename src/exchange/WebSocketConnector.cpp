#include "exchange/WebSocketConnector.h"
#include <curl/curl.h>
#include <vector>

// libcurl WebSocket API (curl_ws_send/recv, CURLWS_TEXT, CURLOPT_CONNECT_ONLY=2)
// requires libcurl >= 7.86.0. On older versions, provide a graceful stub.
#if LIBCURL_VERSION_MAJOR > 7 || (LIBCURL_VERSION_MAJOR == 7 && LIBCURL_VERSION_MINOR >= 86)
#define ATE_HAS_CURL_WEBSOCKET 1
#endif

CurlWebSocketConnector::CurlWebSocketConnector() : curlHandle(nullptr), connected(false) {}

CurlWebSocketConnector::~CurlWebSocketConnector() {
    disconnect();
}

bool CurlWebSocketConnector::connect(const std::string& url) {
    disconnect();

#ifdef ATE_HAS_CURL_WEBSOCKET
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
#else
    (void)url;
    return false;
#endif
}

bool CurlWebSocketConnector::sendText(const std::string& text) {
#ifdef ATE_HAS_CURL_WEBSOCKET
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
#else
    (void)text;
    return false;
#endif
}

bool CurlWebSocketConnector::pollText(std::string& out) {
    out.clear();
#ifdef ATE_HAS_CURL_WEBSOCKET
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
#else
    return false;
#endif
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
