#include "core/WebSocketServer.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstring>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <utility>

#include <openssl/evp.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
using NativeSocket = SOCKET;
static constexpr NativeSocket kInvalidSocket = INVALID_SOCKET;
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
using NativeSocket = int;
static constexpr NativeSocket kInvalidSocket = -1;
#endif

namespace {
NativeSocket native(std::intptr_t value) { return static_cast<NativeSocket>(value); }
void closeSocket(NativeSocket s) noexcept {
    if (s == kInvalidSocket) return;
#ifdef _WIN32
    closesocket(s);
#else
    ::close(s);
#endif
}
void shutdownSocket(NativeSocket s) noexcept {
    if (s == kInvalidSocket) return;
#ifdef _WIN32
    ::shutdown(s, SD_BOTH);
#else
    ::shutdown(s, SHUT_RDWR);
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
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}
bool containsToken(const std::string& value, const std::string& token) {
    std::istringstream in(lower(value));
    std::string part;
    while (std::getline(in, part, ',')) if (trim(part) == lower(token)) return true;
    return false;
}
std::string jsonEscape(const std::string& value) {
    std::ostringstream out;
    for (unsigned char c : value) {
        switch (c) {
        case '"': out << "\\\""; break;
        case '\\': out << "\\\\"; break;
        case '\b': out << "\\b"; break;
        case '\f': out << "\\f"; break;
        case '\n': out << "\\n"; break;
        case '\r': out << "\\r"; break;
        case '\t': out << "\\t"; break;
        default:
            if (c < 0x20) out << "\\u" << std::hex << std::setw(4)
                              << std::setfill('0') << static_cast<int>(c) << std::dec;
            else out << static_cast<char>(c);
        }
    }
    return out.str();
}
const char* eventTypeName(EventType type) {
    switch (type) {
    case EventType::MARKET: return "MARKET";
    case EventType::SIGNAL: return "SIGNAL";
    case EventType::ORDER: return "ORDER";
    case EventType::TRADE: return "TRADE";
    case EventType::RISK: return "RISK";
    case EventType::RESEARCH: return "RESEARCH";
    case EventType::DECISION: return "DECISION";
    }
    return "UNKNOWN";
}
std::string eventJson(const Event& e) {
    if (!std::isfinite(e.price) || !std::isfinite(e.qty)) return {};
    std::ostringstream out;
    out << std::setprecision(17)
        << "{\"type\":\"" << eventTypeName(e.type)
        << "\",\"eventId\":\"" << jsonEscape(e.eventId)
        << "\",\"correlationId\":\"" << jsonEscape(e.correlationId)
        << "\",\"schemaVersion\":" << e.schemaVersion
        << ",\"source\":\"" << jsonEscape(e.source)
        << "\",\"strategyId\":\"" << jsonEscape(e.strategyId)
        << "\",\"strategyVersion\":\"" << jsonEscape(e.strategyVersion)
        << "\",\"symbol\":\"" << jsonEscape(e.symbol)
        << "\",\"action\":\"" << jsonEscape(e.action)
        << "\",\"timestamp\":\"" << jsonEscape(e.timestamp)
        << "\",\"price\":" << e.price << ",\"qty\":" << e.qty << "}";
    return out.str();
}
bool sendAll(NativeSocket socket, const std::string& bytes) {
    std::size_t offset = 0;
    int flags = 0;
#if !defined(_WIN32) && defined(MSG_NOSIGNAL)
    flags = MSG_NOSIGNAL;
#endif
    while (offset < bytes.size()) {
#ifdef _WIN32
        const int n = ::send(socket, bytes.data() + offset,
            static_cast<int>(bytes.size() - offset), flags);
#else
        const auto n = ::send(socket, bytes.data() + offset, bytes.size() - offset, flags);
#endif
        if (n <= 0) return false;
        offset += static_cast<std::size_t>(n);
    }
    return true;
}
bool sendFrame(NativeSocket socket, unsigned char opcode, const std::string& payload) {
    std::string frame;
    frame.push_back(static_cast<char>(0x80 | (opcode & 0x0f)));
    const auto size = payload.size();
    if (size < 126) {
        frame.push_back(static_cast<char>(size));
    } else if (size <= 0xffff) {
        frame.push_back(static_cast<char>(126));
        frame.push_back(static_cast<char>((size >> 8) & 0xff));
        frame.push_back(static_cast<char>(size & 0xff));
    } else {
        frame.push_back(static_cast<char>(127));
        for (int i = 7; i >= 0; --i)
            frame.push_back(static_cast<char>((static_cast<std::uint64_t>(size) >> (i * 8)) & 0xff));
    }
    frame += payload;
    return sendAll(socket, frame);
}
bool receiveExact(NativeSocket socket, char* data, std::size_t size) {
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
bool performHandshake(NativeSocket socket, const WebSocketServer::Config& config) {
#ifdef _WIN32
    DWORD timeout = 2000;
    setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO,
        reinterpret_cast<const char*>(&timeout), sizeof(timeout));
#else
    timeval timeout{2, 0};
    setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
#endif
    std::string request;
    char buffer[1024];
    while (request.find("\r\n\r\n") == std::string::npos && request.size() <= 8192) {
#ifdef _WIN32
        const int n = ::recv(socket, buffer, sizeof(buffer), 0);
#else
        const auto n = ::recv(socket, buffer, sizeof(buffer), 0);
#endif
        if (n <= 0) return false;
        request.append(buffer, static_cast<std::size_t>(n));
    }
    if (request.size() > 8192) return false;
    std::istringstream input(request);
    std::string first;
    std::getline(input, first);
    std::istringstream start(trim(first));
    std::string method, path, version;
    start >> method >> path >> version;
    if (method != "GET" || path != "/api/v1/events" || version != "HTTP/1.1") return false;

    std::string upgrade, connection, key, origin, wsVersion;
    std::string line;
    while (std::getline(input, line)) {
        const auto colon = line.find(':');
        if (colon == std::string::npos) continue;
        const auto name = lower(trim(line.substr(0, colon)));
        const auto value = trim(line.substr(colon + 1));
        if (name == "upgrade") upgrade = value;
        else if (name == "connection") connection = value;
        else if (name == "sec-websocket-key") key = value;
        else if (name == "origin") origin = value;
        else if (name == "sec-websocket-version") wsVersion = value;
    }
    if (lower(upgrade) != "websocket" || !containsToken(connection, "upgrade") ||
        wsVersion != "13" || key.size() != 24 ||
        key[22] != '=' || key[23] != '=') return false;
    if (std::find(config.allowedOrigins.begin(), config.allowedOrigins.end(), origin)
        == config.allowedOrigins.end()) return false;

    unsigned char decoded[64]{};
    const int decodedLength = EVP_DecodeBlock(decoded,
        reinterpret_cast<const unsigned char*>(key.data()), static_cast<int>(key.size()));
    if (decodedLength < 0) return false;
    int padding = 0;
    if (!key.empty() && key.back() == '=') ++padding;
    if (key.size() > 1 && key[key.size() - 2] == '=') ++padding;
    if (decodedLength - padding != 16) return false;

    const std::string material = key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    unsigned char digest[EVP_MAX_MD_SIZE]{};
    unsigned int digestLength = 0;
    if (EVP_Digest(material.data(), material.size(), digest, &digestLength, EVP_sha1(), nullptr) != 1)
        return false;
    unsigned char encoded[128]{};
    const int encodedLength = EVP_EncodeBlock(encoded, digest, static_cast<int>(digestLength));
    if (encodedLength <= 0) return false;
    const std::string accept(reinterpret_cast<char*>(encoded), static_cast<std::size_t>(encodedLength));
    const std::string response =
        "HTTP/1.1 101 Switching Protocols\r\n"
        "Upgrade: websocket\r\n"
        "Connection: Upgrade\r\n"
        "Sec-WebSocket-Accept: " + accept + "\r\n\r\n";
    return sendAll(socket, response);
}
}

struct WebSocketServer::Client {
    explicit Client(NativeSocket value) : socket(value) {}
    NativeSocket socket = kInvalidSocket;
    std::mutex mutex;
    std::deque<std::string> outgoing;
    std::atomic<bool> finished{false};
    std::atomic<bool> closing{false};
    std::thread worker;
};

WebSocketServer::WebSocketServer() : WebSocketServer(Config{}) {}

WebSocketServer::WebSocketServer(Config config) : config_(std::move(config)) {
    if (config_.bindAddress != "127.0.0.1")
        throw std::invalid_argument("WebSocketServer currently permits loopback only");
    if (config_.maxClients == 0 || config_.maxClients > 128 ||
        config_.maxFrameBytes < 256 || config_.maxFrameBytes > 65536 ||
        config_.maxPendingEvents == 0 || config_.maxClientQueue == 0)
        throw std::invalid_argument("invalid WebSocketServer limits");
}
WebSocketServer::~WebSocketServer() { stop(); }

bool WebSocketServer::start() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (running_.load() || acceptThread_.joinable()) return false;
#ifdef _WIN32
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) return false;
    platformInitialized_ = true;
#endif
    NativeSocket listener = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listener == kInvalidSocket) {
#ifdef _WIN32
        WSACleanup(); platformInitialized_ = false;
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
        ::listen(listener, static_cast<int>(config_.maxClients)) != 0) {
        closeSocket(listener);
#ifdef _WIN32
        WSACleanup(); platformInitialized_ = false;
#endif
        return false;
    }
    sockaddr_in actual{};
#ifdef _WIN32
    int actualLength = sizeof(actual);
#else
    socklen_t actualLength = sizeof(actual);
#endif
    if (getsockname(listener, reinterpret_cast<sockaddr*>(&actual), &actualLength) == 0)
        boundPort_ = ntohs(actual.sin_port);
    else boundPort_ = config_.port;

    stopRequested_.store(false);
    listener_ = static_cast<std::intptr_t>(listener);
    try {
        broadcastThread_ = std::thread(&WebSocketServer::broadcastLoop, this);
        acceptThread_ = std::thread(&WebSocketServer::acceptLoop, this, listener_);
    } catch (...) {
        stopRequested_.store(true);
        queueChanged_.notify_all();
        if (broadcastThread_.joinable()) broadcastThread_.join();
        listener_ = -1;
        closeSocket(listener);
#ifdef _WIN32
        WSACleanup(); platformInitialized_ = false;
#endif
        throw;
    }
    running_.store(true);
    return true;
}

void WebSocketServer::stop() noexcept {
    NativeSocket listener = kInvalidSocket;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopRequested_.store(true);
        if (listener_ != -1) {
            listener = native(listener_);
            listener_ = -1;
        }
    }
    queueChanged_.notify_all();
    if (listener != kInvalidSocket) {
        shutdownSocket(listener);
        closeSocket(listener);
    }
    if (acceptThread_.joinable()) acceptThread_.join();
    // Finish the broadcaster before closing client descriptors. This prevents
    // a copied client snapshot from racing with descriptor close/reuse.
    if (broadcastThread_.joinable()) broadcastThread_.join();

    std::vector<std::shared_ptr<Client>> clients;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        clients = clients_;
    }
    for (const auto& client : clients) {
        client->closing.store(true);
        shutdownSocket(client->socket);
    }
    for (const auto& client : clients) {
        if (client->worker.joinable()) client->worker.join();
        closeSocket(client->socket);
        client->socket = kInvalidSocket;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        clients_.clear();
        pendingEvents_.clear();
    }
    running_.store(false);
#ifdef _WIN32
    if (platformInitialized_) {
        WSACleanup();
        platformInitialized_ = false;
    }
#endif
}
bool WebSocketServer::publish(const Event& event) noexcept {
    try {
        std::size_t textBytes = 0;
        const auto addTextSize = [this, &textBytes](std::size_t size) {
            if (size > config_.maxFrameBytes - textBytes) return false;
            textBytes += size;
            return true;
        };
        const bool textWithinLimit =
            addTextSize(event.eventId.size()) &&
            addTextSize(event.correlationId.size()) &&
            addTextSize(event.source.size()) &&
            addTextSize(event.strategyId.size()) &&
            addTextSize(event.strategyVersion.size()) &&
            addTextSize(event.symbol.size()) &&
            addTextSize(event.action.size()) &&
            addTextSize(event.timestamp.size());
        if (!std::isfinite(event.price) || !std::isfinite(event.qty) ||
            !textWithinLimit || textBytes + 256 > config_.maxFrameBytes ||
            stopRequested_.load()) {
            droppedEvents_.fetch_add(1);
            return false;
        }
        std::lock_guard<std::mutex> lock(mutex_);
        if (pendingEvents_.size() >= config_.maxPendingEvents) {
            droppedEvents_.fetch_add(1);
            return false;
        }
        pendingEvents_.push_back(event);
        queueChanged_.notify_one();
        return true;
    } catch (...) {
        droppedEvents_.fetch_add(1);
        return false;
    }
}
bool WebSocketServer::running() const noexcept { return running_.load(); }
std::uint16_t WebSocketServer::port() const noexcept { return boundPort_; }
std::uint64_t WebSocketServer::droppedEvents() const noexcept { return droppedEvents_.load(); }

void WebSocketServer::acceptLoop(std::intptr_t listenerValue) noexcept {
    try {
    const auto listener = native(listenerValue);
    while (!stopRequested_.load()) {
        std::vector<std::shared_ptr<Client>> retired;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            auto it = clients_.begin();
            while (it != clients_.end()) {
                if ((*it)->finished.load()) {
                    retired.push_back(*it);
                    it = clients_.erase(it);
                } else {
                    ++it;
                }
            }
        }
        for (const auto& oldClient : retired) {
            if (oldClient->worker.joinable()) oldClient->worker.join();
            closeSocket(oldClient->socket);
            oldClient->socket = kInvalidSocket;
        }

        fd_set listenerSet;
        FD_ZERO(&listenerSet);
        FD_SET(listener, &listenerSet);
        timeval acceptWait{0, 100000};
#ifdef _WIN32
        const int ready = select(0, &listenerSet, nullptr, nullptr, &acceptWait);
#else
        const int ready = select(listener + 1, &listenerSet, nullptr, nullptr, &acceptWait);
#endif
        if (ready <= 0) continue;
        sockaddr_in address{};
#ifdef _WIN32
        int length = sizeof(address);
#else
        socklen_t length = sizeof(address);
#endif
        const auto socket = ::accept(listener, reinterpret_cast<sockaddr*>(&address), &length);
        if (socket == kInvalidSocket) {
            if (stopRequested_.load()) break;
            continue;
        }
        bool capacity = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            std::size_t active = 0;
            for (const auto& c : clients_) if (!c->finished.load()) ++active;
            capacity = active < config_.maxClients;
        }
        if (!capacity || !performHandshake(socket, config_)) {
            closeSocket(socket);
            continue;
        }
        auto client = std::make_shared<Client>(socket);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            clients_.push_back(client);
        }
        try {
            client->worker = std::thread(&WebSocketServer::clientLoop, this, client);
        } catch (...) {
            closeSocket(socket);
            std::lock_guard<std::mutex> lock(mutex_);
            clients_.erase(std::remove(clients_.begin(), clients_.end(), client), clients_.end());
        }
    }
    } catch (...) {
        stopRequested_.store(true);
        running_.store(false);
        queueChanged_.notify_all();
    }
}

void WebSocketServer::broadcastLoop() noexcept {
    try {
    for (;;) {
        Event event;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            queueChanged_.wait(lock, [this] {
                return stopRequested_.load() || !pendingEvents_.empty();
            });
            if (stopRequested_.load() && pendingEvents_.empty()) break;
            event = std::move(pendingEvents_.front());
            pendingEvents_.pop_front();
        }
        const auto payload = eventJson(event);
        if (payload.empty() || payload.size() > config_.maxFrameBytes) {
            droppedEvents_.fetch_add(1);
            continue;
        }
        std::vector<std::shared_ptr<Client>> clients;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            clients = clients_;
        }
        for (const auto& client : clients) {
            if (client->finished.load() || client->closing.load()) continue;
            std::lock_guard<std::mutex> lock(client->mutex);
            if (client->outgoing.size() >= config_.maxClientQueue) {
                client->closing.store(true);
                shutdownSocket(client->socket);
                continue;
            }
            client->outgoing.push_back(payload);
        }
    }
    } catch (...) {
        droppedEvents_.fetch_add(1);
        stopRequested_.store(true);
        queueChanged_.notify_all();
    }
}

void WebSocketServer::clientLoop(const std::shared_ptr<Client>& client) noexcept {
    try {
#ifdef _WIN32
    DWORD timeout = 200;
    setsockopt(client->socket, SOL_SOCKET, SO_RCVTIMEO,
        reinterpret_cast<const char*>(&timeout), sizeof(timeout));
#else
    timeval timeout{0, 200000};
    setsockopt(client->socket, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
#endif
    while (!stopRequested_.load() && !client->closing.load()) {
        std::string outgoing;
        {
            std::lock_guard<std::mutex> lock(client->mutex);
            if (!client->outgoing.empty()) {
                outgoing = std::move(client->outgoing.front());
                client->outgoing.pop_front();
            }
        }
        if (!outgoing.empty() && !sendFrame(client->socket, 0x1, outgoing)) break;

        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(client->socket, &readSet);
        timeval wait{0, 50000};
#ifdef _WIN32
        const int ready = select(0, &readSet, nullptr, nullptr, &wait);
#else
        const int ready = select(client->socket + 1, &readSet, nullptr, nullptr, &wait);
#endif
        if (ready < 0) break;
        if (ready == 0) continue;

        unsigned char header[2]{};
        if (!receiveExact(client->socket, reinterpret_cast<char*>(header), 2)) break;
        const bool fin = (header[0] & 0x80) != 0;
        const auto opcode = static_cast<unsigned char>(header[0] & 0x0f);
        const bool masked = (header[1] & 0x80) != 0;
        std::uint64_t length = header[1] & 0x7f;
        if (!fin || (header[0] & 0x70) != 0 || !masked ||
            (opcode != 0x8 && opcode != 0x9 && opcode != 0xA)) break;
        if (length == 126) {
            unsigned char ext[2]{};
            if (!receiveExact(client->socket, reinterpret_cast<char*>(ext), 2)) break;
            length = (static_cast<std::uint64_t>(ext[0]) << 8) | ext[1];
        } else if (length == 127) {
            unsigned char ext[8]{};
            if (!receiveExact(client->socket, reinterpret_cast<char*>(ext), 8)) break;
            length = 0;
            for (auto b : ext) length = (length << 8) | b;
        }
        if (length > config_.maxFrameBytes ||
            ((opcode == 0x8 || opcode == 0x9 || opcode == 0xA) && length > 125) ||
            (opcode == 0x8 && length == 1)) break;
        unsigned char mask[4]{};
        if (!receiveExact(client->socket, reinterpret_cast<char*>(mask), 4)) break;
        std::string payload(static_cast<std::size_t>(length), '\0');
        if (length && !receiveExact(client->socket, payload.data(), payload.size())) break;
        for (std::size_t i = 0; i < payload.size(); ++i)
            payload[i] = static_cast<char>(static_cast<unsigned char>(payload[i]) ^ mask[i % 4]);
        if (opcode == 0x8) {
            sendFrame(client->socket, 0x8, payload);
            break;
        }
        if (opcode == 0x9 && !sendFrame(client->socket, 0xA, payload)) break;
        // Client pong frames are valid control traffic and require no response.
    }
    } catch (...) {
        client->closing.store(true);
    }
    client->closing.store(true);
    shutdownSocket(client->socket);
    client->finished.store(true);
}
