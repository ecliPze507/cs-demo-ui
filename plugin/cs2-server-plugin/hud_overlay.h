#pragma once

void HudOverlayDrawFrame(float width, float height, bool isShown);
bool HudOverlayMouseDown(float x, float y);
bool HudOverlayMouseMove(float x, float y, bool isLeftButtonHeld);
bool HudOverlayMouseUp(float x, float y);
bool HudOverlayMouseWheel(float x, float y, float notches);
void HudOverlayCancelDrag();
bool HudOverlayIsMouseBusy(bool isOverlayOn);
