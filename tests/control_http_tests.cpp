#include "core/ControlHttpServer.h"

#include <iostream>
#include <string>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
using TestSocket = SOCKET;
static constexpr TestSocket kBadSocket = INVALID_SOCKET;
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using TestSocket = int;
static constexpr TestSocket kBadSocket = -1;
#endif

namespace {
void closeTestSocket(TestSocket socket) {
#ifdef _WIN32
    closesocket(socket);
#else
    ::close(socket);
#endif
}

bool request(TestSocket socket, const std::string& origin, std::string& response) {
    const std::string message =
        "GET /api/v1/system/status HTTP/1.1\r\n"
        "Host: 127.0.0.1\r\n"
        "Origin: " + origin + "\r\n"
        "Connection: close\r\n\r\n";
#ifdef _WIN32
    const int sent = ::send(socket, message.data(), static_cast<int>(message.size()), 0);
#else
    const auto sent = ::send(socket, message.data(), message.size(), 0);
#endif
    if (sent <= 0) return false;
    char buffer[2048];
    for (;;) {
#ifdef _WIN32
        const int count = ::recv(socket, buffer, sizeof(buffer), 0);
#else
        const auto count = ::recv(socket, buffer, sizeof(buffer), 0);
#endif
        if (count <= 0) break;
        response.append(buffer, static_cast<std::size_t>(count));
    }
    return true;
}

TestSocket connectTo(std::uint16_t port) {
    TestSocket socket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (socket == kBadSocket) return kBadSocket;
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    inet_pton(AF_INET, "127.0.0.1", &address.sin_addr);
    if (::connect(socket, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) {
        closeTestSocket(socket);
        return kBadSocket;
    }
    return socket;
}
}

int main() {
    ControlHttpServer::Config config;
    config.port = 0;
    config.allowedOrigins = {"https://dashboard.example"};
    EngineStatusSnapshot snapshot;
    snapshot.lifecycle = EngineLifecycle::RUNNING;
    snapshot.mode = RunMode::PAPER;
    snapshot.executionGateway = "PaperExecutionGateway";

    ControlHttpServer server([&snapshot] { return snapshot; }, config);
    if (!server.start() || server.port() == 0) {
        std::cerr << "control HTTP server failed to start\n";
        return 1;
    }

    std::string accepted;
    TestSocket client = connectTo(server.port());
    if (client == kBadSocket || !request(client, "https://dashboard.example", accepted)) {
        if (client != kBadSocket) closeTestSocket(client);
        server.stop();
        std::cerr << "control HTTP request failed\n";
        return 2;
    }
    closeTestSocket(client);
    if (accepted.find("HTTP/1.1 200 OK") == std::string::npos ||
        accepted.find("Access-Control-Allow-Origin: https://dashboard.example") == std::string::npos ||
        accepted.find("\"executionGateway\":\"PaperExecutionGateway\"") == std::string::npos) {
        server.stop();
        std::cerr << "allowed-origin status response contract failed: " << accepted << "\n";
        return 3;
    }

    std::string rejected;
    client = connectTo(server.port());
    if (client == kBadSocket || !request(client, "https://attacker.example", rejected)) {
        if (client != kBadSocket) closeTestSocket(client);
        server.stop();
        std::cerr << "disallowed-origin request failed\n";
        return 4;
    }
    closeTestSocket(client);
    server.stop();
    if (rejected.find("HTTP/1.1 403 Forbidden") == std::string::npos) {
        std::cerr << "disallowed origin was not rejected\n";
        return 5;
    }

    std::cout << "control HTTP tests passed\n";
    return 0;
}
