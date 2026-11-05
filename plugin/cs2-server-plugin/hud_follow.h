#pragma once

#include <cstdint>

// Start on, and stay on, one player (UX pass, 5 Nov 2026). Players reviewing their own demo cycled through CS2's
// players to find themselves on every launch, and lost them again on the way. The launcher passes the player to
// follow (HUD_FOLLOW_PLAYER: the Steam account signed in, or one set in hud-launcher.ini); the plugin then:
// - puts the camera on them as soon as they're alive in the demo;
// - puts it back when it left them because they died (CS2 moves it to someone else), once they're alive again: the
//   next round, or a seek to where they're alive;
// - follows someone else instead when the camera is moved to them while the followed player is alive: that's the
//   viewer's choice. Free camera pauses it until the camera is on a player again.
// Nothing happens in a demo the player isn't in. Pure, for the unit tests.

struct HudFollowInput {
    uint64_t spectated = 0;        // the player the camera is on, 0 none (free camera)
    bool isTargetPresent = false;  // the followed player is in the demo
    bool isTargetAlive = false;
    bool isSeek = false;      // playback jumped this frame
    bool canAct = true;       // not fast-forwarding through a seek: a spectate now would be lost
    double nowSeconds = 0.0;  // a steady clock
};

enum class HudFollowEvent : uint8_t {
    None,
    Spectate,        // put the camera on the target now (Target())
    SwitchedByHand,  // the viewer moved the camera to another player while the target was alive: it's the target now
    Paused,          // the viewer went to the free camera
};

// How often a spectate is sent again while the camera hasn't gone to the target yet.
constexpr double kHudFollowRetrySeconds = 0.5;
// How long after a seek a change of camera is still the seek's, not the viewer's.
constexpr double kHudFollowSeekSettleSeconds = 1.0;

class HudFollow {
   public:
    // A demo starts: follow this player (0: nobody).
    void Start(uint64_t target);
    // Once per frame.
    HudFollowEvent Update(const HudFollowInput& input);
    // The viewer jumped to a shot of this player (◁ ▷ or a marker click, hud_shot_index.h): they're studying them, so
    // the camera follows them from now on, as after a switch by hand. Without it, a jump to a teammate's shot (on
    // screen while the followed player was dead) went back to the followed player, alive again at the shot's time
    // (review of 5 Nov 2026). False when following nobody, or them already.
    bool Choose(uint64_t player);
    uint64_t Target() const { return target_; }
    bool IsActive() const { return target_ != 0; }

   private:
    uint64_t target_ = 0;
    bool isWaiting_ = false;    // wants the camera on the target, once they're alive
    bool isPaused_ = false;     // free camera: no putting back until the camera is on a player again
    bool wasOnTarget_ = false;  // the camera was on the target last frame
    bool wasTargetAlive_ = false;
    double lastSpectate_ = -1.0;
    double lastSeek_ = -1.0;
};
