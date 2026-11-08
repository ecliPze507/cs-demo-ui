#include "websocket.h"

void StartWebSocketConnection(WebSocketMessageHandler) {}

void StopWebSocketConnection() {}

void SendMsg(const nlohmann::json&) {}

void SendStatusOk() {}

bool IsWebSocketConnected() { return false; }
