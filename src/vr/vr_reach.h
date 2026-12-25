// Whether a squeezed grip takes hold (is the game's grab, R1) when climbing with the hands (CLIMB_HANDS). A pure
// step, tested on its own by tools/checks/reach_test.cpp.
//   A squeeze takes hold while he already hangs; in the air (a jump at a ledge or a colossus, a fall off one); anywhere
//   while he stands on a colossus (CLIMB_BOSS: what is under and before him there is to be held); with the hand reached
//   up (from CLIMB_REACH_UP under the eyes) or out (CLIMB_REACH_OUT from the head's line); (CLIMB_LOW) with the hand
//   reached down near the room's floor; or (CLIMB_FRONT) with the hand held up before the chest while he stands (walking,
//   a squeeze is the roll; on Agro it is another thing again). Any other squeeze, a hand hanging by the body, is refused.
//   (CLIMB_FRONT: a player's session of 2026-12-21, "grabbing not always working": all 21 refused squeezes in the log
//   had the hand 0.21 to 0.38 m under the eyes; 14 of them were 0.28 to 0.36 m out, before the chest, standing.)
//
// Part of the Shadow of the Colossus VR mod (GPL-3.0).
#pragma once

namespace vr_reach
{
    enum Why
    {
        kRefused = 0,
        kHangs,
        kAir,
        kBoss,
        kUp,
        kOut,
        kDown,
        kFront,
    };
    inline const char *name(Why w)
    {
        switch (w)
        {
        case kHangs: return "he hangs";
        case kAir: return "in the air";
        case kBoss: return "he stands on a colossus";
        case kUp: return "reached up";
        case kOut: return "reached out";
        case kDown: return "reached down to the floor";
        case kFront: return "held before the chest";
        default: return "refused";
        }
    }
    // What he does as the grip is squeezed.
    struct State
    {
        bool hangs = false, air = false, boss = false, stands = false;
    };
    struct Rule
    {
        float up = -0.20f;   // CLIMB_REACH_UP
        float out = 0.45f;   // CLIMB_REACH_OUT
        float low = 0.50f;   // CLIMB_LOW (0: off)
        float front = 0.45f; // CLIMB_FRONT: this far under the eyes at most (0: off)
        bool boss = true;    // CLIMB_BOSS
    };
    constexpr float kFrontOut = 0.22f; // (nearer the head's line than this the hand is at the chest or a hip, not before it)
    // relUp: the hand's height from the eyes (metres, down negative); out: its distance from the head's vertical line;
    // overFloor: its height over the room's floor (negative: not known - no floor level, or a seated player).
    inline Why takesHold(const State &s, float relUp, float out, float overFloor, const Rule &r)
    {
        if (s.hangs)
            return kHangs;
        if (s.air)
            return kAir;
        if (s.boss && r.boss)
            return kBoss;
        if (relUp > r.up)
            return kUp;
        if (out > r.out)
            return kOut;
        if (r.low > 0.0f && overFloor >= 0.0f && overFloor < r.low)
            return kDown;
        if (r.front > 0.0f && s.stands && relUp > -r.front && out > kFrontOut)
            return kFront;
        return kRefused;
    }
    // Was a yes seen in the last half second? `seen` is written as the frame after the asking one (0: never), and may so be
    // one ahead of `frame`: `frame - seen` ran under 0 then, and said no on every asking frame (the blinking colossus).
    inline bool seenLately(unsigned long long frame, unsigned long long seen) { return seen != 0u && frame + 1u - seen < 30u; }
    // EARLY_CATCH: the grab begun for a hand that closes late. The game catches a hold only if R1 is down as he touches
    // it: touched first, he bounces off (control mode 9be0) and R1 does nothing until he has fallen. On the fifth
    // colossus 5 of a player's 8 jumps ended so, the hands closed 3 to 8 frames after the touch (2026-12-24). So after a jump
    // asked for on foot (B), with a colossus near and a hand held up, R1 is down from the start of the flight; caught, the
    // hold is kept `grace` seconds for a hand to close, and let go if none does. Once a jump.
    struct Early
    {
        bool armed = false, down = false, caught = false;
        double since = 0, open = 0; // seconds in the air; seconds caught with no hand closed
    };
    // jumped: B on foot this frame; air, hangs: as State; ready: a colossus near and a hand up; closed: a hand holds.
    // Returns whether R1 is to be down for it. `kFlight`: no longer than this in the air: a jump on the
    // flat lasts 34 frames, and with R1 still down as he lands he reaches out and then crouches, 38 frames in all (runs jj-*).
    constexpr double kFlight = 0.48;
    inline bool early(Early &e, bool jumped, bool air, bool hangs, bool ready, bool closed, double dt, double grace)
    {
        if (jumped && !air && !hangs)
            e = Early{}, e.armed = true;
        if (!e.armed || grace <= 0.0)
            return e.down = false;
        e.since += dt;
        if (closed)
            return e = Early{}, false; // (a hand has it now)
        if (hangs)
        {
            if (!e.down && !e.caught)
                return e = Early{}, false;
            e.caught = true, e.open += dt;
            if (e.open <= grace)
                return e.down = true;
            return e = Early{}, false;
        }
        if (e.caught || e.since > (air ? kFlight : 0.5))
            return e = Early{}, false;
        return e.down = air && ready;
    }
}
