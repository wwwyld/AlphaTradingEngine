#pragma once
#include <memory>
#include <string>

class IWebSocketConnector {
public:
    virtual ~IWebSocketConnector() = default;
    virtual bool connect(const std::string& url) = 0;
    virtual bool sendText(const std::string& text) = 0;
    virtual bool pollText(std::string& out) = 0;
    virtual void disconnect() = 0;
    virtual bool isConnected() const = 0;
};

class CurlWebSocketConnector : public IWebSocketConnector {
public:
    CurlWebSocketConnector();
    ~CurlWebSocketConnector() override;

    bool connect(const std::string& url) override;
    bool sendText(const std::string& text) override;
    bool pollText(std::string& out) override;
    void disconnect() override;
    bool isConnected() const override;

private:
    void* curlHandle;
    bool connected;
};

std::unique_ptr<IWebSocketConnector> makeDefaultWebSocketConnector();
