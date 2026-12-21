// Checks src/vr/vr_face_buttons.h: which game buttons the controllers' face buttons give, poll by poll.
// Build and run (the port's compiler; its bin folder on PATH for the run):
//   set TC=<port>\compiler\toolchain
//   %TC%\bin\g++.exe --sysroot=%TC% -B%TC%\bin\ -B%TC%\lib\ -idirafter %TC%\include -std=c++17 -I src/vr tools/checks/face_buttons_test.cpp -o face_test.exe
#include "vr_face_buttons.h"
#include <cstdio>

static int fails = 0;
static void expect(bool ok, const char *what)
{
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    fails += !ok;
}

int main()
{
    using vr_face::In;
    using vr_face::Out;
    bool latch = false;
    In in;
    in.play = true;

    in.a = true;
    Out o = vr_face::step(in, latch);
    expect(o.r1 && !o.cross, "on foot in play: A is R1 (grab, crouch)");
    in.onAgro = true;
    o = vr_face::step(in, latch);
    expect(o.cross && !o.r1, "on Agro: A is Cross (spur)");
    in.a = false, in.y = true;
    o = vr_face::step(in, latch);
    expect(o.cross, "on Agro: Y still spurs (Cross)");
    in.y = false, in.onAgro = false;

    // X and Y together: the second Menu button, nothing of theirs reaches the game
    in.x = true;
    o = vr_face::step(in, latch);
    expect(o.square && !o.menu, "X alone: Square");
    in.y = true;
    o = vr_face::step(in, latch);
    expect(o.menu && o.xyStarted && !o.square && !o.cross, "X then Y: Menu, no Square, no Cross");
    o = vr_face::step(in, latch);
    expect(o.menu && !o.xyStarted, "both still held: Menu goes on (a hold of 1 s opens the VR menu)");
    in.x = false;
    o = vr_face::step(in, latch);
    expect(o.menu && !o.cross && !o.square, "X let go first: Y alone sends nothing, Menu still held");
    in.y = false;
    o = vr_face::step(in, latch);
    expect(!o.menu && !latch, "both let go: Menu let go (a short hold is Start)");
    in.y = true;
    o = vr_face::step(in, latch);
    expect(o.cross && !o.menu, "Y alone afterwards: Cross again");
    in.y = false;

    // switched off
    in.xyMenu = false, in.x = in.y = true;
    o = vr_face::step(in, latch);
    expect(!o.menu && o.square && o.cross, "XY_MENU=0: X and Y are their own buttons");
    in.xyMenu = true, in.x = in.y = false;
    vr_face::step(in, latch);

    // outside play (menus, cutscenes): A Cross, Y Circle, B Triangle
    in.play = false, in.a = in.b = in.y = true;
    o = vr_face::step(in, latch);
    expect(o.cross && o.triangle && o.circle && !o.r1, "outside play: A Cross, B Triangle, Y Circle");
    in.onAgro = true;
    o = vr_face::step(in, latch);
    expect(o.cross && !o.r1, "outside play on Agro: A still Cross");
    in.onAgro = false;

    // the old layout
    in.fresh = false, in.play = true, in.a = true, in.b = true, in.y = true;
    o = vr_face::step(in, latch);
    expect(o.cross && o.circle && o.triangle && !o.r1, "old layout: A Cross, B Circle, Y Triangle");

    std::printf("%s (%d failed)\n", fails ? "FAILED" : "all passed", fails);
    return fails ? 1 : 0;
}
