// HUD_MINIMAL replacement for websocket.cpp (see hud.props). cs-demo-ui has no app to talk to, so the plugin opens
// no sockets: every call is a no-op and the connection is never up.
#include "websocket.h"

void StartWebSocketConnection(WebSocketMessageHandler) {}

void StopWebSocketConnection() {}

void SendMsg(const nlohmann::json&) {}

void SendStatusOk() {}

bool IsWebSocketConnected() {
    return false;
}
