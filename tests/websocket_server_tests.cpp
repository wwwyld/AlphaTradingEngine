#include "core/WebSocketServer.h"

#include <iostream>
#include <limits>
#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
using TestSocket = SOCKET;
static constexpr TestSocket kInvalid = INVALID_SOCKET;
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <sys/time.h>
using TestSocket = int;
static constexpr TestSocket kInvalid = -1;
#endif

namespace {
void closeSocket(TestSocket socket) {
#ifdef _WIN32
    closesocket(socket);
#else
    ::close(socket);
#endif
}
bool sendAll(TestSocket socket, const std::string& data) {
    std::size_t offset = 0;
    while (offset < data.size()) {
#ifdef _WIN32
        const int n = ::send(socket, data.data() + offset, static_cast<int>(data.size() - offset), 0);
#else
        const auto n = ::send(socket, data.data() + offset, data.size() - offset, 0);
#endif
        if (n <= 0) return false;
        offset += static_cast<std::size_t>(n);
    }
    return true;
}
bool receiveExact(TestSocket socket, char* data, std::size_t size) {
    std::size_t offset = 0;
    while (offset < size) {
#ifdef _WIN32
        const int n = ::recv(socket, data + offset, static_cast<int>(size - offset), 0);
#else
        const auto n = ::recv(socket, data + offset, size - offset, 0);
#endif
        if (n <= 0) return false;
        offset += static_cast<std::size_t>(n);
    }
    return true;
}
}

int main() {
    WebSocketServer::Config config;
    config.port = 0;
    config.allowedOrigins = {"https://dashboard.example"};
    WebSocketServer server(config);
    if (!server.start() || server.port() == 0) {
        std::cerr << "websocket server failed to start\n";
        return 1;
    }

    TestSocket client = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (client != kInvalid) {
#ifdef _WIN32
        DWORD timeoutMs = 5000;
        setsockopt(client, SOL_SOCKET, SO_RCVTIMEO,
            reinterpret_cast<const char*>(&timeoutMs), sizeof(timeoutMs));
#else
        timeval timeout{5, 0};
        setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
#endif
    }
    if (client == kInvalid) {
        server.stop();
        return 2;
    }
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(server.port());
    inet_pton(AF_INET, "127.0.0.1", &address.sin_addr);
    if (::connect(client, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) {
        closeSocket(client);
        server.stop();
        return 3;
    }

    const std::string handshake =
        "GET /api/v1/events HTTP/1.1\r\n"
        "Host: 127.0.0.1\r\n"
        "Upgrade: websocket\r\n"
        "Connection: keep-alive, Upgrade\r\n"
        "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
        "Sec-WebSocket-Version: 13\r\n"
        "Origin: https://dashboard.example\r\n\r\n";
    if (!sendAll(client, handshake)) {
        closeSocket(client);
        server.stop();
        return 4;
    }

    std::string response;
    char byte = 0;
    while (response.find("\r\n\r\n") == std::string::npos && response.size() < 4096) {
        if (!receiveExact(client, &byte, 1)) break;
        response.push_back(byte);
    }
    if (response.find("HTTP/1.1 101 Switching Protocols") == std::string::npos ||
        response.find("Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=") == std::string::npos) {
        closeSocket(client);
        server.stop();
        std::cerr << "websocket handshake failed: " << response << "\n";
        return 5;
    }

    Event invalidEvent;
    invalidEvent.price = std::numeric_limits<double>::quiet_NaN();
    if (server.publish(invalidEvent) || server.droppedEvents() != 1) {
        closeSocket(client);
        server.stop();
        std::cerr << "non-finite event was not rejected\n";
        return 13;
    }

    Event event;
    event.type = EventType::TRADE;
    event.eventId = "evt-test-1";
    event.correlationId = "corr-test-1";
    event.source = "test";
    event.symbol = "BTCUSDT";
    event.action = "BUY";
    event.timestamp = "2026-12-12T12:00:00Z";
    event.price = 100.25;
    event.qty = 0.5;
    if (!server.publish(event)) {
        closeSocket(client);
        server.stop();
        std::cerr << "event enqueue failed\n";
        return 6;
    }

    unsigned char header[2]{};
    if (!receiveExact(client, reinterpret_cast<char*>(header), 2) ||
        header[0] != 0x81 || (header[1] & 0x80) != 0) {
        closeSocket(client);
        server.stop();
        std::cerr << "invalid server websocket frame\n";
        return 7;
    }
    std::uint64_t length = header[1] & 0x7f;
    if (length == 126) {
        unsigned char ext[2]{};
        if (!receiveExact(client, reinterpret_cast<char*>(ext), 2)) {
            closeSocket(client); server.stop(); return 8;
        }
        length = (static_cast<std::uint64_t>(ext[0]) << 8) | ext[1];
    } else if (length == 127) {
        unsigned char ext[8]{};
        if (!receiveExact(client, reinterpret_cast<char*>(ext), 8)) {
            closeSocket(client); server.stop(); return 9;
        }
        length = 0;
        for (auto b : ext) length = (length << 8) | b;
    }
    if (length > 8192) {
        closeSocket(client); server.stop(); return 10;
    }
    std::string payload(static_cast<std::size_t>(length), '\0');
    if (!receiveExact(client, payload.data(), payload.size())) {
        closeSocket(client); server.stop(); return 11;
    }
    closeSocket(client);

    // An unlisted browser Origin must be rejected before protocol upgrade.
    TestSocket rejectedClient = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (rejectedClient == kInvalid) {
        server.stop();
        return 14;
    }
#ifdef _WIN32
    DWORD rejectTimeoutMs = 5000;
    setsockopt(rejectedClient, SOL_SOCKET, SO_RCVTIMEO,
        reinterpret_cast<const char*>(&rejectTimeoutMs), sizeof(rejectTimeoutMs));
#else
    timeval rejectTimeout{5, 0};
    setsockopt(rejectedClient, SOL_SOCKET, SO_RCVTIMEO, &rejectTimeout, sizeof(rejectTimeout));
#endif
    if (::connect(rejectedClient, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) {
        closeSocket(rejectedClient);
        server.stop();
        return 15;
    }
    std::string rejectedHandshake = handshake;
    const auto originPos = rejectedHandshake.find("https://dashboard.example");
    if (originPos == std::string::npos) {
        closeSocket(rejectedClient);
        server.stop();
        return 16;
    }
    rejectedHandshake.replace(originPos, std::string("https://dashboard.example").size(),
        "https://attacker.example");
    if (!sendAll(rejectedClient, rejectedHandshake)) {
        closeSocket(rejectedClient);
        server.stop();
        return 17;
    }
    char rejectedByte = 0;
#ifdef _WIN32
    const int rejectedRead = ::recv(rejectedClient, &rejectedByte, 1, 0);
#else
    const auto rejectedRead = ::recv(rejectedClient, &rejectedByte, 1, 0);
#endif
    closeSocket(rejectedClient);
    server.stop();
    if (rejectedRead != 0) {
        std::cerr << "disallowed websocket Origin was not closed\n";
        return 18;
    }

    if (payload.find("\"type\":\"TRADE\"") == std::string::npos ||
        payload.find("\"eventId\":\"evt-test-1\"") == std::string::npos ||
        payload.find("\"correlationId\":\"corr-test-1\"") == std::string::npos ||
        payload.find("\"symbol\":\"BTCUSDT\"") == std::string::npos) {
        std::cerr << "websocket event payload contract failed: " << payload << "\n";
        return 12;
    }

    std::cout << "websocket event stream tests passed\n";
    return 0;
}
