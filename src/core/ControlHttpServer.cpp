#include "core/ControlHttpServer.h"
#include "core/SystemStatusJson.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <sstream>
#include <stdexcept>
#ifndef _WIN32
#include <sys/time.h>
#endif
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "Ws2_32.lib")
using NativeSocket = SOCKET;
static constexpr NativeSocket kInvalidSocket = INVALID_SOCKET;
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using NativeSocket = int;
static constexpr NativeSocket kInvalidSocket = -1;
#endif

namespace {
NativeSocket native(std::intptr_t value) {
    return static_cast<NativeSocket>(value);
}

void closeSocket(NativeSocket socket) noexcept {
    if (socket == kInvalidSocket) return;
#ifdef _WIN32
    closesocket(socket);
#else
    ::close(socket);
#endif
}

void shutdownSocket(NativeSocket socket) noexcept {
    if (socket == kInvalidSocket) return;
#ifdef _WIN32
    ::shutdown(socket, SD_BOTH);
#else
    ::shutdown(socket, SHUT_RDWR);
#endif
}

std::string trim(std::string value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
        [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return value;
}

bool sendAll(NativeSocket socket, const std::string& data) {
    std::size_t sent = 0;
    int flags = 0;
#if !defined(_WIN32) && defined(MSG_NOSIGNAL)
    flags = MSG_NOSIGNAL;
#endif
    while (sent < data.size()) {
#ifdef _WIN32
        const int count = ::send(socket, data.data() + sent,
            static_cast<int>(data.size() - sent), flags);
#else
        const auto count = ::send(socket, data.data() + sent, data.size() - sent, flags);
#endif
        if (count <= 0) return false;
        sent += static_cast<std::size_t>(count);
    }
    return true;
}
std::string response(int status, const std::string& reason,
                     const std::string& body, const std::string& origin,
                     bool allowOrigin) {
    std::ostringstream out;
    out << "HTTP/1.1 " << status << " " << reason << "\r\n"
        << "Content-Type: application/json; charset=utf-8\r\n"
        << "Cache-Control: no-store\r\n"
        << "Connection: close\r\n";
    if (allowOrigin && !origin.empty()) {
        out << "Access-Control-Allow-Origin: " << origin << "\r\n"
            << "Vary: Origin\r\n"
            << "Access-Control-Allow-Methods: GET, OPTIONS\r\n"
            << "Access-Control-Allow-Headers: Accept, Content-Type\r\n";
    }
    out << "Content-Length: " << body.size() << "\r\n\r\n" << body;
    return out.str();
}

std::string errorJson(const std::string& code, const std::string& message) {
    std::ostringstream out;
    out << "{\"code\":\"" << code << "\",\"message\":\"" << message << "\"}";
    return out.str();
}
}

ControlHttpServer::ControlHttpServer(SnapshotProvider provider)
    : ControlHttpServer(std::move(provider), Config{}) {}

ControlHttpServer::ControlHttpServer(SnapshotProvider provider, Config config)
    : provider_(std::move(provider)), config_(std::move(config)) {
    if (!provider_) throw std::invalid_argument("ControlHttpServer requires a snapshot provider");
    if (config_.maxRequestBytes < 512 || config_.maxRequestBytes > 65536) {
        throw std::invalid_argument("maxRequestBytes must be between 512 and 65536");
    }
    if (config_.bindAddress != "127.0.0.1") {
        throw std::invalid_argument("ControlHttpServer currently permits loopback 127.0.0.1 only");
    }
}

ControlHttpServer::~ControlHttpServer() {
    stop();
}

bool ControlHttpServer::start() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (worker_.joinable() || running_.load()) return false;
#ifdef _WIN32
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) return false;
    platformInitialized_ = true;
#endif
    NativeSocket listener = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listener == kInvalidSocket) {
#ifdef _WIN32
        WSACleanup();
        platformInitialized_ = false;
#endif
        return false;
    }

    int reuse = 1;
    setsockopt(listener, SOL_SOCKET, SO_REUSEADDR,
        reinterpret_cast<const char*>(&reuse), sizeof(reuse));

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(config_.port);
    if (inet_pton(AF_INET, config_.bindAddress.c_str(), &address.sin_addr) != 1 ||
        ::bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0 ||
        ::listen(listener, 16) != 0) {
        closeSocket(listener);
#ifdef _WIN32
        WSACleanup();
        platformInitialized_ = false;
#endif
        return false;
    }

    sockaddr_in actual{};
#ifdef _WIN32
    int actualLength = sizeof(actual);
#else
    socklen_t actualLength = sizeof(actual);
#endif
    if (getsockname(listener, reinterpret_cast<sockaddr*>(&actual), &actualLength) == 0) {
        boundPort_ = ntohs(actual.sin_port);
    } else {
        boundPort_ = config_.port;
    }

    stopRequested_.store(false);
    listener_ = static_cast<std::intptr_t>(listener);
    try {
        worker_ = std::thread(&ControlHttpServer::serve, this, listener_);
    } catch (...) {
        listener_ = -1;
        closeSocket(listener);
#ifdef _WIN32
        WSACleanup();
        platformInitialized_ = false;
#endif
        throw;
    }
    running_.store(true);
    return true;
}

void ControlHttpServer::stop() noexcept {
    NativeSocket listener = kInvalidSocket;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopRequested_.store(true);
        if (listener_ != -1) {
            listener = native(listener_);
            listener_ = -1;
        }
    }
    if (listener != kInvalidSocket) {
        shutdownSocket(listener);
        closeSocket(listener);
    }
    if (worker_.joinable()) worker_.join();
    running_.store(false);
#ifdef _WIN32
    if (platformInitialized_) {
        WSACleanup();
        platformInitialized_ = false;
    }
#endif
}

bool ControlHttpServer::running() const noexcept {
    return running_.load();
}

std::uint16_t ControlHttpServer::port() const noexcept {
    return boundPort_;
}

void ControlHttpServer::serve(std::intptr_t listenerValue) noexcept {
    const NativeSocket listener = native(listenerValue);
    while (!stopRequested_.load()) {
        sockaddr_in clientAddress{};
#ifdef _WIN32
        int clientLength = sizeof(clientAddress);
#else
        socklen_t clientLength = sizeof(clientAddress);
#endif
        NativeSocket client = ::accept(listener,
            reinterpret_cast<sockaddr*>(&clientAddress), &clientLength);
        if (client == kInvalidSocket) {
            if (stopRequested_.load()) break;
            continue;
        }

#ifdef _WIN32
        DWORD timeoutMs = 2000;
        setsockopt(client, SOL_SOCKET, SO_RCVTIMEO,
            reinterpret_cast<const char*>(&timeoutMs), sizeof(timeoutMs));
#else
        timeval timeout{2, 0};
        setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
#endif

        std::string request;
        request.reserve(1024);
        char buffer[1024];
        bool tooLarge = false;
        while (request.find("\r\n\r\n") == std::string::npos) {
#ifdef _WIN32
            const int count = ::recv(client, buffer, sizeof(buffer), 0);
#else
            const auto count = ::recv(client, buffer, sizeof(buffer), 0);
#endif
            if (count <= 0) break;
            request.append(buffer, static_cast<std::size_t>(count));
            if (request.size() > config_.maxRequestBytes) {
                tooLarge = true;
                break;
            }
        }

        std::string method, target, version, origin;
        const bool headersComplete = request.find("\\r\\n\\r\\n") != std::string::npos;
        if (!tooLarge && headersComplete) {
            std::istringstream input(request);
            std::string firstLine;
            std::getline(input, firstLine);
            std::istringstream line(trim(firstLine));
            line >> method >> target >> version;
            std::string header;
            while (std::getline(input, header)) {
                const auto colon = header.find(':');
                if (colon == std::string::npos) continue;
                if (lower(trim(header.substr(0, colon))) == "origin") {
                    origin = trim(header.substr(colon + 1));
                }
            }
        }

        const bool originAllowed = origin.empty() ||
            std::find(config_.allowedOrigins.begin(), config_.allowedOrigins.end(), origin)
                != config_.allowedOrigins.end();
        std::string reply;
        if (tooLarge) {
            reply = response(413, "Payload Too Large",
                errorJson("REQUEST_TOO_LARGE", "request headers exceed configured limit"), {}, false);
        } else if (!headersComplete) {
            reply = response(400, "Bad Request",
                errorJson("MALFORMED_REQUEST", "complete HTTP headers are required"), {}, false);
        } else if (version != "HTTP/1.1" && version != "HTTP/1.0") {
            reply = response(400, "Bad Request",
                errorJson("INVALID_HTTP_VERSION", "unsupported HTTP version"), {}, false);
        } else if (!originAllowed) {
            reply = response(403, "Forbidden",
                errorJson("ORIGIN_NOT_ALLOWED", "request origin is not allowed"), {}, false);
        } else if (method == "OPTIONS" && target == "/api/v1/system/status") {
            reply = response(204, "No Content", "", origin, true);
        } else if (method != "GET") {
            reply = response(405, "Method Not Allowed",
                errorJson("METHOD_NOT_ALLOWED", "only GET is supported"), origin, true);
        } else if (target != "/api/v1/system/status") {
            reply = response(404, "Not Found",
                errorJson("NOT_FOUND", "route does not exist"), origin, true);
        } else {
            try {
                reply = response(200, "OK",
                    control::toSystemStatusJson(provider_()), origin, true);
            } catch (...) {
                reply = response(503, "Service Unavailable",
                    errorJson("STATUS_UNAVAILABLE", "engine status is unavailable"), origin, true);
            }
        }
        sendAll(client, reply);
        shutdownSocket(client);
        closeSocket(client);
    }
    running_.store(false);
}
