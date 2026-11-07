#pragma once

#include "hud_ticks.h"

// Hits ("tagging"): a bullet, knife or grenade hit slows the player at once, and the speed graph shows a drop that
// looks like a stop. The game does it through the pawn's m_flVelocityModifier: the hit sets it to between 0.2 and 0.9
// (by weapon and damage), it caps the speed at that fraction of the weapon's max speed, and it recovers 0.00625 a tick
// (0.4 a second) back to 1. Pure, so the unit tests use it.
//
// Measured on the 17 corpus demos (docs/validation.md, finding 37): every one of 6,441 drops of the modifier came 0 to
// 2 ticks after a player_hurt game event for that player (2 ticks in 91%), none without one; on 232,730 of 232,732
// ground ticks with the modifier below 1 the speed was at or under modifier x max speed, and the cut came on the drop's
// own tick on 2,640 of 2,642 hits. Fire, fall damage and the bomb never drop it; a hit on a player whose modifier is
// already lower than the hit's doesn't either (the speed isn't cut again). So the drop itself is the mark: it's on the
// tick the speed is cut, which the damage (health, the event) isn't.
//
// The HUD reads the modifier when a network update ends, as the demo sent it (HudCaptureSpectated): read at frame
// start, TrueView's re-simulation put it a tick early or late on 1% of ticks. Even then, on a demo whose user commands
// arrive ahead of its state (FURIA vs NaVi), TrueView hands over a state 2 or 3 ticks ahead every few ticks and then
// the real one again: compared tick to tick, each step back read as a hit (80 false hits in 75 s, 5 Nov 2026). So each
// reading goes with the tick of its own state (the pawn's simulation time), and is judged against the recovery line
// through the newest one: a hit is a reading below the line and below the reading of the state before it.

// Less than this under the line isn't a drop: the field is a float, and the line's own rounding is far smaller.
constexpr float kHudHitMinDrop = 0.001f;
// How fast the modifier recovers, per second of game time (0.00625 a tick at 64 ticks; 255,732 of the corpus's rises).
constexpr float kHudModifierRecoveryPerSecond = 0.4f;

// The readings kept to compare a new one with the state before it: more than TrueView runs ahead (3 ticks seen).
constexpr int kHudHitReadings = 16;

// Follows one player's modifier and says on which ticks they were hit.
class HudHitDetector {
   public:
    // Once per frame, ticks in order. tick: the demo tick shown, the graph's numbering. stateTick: the tick of the
    // state the reading came from (its simulation time over the tick interval), -1 when unknown (then tick stands in).
    // True for a tick with a hit, on each of its frames: on its first frame, a reading lower than the recovery line
    // through the newest reading on it and lower than the reading of the state before it (a modifier holding still
    // under the line isn't cut again; the line moves to it). Readings on the line (TrueView ahead or back) move
    // nothing; readings above it are states from before the newest hit, and are skipped. A hit seen only on a later
    // frame of a tick (that frame can already hold the next tick's network state, HudSpeedHistory) goes on the next
    // tick. A new pawn, a death, a tick going back or jumping (kHudMaxTickJump), or an unreadable modifier start over
    // without a hit.
    bool Update(int tick, int pawnIndex, bool isAlive, bool hasModifier, float modifier, int stateTick = -1,
                float tickInterval = kHudDefaultTickInterval);
    // The modifier on the tick shown, for the panel's "slowed to N%", up to 1. With TrueView the readings' states run
    // up to 6 ticks ahead of the tick shown (finding 53). From the newest reading on or under the line at or before
    // the tick shown, carried on at the rate: without a hit after it the modifier only rises, by at most the rate (a
    // hit can also hold it still for a few ticks), and never past a later reading. With a hit after it, or none
    // before, the line taken back: a hit comes in with the network update of its own tick. shownStateTick: the tick
    // shown in state ticks (the keys' tick), -1 unknown; tick: in demo ticks, for readings without state ticks. 1 with
    // no reading or the tick shown unknown.
    float ModifierAt(int tick, int shownStateTick, float tickInterval = kHudDefaultTickInterval) const;
    void Reset() { *this = HudHitDetector(); }

   private:
    struct Reading {
        int tick;  // of its state
        float modifier;
    };

    // The line's value at a state tick: lineModifier_ recovered (or, before lineTick_, un-recovered) at the rate, up
    // to 1.
    float LineAt(int stateTick, float tickInterval) const;
    void Anchor(int stateTick, float modifier);
    const Reading* Before(int stateTick) const;
    void Keep(int stateTick, float modifier);
    void ForgetAfter(int stateTick);
    // A reading on or under the line, for ModifierAt; a hit's drops the ones of later states.
    void Accept(int stateTick, float modifier, bool isHit);

    Reading readings_[kHudHitReadings] = {};
    int readingCount_ = 0;
    struct Accepted {
        int tick;  // of its state
        float modifier;
        bool isHit;
    };
    Accepted accepted_[kHudHitReadings] = {};
    int acceptedCount_ = 0;

    int pawnIndex_ = 0;
    int tick_ = -1;           // the demo tick of the last frame
    bool isHit_ = false;      // the answer for tick_
    bool isPending_ = false;  // a hit seen on a later frame of tick_: the next tick's
    bool hasLine_ = false;
    bool isLineInStateTicks_ = false;
    int lineTick_ = 0;
    float lineModifier_ = 1.f;
};
