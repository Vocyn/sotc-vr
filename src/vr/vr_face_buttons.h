// The controllers' face buttons as the game's buttons, one input poll at a time (a pure step, tested on its own by
// tools/checks/face_buttons_test.cpp).
//   In play (first person, the new layout): A the grab and crouch (R1), B the jump (Triangle), X the attack (Square),
//   Y the call and the spur (Cross). On Agro with RIDE_A_SPUR, A spurs him (Cross) instead of holding on.
//   Elsewhere (a menu, a cutscene, third person): A Cross, B Triangle (Circle with the old layout), X Square, Y Circle.
//   XY_MENU: X and Y pressed together are a second Menu button. From the moment both are down until both are let go
//   neither reaches the game, so letting one go a little before the other sends nothing stray.
//
// Part of the Shadow of the Colossus VR mod (GPL-3.0).
#pragma once

namespace vr_face
{
    struct In
    {
        bool a = false, b = false, x = false, y = false;
        bool fresh = true;   // BUTTONS: the new layout
        bool play = false;   // first person, in play
        bool onAgro = false; // riding, with RIDE_A_SPUR on
        bool xyMenu = true;  // XY_MENU
    };
    struct Out
    {
        bool r1 = false, cross = false, circle = false, square = false, triangle = false;
        bool menu = false;       // X and Y held as the second Menu button
        bool xyStarted = false;  // this poll is the one both came down together
    };
    // latch: kept between polls (false at the start).
    inline Out step(const In &in, bool &latch)
    {
        Out o;
        if (in.xyMenu && in.x && in.y && !latch)
            latch = o.xyStarted = true;
        else if (latch && !in.x && !in.y)
            latch = false;
        o.menu = latch;
        const bool play = in.fresh && in.play;
        if (in.a)
        {
            if (!play || in.onAgro)
                o.cross = true;
            else
                o.r1 = true;
        }
        if (in.b)
            (in.fresh ? o.triangle : o.circle) = true;
        if (in.x && !latch)
            o.square = true;
        if (in.y && !latch)
            (!in.fresh ? o.triangle : play ? o.cross : o.circle) = true;
        return o;
    }
}
