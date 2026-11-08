#pragma once

#include <cstdint>

struct HudFollowInput {
    uint64_t spectated = 0;
    bool isTargetPresent = false;
    bool isTargetAlive = false;
    bool isSeek = false;
    bool canAct = true;
    double nowSeconds = 0.0;
};

enum class HudFollowEvent : uint8_t {
    None,
    Spectate,
    SwitchedByHand,
    Paused,
};

constexpr double kHudFollowRetrySeconds = 0.5;
constexpr double kHudFollowSeekSettleSeconds = 1.0;

class HudFollow {
   public:
    void Start(uint64_t target);
    HudFollowEvent Update(const HudFollowInput& input);
    bool Choose(uint64_t player);
    uint64_t Target() const { return target_; }
    bool IsActive() const { return target_ != 0; }

   private:
    uint64_t target_ = 0;
    bool isWaiting_ = false;
    bool isPaused_ = false;
    bool wasOnTarget_ = false;
    bool wasTargetAlive_ = false;
    double lastSpectate_ = -1.0;
    double lastSeek_ = -1.0;
};
