#pragma once
#include <drogon/WebSocketController.h>

using drogon::HttpRequestPtr;
using drogon::WebSocketConnectionPtr;
using drogon::WebSocketMessageType;

class ChatWebSocketController
    : public drogon::WebSocketController<ChatWebSocketController>
{
public:
    WS_PATH_LIST_BEGIN
    WS_PATH_ADD("/chat");
    WS_PATH_LIST_END

    void handleNewConnection(const HttpRequestPtr&,
                             const WebSocketConnectionPtr&) override;
    void handleNewMessage(const WebSocketConnectionPtr&, std::string&&,
                          const WebSocketMessageType&) override;
    void handleConnectionClosed(const WebSocketConnectionPtr&) override;
};
