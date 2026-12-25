// Tests of vr_reach.h: when a squeezed grip takes hold. Build with the port's g++:
//   g++ -std=c++17 -O1 -I src/vr tools/checks/reach_test.cpp -o reach_test.exe && reach_test.exe
#include "vr_reach.h"
#include <cstdio>

static int failed = 0;
static void check(const char *what, vr_reach::Why got, vr_reach::Why want)
{
    const bool ok = got == want;
    failed += ok ? 0 : 1;
    std::printf("%s %s: %s (want %s)\n", ok ? "ok  " : "FAIL", what, vr_reach::name(got), vr_reach::name(want));
}

int main()
{
    using namespace vr_reach;
    const State foot{false, false, false, true}, walks{}, air{false, true, false, false}, hangs{true, false, false, false}, boss{false, false, true, true},
        bossWalks{false, false, true, false};
    const Rule r{};
    Rule noLow = r, noFront = r, noBoss = r;
    noLow.low = 0.0f, noFront.front = 0.0f, noBoss.boss = false;
    // (the user's own refused squeeze at a colossus, 2026-12-19 frame 23592: -0.55 from the eyes, 0.37 out; floor unknown then)
    check("hand hanging by the body, floor unknown", takesHold(foot, -0.55f, 0.37f, -1.0f, r), kRefused);
    check("hand hanging by the body, 0.80 m over the floor", takesHold(foot, -0.75f, 0.20f, 0.80f, r), kRefused);
    check("hand reached down to 0.30 m over the floor", takesHold(foot, -0.90f, 0.30f, 0.30f, r), kDown);
    check("hand just over the line (0.50 m)", takesHold(foot, -0.90f, 0.30f, 0.50f, r), kRefused);
    check("hand reached down, CLIMB_LOW off", takesHold(foot, -0.90f, 0.30f, 0.30f, noLow), kRefused);
    check("hand reached down, a seated player (floor unknown)", takesHold(foot, -0.90f, 0.30f, -1.0f, r), kRefused);
    check("hand reached up", takesHold(foot, 0.10f, 0.20f, 1.70f, r), kUp);
    check("hand reached out", takesHold(foot, -0.40f, 0.60f, 1.10f, r), kOut);
    check("in the air", takesHold(air, -0.80f, 0.10f, 0.70f, r), kAir);
    check("he hangs", takesHold(hangs, -0.80f, 0.10f, 0.70f, r), kHangs);
    // (the player's refused squeezes, 2026-12-21: frames 23200, 50685, 21627)
    check("before the chest, standing", takesHold(foot, -0.33f, 0.36f, 1.05f, r), kFront);
    check("before the chest, the left hand", takesHold(foot, -0.35f, 0.29f, 1.03f, r), kFront);
    check("before the chest, the lowest of them", takesHold(foot, -0.38f, 0.33f, 1.00f, r), kFront);
    check("before the chest, walking (a roll) or riding", takesHold(walks, -0.33f, 0.36f, 1.05f, r), kRefused);
    check("before the chest, CLIMB_FRONT off", takesHold(foot, -0.33f, 0.36f, 1.05f, noFront), kRefused);
    check("a hand on the chest", takesHold(foot, -0.30f, 0.10f, 1.10f, r), kRefused);
    check("on a colossus, the hand hanging", takesHold(boss, -0.75f, 0.20f, 0.80f, r), kBoss);
    check("on a colossus, walking", takesHold(bossWalks, -0.75f, 0.20f, 0.80f, r), kBoss);
    check("on a colossus, CLIMB_BOSS off", takesHold(boss, -0.75f, 0.20f, 0.80f, noBoss), kRefused);
    {
        // EARLY_CATCH, at 60 frames a second: B at frame 0, in the air from 1, the touch at 17
        const auto run = [&](const char *what, int touch, int close, bool ready, bool wantHeld, double grace = 0.35)
        {
            Early e;
            bool hangs = false, held = false, lost = false, r1 = false;
            for (int f = 0; f < 120; ++f)
            {
                const bool closed = f >= close;
                const bool air = f >= 1 && f < 60 && !hangs && !lost;
                if (f == touch && (r1 || closed))
                    hangs = true;
                else if (f == touch)
                    lost = true;
                r1 = early(e, f == 0, air && !hangs, hangs, ready, closed, 1.0 / 60.0, grace) || closed;
                if (hangs && !r1)
                    hangs = false, lost = true;
                held = hangs;
            }
            const bool ok = held == wantHeld && !e.down;
            failed += ok ? 0 : 1;
            std::printf("%s early catch, %s: %s\n", ok ? "ok  " : "FAIL", what, held ? "he holds" : "he does not hold");
        };
        const auto seen = [&](int after, bool want, bool old)
        {
            const unsigned long long asked = 400, yes = asked + 1, now = asked + after;
            const bool got = old ? now - yes < 30u : seenLately(now, yes), ok = got == want;
            failed += ok ? 0 : 1;
            std::printf("%s on a colossus, %d frames after the yes%s: %s\n", ok ? "ok  " : "FAIL", after, old ? " (the old way: the fault)" : "", got ? "yes" : "no");
        };
        seen(0, false, true), seen(0, true, false), seen(1, true, false), seen(2, true, false), seen(3, true, false), seen(29, true, false), seen(30, false, false);
        run("a hand closed 4 frames after the touch", 17, 21, true, true);
        run("a hand closed 8 frames after the touch", 17, 25, true, true);
        run("a hand closed before the touch", 17, 10, true, true);
        run("no hand closes", 17, 1000, true, false);
        run("a hand closed a second late", 17, 77, true, false);
        run("no colossus near or no hand up", 17, 21, false, false);
        run("switched off", 17, 21, true, false, 0.0);
        run("nothing touched: R1 is let go", 1000, 1000, true, false);
    }
    std::printf("%s (%d failed)\n", failed ? "FAILED" : "all passed", failed);
    return failed ? 1 : 0;
}
