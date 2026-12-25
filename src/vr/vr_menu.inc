// vr_menu.inc: the VR settings menu. Included in native_vr.cpp, inside its unnamed namespace.
//
// A panel 0.9 m square that hangs 1.3 m before the head where it was opened, sent to the headset as its own layer
// (an OpenXR quad layer: the runtime draws it over the game's picture, so its text is as sharp as the headset can
// show and none of the game's renderer is touched). The idea of a settings panel as a quad layer is the one
// RDRVR uses (Disonomouss, MIT); no code of it is copied.
//
// Opened by the left Menu button held 1 s (a short press is still the game's Start). Left stick up and down picks a
// row, left and right changes it, A does a row's action or steps its value, B or Menu closes. While it is open the
// game gets no buttons and no sticks. What is changed acts at once and is written to vr-menu.cfg beside the
// profile's other files, and read back at the next start: over the defaults, under a --set of the same setting. Only rows that differ from the defaults are written.
struct MenuItem
{
    const char *label, *key;
    int kind = 0; // 0 an action, 1 a number, 2 on/off, 3 one of a few
    float *f = nullptr;
    bool *b = nullptr;
    int *i = nullptr;
    float lo = 0, hi = 1, step = 0.1f;
    const char *unit = "";
    int choices = 0, value[4] = {0, 0, 0, 0};
    const char *name[4] = {"", "", "", ""};
    int action = 0; // 1 recentre, 2 first/third person, 3 all back to the defaults, 4 close
    const char *off = nullptr; // what a number shows at its lowest value (e.g. "off")
};
struct VrMenu
{
    std::mutex m;
    std::vector<MenuItem> items;
    bool open = false, dirty = true, place = false, swallow = false, loaded = false;
    int row = 0;
    double navAt[2] = {0, 0};
    int navDir[2] = {0, 0}, navCount[2] = {0, 0};
    bool aWas = false, bWas = false;
    unsigned long long changes = 0, opens = 0;
    double openedAt = 0;
    // the layer
    XrSwapchain chain = XR_NULL_HANDLE;
    std::vector<uint32_t> images;
    uint32_t index = 0;
    bool ready = false, acquired = false, failed = false;
    XrPosef pose{{0, 0, 0, 1}, {0, 0, 0}};
    float headP[3] = {0, 1.5f, 0}, headQ[4] = {0, 0, 0, 1}; // the head in the local space, each frame
    std::vector<uint8_t> pixels;                             // RGBA, bottom row first
    std::string file;
} g_menu;
const uint32_t kMenuW = 1024, kMenuH = 1024;

void menuBuild()
{
    VrMenu &u = g_menu;
    if (!u.items.empty())
        return;
    Settings &s = settingsLive();
    const auto act = [&](const char *label, int action)
    {
        MenuItem it;
        it.label = label, it.key = "", it.kind = 0, it.action = action;
        u.items.push_back(it);
    };
    const auto num = [&](const char *label, const char *key, float *f, float lo, float hi, float step, const char *unit, const char *off = nullptr)
    {
        MenuItem it;
        it.label = label, it.key = key, it.kind = 1, it.f = f, it.lo = lo, it.hi = hi, it.step = step, it.unit = unit, it.off = off;
        u.items.push_back(it);
    };
    const auto flag = [&](const char *label, const char *key, bool *b)
    {
        MenuItem it;
        it.label = label, it.key = key, it.kind = 2, it.b = b;
        u.items.push_back(it);
    };
    const auto pick = [&](const char *label, const char *key, int *i, std::initializer_list<std::pair<int, const char *>> of)
    {
        MenuItem it;
        it.label = label, it.key = key, it.kind = 3, it.i = i;
        for (const auto &o : of)
            if (it.choices < 4)
                it.value[it.choices] = o.first, it.name[it.choices] = o.second, ++it.choices;
        u.items.push_back(it);
    };
    act("Recentre, and measure my height again", 1);
    pick("Moving in the room", "head_lock", &s.headLock, {{3, "lean, then follow"}, {1, "view fixed to his head"}, {2, "fixed along the floor"}, {0, "free"}});
    num("Lean distance before the view follows", "head_leash", &s.headLeash, 0.05f, 0.60f, 0.05f, " m");
    num("Wait before it follows", "head_leash_wait", &s.headLeashWait, 0.0f, 1.5f, 0.05f, " s");
    num("World size (1 = sized to your height; more = the world bigger)", "world_size", &s.worldSize, 0.80f, 1.25f, 0.05f, "x");
    num("Eye picture size (lower: less sharp, smoother if the PC can't keep up)", "eye_res", &s.eyeRes, 0.5f, 1.0f, 0.05f, "x");
    flag("Fast leaves, grass and fur (off: drawn as the PS2 did, slower)", "fast_edges", &s.fastEdges);
    flag("Eye picture size goes down by itself when the PC can't keep up", "auto_res", &s.autoRes);
    flag("Head bob while walking", "head_bob", &s.headBob);
    pick("His body in the view", "body_show", &s.bodyShow, {{1, "only his arms while holding on"}, {2, "only his arms, always"}, {3, "only his hands, always"}, {0, "his whole body"}});
    num("Steady view while holding on", "climb_steady", &s.climbSteady, 0.0f, 1.0f, 0.05f, " s", "off");
    flag("Climb with the hands (off: any squeeze grabs, the stick climbs)", "climb_hands", &s.climbHands);
    flag("The hands move him where they pull (off: a pull pushes the game's stick)", "climb_physical", &s.climbPhysical);
    flag("Holding on with no hand closed, the view keeps its place on him (off: it follows his animated head)", "climb_seat", &s.climbSeat);
    flag("A grab brings the hand onto what he took hold of (the view glides)", "climb_snap", &s.climbSnap);
    flag("Ledges too: the view hangs from the hands (never tried yet; off: ledges as before)", "climb_ledges", &s.climbLedges);
    flag("Hanging from a ledge: locked to it, his own hands grip its edge (over the row above)", "ledge_lock", &s.ledgeLock);
    num("Holding on: keep the view this far out of a colossus's body", "skin_keep", &s.skinKeep, 0.0f, 0.50f, 0.05f, " m", "off");
    flag("Shaken on the fur: the view moves with him (off: stays where the hands hold)", "shake_lock", &s.shakeLock);
    num("Hanging from a ledge: push the hands down this far to climb over", "climb_over", &s.climbOver, 0.15f, 0.60f, 0.05f, " m");
    flag("Holding on: his body is drawn under you (off: where the game has it)", "climb_body", &s.climbBody);
    num("Hand over hand: a hand let go keeps its hold this long for the other to close", "climb_swap", &s.climbSwap, 0.0f, 0.40f, 0.05f, " s", "off");
    flag("Hanging from a ledge: pushing the hands down presses jump (pulls you over)", "climb_over_jump", &s.climbOverJump);
    flag("Jump goes where you look (off: where the stick points)", "jump_gaze", &s.jumpGaze);
    num("B pressed while a colossus shakes or swings you waits for it to end", "ledge_jump_wait", &s.ledgeJumpWait, 0.0f, 10.0f, 0.5f, " s", "off");
    flag("Stab only with the right trigger held (off: any raise of the sword hand)", "stab_trigger", &s.stabTrigger);
    flag("Stab while crouched on the ground too", "stab_crouch", &s.stabCrouch);
    num("Wrists: the forearm's share of a hand's turn", "forearm_twist", &s.forearmTwist, 0.0f, 1.0f, 0.1f, "", "off");
    num("A quick stab hits at least this hard (holding the sword up longer hits harder)", "stab_power", &s.stabPower, 0.0f, 100.0f, 10.0f, "%", "only by holding");
    num("A squeezed hand takes hold from this height (from the eyes)", "climb_reach_up", &s.climbReachUp, -0.60f, 0.20f, 0.05f, " m");
    num("Or from this far out from the head", "climb_reach_out", &s.climbReachOut, 0.20f, 0.80f, 0.05f, " m");
    num("Or reached down this near the floor (the fur at your feet on a colossus)", "climb_low", &s.climbLow, 0.0f, 0.90f, 0.05f, " m", "off");
    num("Or held before the chest, this far under the eyes at most (standing)", "climb_front", &s.climbFront, 0.0f, 0.70f, 0.05f, " m", "off");
    flag("Standing on a colossus: any squeeze takes hold, wherever the hand is", "climb_boss", &s.climbBoss);
    num("Old climbing: pull of the hand for a full move", "climb_pull", &s.climbPull, 0.10f, 0.50f, 0.02f, " m");
    num("Old climbing: seconds a pull keeps him climbing", "climb_ease", &s.climbEase, 0.3f, 5.0f, 0.1f, " s");
    num("Old climbing: how much a pull moves the view at once", "climb_view", &s.climbView, 0.0f, 1.0f, 0.1f, "", "off");
    pick("Turning", "turn", &s.turn, {{1, "snap"}, {2, "smooth"}, {0, "off"}});
    num("Snap turn angle", "snap_deg", &s.snapDeg, 15.0f, 90.0f, 15.0f, " deg");
    num("Smooth turn speed", "turn_speed", &s.turnSpeed, 30.0f, 240.0f, 15.0f, " deg/s");
    num("Dark rim while moving", "vignette", &s.vignette, 0.0f, 1.0f, 0.1f, "", "off");
    num("Swing speed for an attack", "swing_speed", &s.swingSpeed, 1.5f, 6.0f, 0.25f, " m/s");
    flag("The burning stick (eleventh colossus) is swung by waving it", "torch_wave", &s.torchWave);
    num("Sword tilt", "weapon_tilt", &s.weaponTiltDeg, -45.0f, 45.0f, 5.0f, " deg");
    num("Controller angle (PS VR2 and others: until the sword sits straight in his fist)", "grip_pitch", &s.gripPitchDeg, -90.0f, 90.0f, 5.0f, " deg");
    flag("X and Y together: Start (tap) and this menu (hold 1 s)", "xy_menu", &s.xyMenu);
    flag("On Agro: A spurs him (PS VR2: Cross; off: A holds on)", "ride_a_spur", &s.rideASpur);
    flag("On Agro: right stick up keeps the view on the colossus (up again: along Agro)", "ride_lock", &s.rideLock);
    flag("Saving at a shrine: buttons and stick as in a menu (A yes, stick moves the cursor)", "dialog_pad", &s.dialogPad);
    flag("Bow: right trigger takes the string anywhere", "bow_trigger", &s.bowTrigger);
    flag("Bow: the arrow lies on the bow and the string follows the hand", "bow_arrow", &s.bowArrow);
    pick("Bow: the aiming mark", "aim_mark", &s.aimMark, {{1, "where the arrow points"}, {2, "none"}, {0, "the game's own"}});
    pick("The raised sword's light is aimed by", "sword_light", &s.swordLight, {{1, "the blade"}, {2, "looking"}, {0, "the game's camera"}});
    flag("Left trigger is the action button (save, pray)", "action_trigger", &s.actionTrigger);
    flag("Weapon holsters on the body", "holsters", &s.holsters);
    flag("No bow from the hip while holding on (a grab by the hip is a grab)", "holsters_climb_off", &s.holstersClimbOff);
    flag("Hand at the mouth calls Agro", "whistle", &s.whistle);
    flag("Buttons: B jump, A crouch (off: the old layout)", "buttons_new", &s.buttonsNew);
    num("The game's own camera turns after my head (what it draws and loads)", "cam_follow", &s.camFollow, 0.0f, 1.0f, 1.0f, "", "off");
    act("Switch first person / third person", 2);
    act("Quick save here (the game's whole state, as F5)", 5);
    act("Load the quick save (as F8)", 6);
    flag("Stab forward too: trigger held, pull the hand back, then thrust", "stab_forward", &s.stabForward);
    flag("Scenery behind the game's own camera is drawn when I look at it", "cull_depth", &s.cullDepth);
    num("Jump at a colossus, a hand up: he catches hold and waits this long for the squeeze", "early_catch", &s.earlyCatch, 0.0f, 0.60f, 0.05f, " s", "off");
    flag("Pulls made while a colossus shakes you are climbed as soon as he can move", "shake_pull", &s.shakePull);
    flag("A stab that would miss the fur finds the fur he holds", "stab_find", &s.stabFind);
    flag("Stab while he clings to level fur too", "stab_flat", &s.stabFlat);
    flag("Small arm moves are enough to stab with the trigger held", "stab_easy", &s.stabEasy);
    num("On Agro: the view goes forward with him as he leans at a gallop", "ride_lean", &s.rideLean, 0.0f, 1.0f, 0.25f, "", "off");
    num("Getting on and off Agro: the picture goes dark", "ride_fade", &s.rideFade, 0.0f, 1.0f, 0.5f, "", "off");
    flag("Holding on, the stick and the jumps go by the surface he holds (off: by the game's camera)", "stick_body", &s.stickBody);
    flag("Cheat: his grip never tires", "endless_grip", &s.endlessGrip);
    flag("Cheat: every part of a colossus can be climbed", "grab_any", &s.grabAny);
    act("Put every setting back to its default", 3);
    act("Close", 4);
}
std::string menuValue(const MenuItem &it)
{
    char t[64] = "";
    if (it.kind == 1)
    {
        if (it.off && *it.f <= it.lo + it.step * 0.25f)
            return it.off;
        std::snprintf(t, sizeof t, it.step >= 1.0f ? "%.0f%s" : it.step >= 0.1f ? "%.1f%s" : "%.2f%s", static_cast<double>(*it.f), it.unit);
    }
    else if (it.kind == 2)
        std::snprintf(t, sizeof t, "%s", *it.b ? "on" : "off");
    else if (it.kind == 3)
    {
        for (int c = 0; c < it.choices; ++c)
            if (it.value[c] == *it.i)
                return it.name[c];
        std::snprintf(t, sizeof t, "%d", *it.i);
    }
    return t;
}
std::string menuFile()
{
    if (const char *f = env("SOTC_VR_MENU_FILE"))
        return f;
    if (const char *d = env("PS2X_STATE_DIR"))
        return std::string(d) + "/../vr-menu.cfg";
    return "vr-menu.cfg";
}
void menuSave()
{
    VrMenu &u = g_menu;
    if (FILE *f = std::fopen(u.file.c_str(), "w"))
    {
        std::fprintf(f, "# Written by the VR menu (left Menu held 1 s). One setting a line; delete the file to go back to the defaults.\n");
        // (only the rows that differ from the build's defaults: a later build's new default is not held back by this file)
        static const Settings defaults;
        const char *base = reinterpret_cast<const char *>(&settingsLive()), *from = reinterpret_cast<const char *>(&defaults);
        for (const MenuItem &it : u.items)
            if (it.kind == 1 && std::fabs(*it.f - *reinterpret_cast<const float *>(from + (reinterpret_cast<const char *>(it.f) - base))) > it.step * 0.25f)
                std::fprintf(f, "%s=%g\n", it.key, static_cast<double>(*it.f));
            else if (it.kind == 2 && *it.b != *reinterpret_cast<const bool *>(from + (reinterpret_cast<const char *>(it.b) - base)))
                std::fprintf(f, "%s=%d\n", it.key, *it.b ? 1 : 0);
            else if (it.kind == 3 && *it.i != *reinterpret_cast<const int *>(from + (reinterpret_cast<const char *>(it.i) - base)))
                std::fprintf(f, "%s=%d\n", it.key, *it.i);
        std::fclose(f);
    }
    else if (u.changes < 3)
        std::fprintf(stderr, "[vr-menu] the settings file %s cannot be written\n", u.file.c_str());
}
bool menuSetAtStart(const MenuItem &it);
// (once, at the first eye frame: what the menu wrote last time is put over the defaults)
void menuLoad()
{
    VrMenu &u = g_menu;
    std::lock_guard<std::mutex> lock(u.m);
    if (u.loaded)
        return;
    u.loaded = true;
    menuBuild();
    u.file = menuFile();
    FILE *f = std::fopen(u.file.c_str(), "r");
    if (!f)
    {
        std::fprintf(stderr, "[vr-menu] no saved settings (%s): the defaults\n", u.file.c_str());
        return;
    }
    char line[256];
    int read = 0;
    while (std::fgets(line, sizeof line, f))
    {
        char *eq = std::strchr(line, '=');
        if (line[0] == '#' || !eq)
            continue;
        *eq = 0;
        const double v = std::atof(eq + 1);
        for (MenuItem &it : u.items)
            if (it.kind != 0 && std::strcmp(it.key, line) == 0 && !menuSetAtStart(it))
            {
                if (it.kind == 1)
                    *it.f = std::clamp(static_cast<float>(v), it.lo, it.hi);
                else if (it.kind == 2)
                    *it.b = v != 0.0;
                else
                    for (int c = 0; c < it.choices; ++c)
                        if (it.value[c] == static_cast<int>(v))
                            *it.i = it.value[c];
                ++read;
            }
    }
    std::fclose(f);
    std::fprintf(stderr, "[vr-menu] %d saved settings read from %s\n", read, u.file.c_str());
}
bool menuIsOpen() { return g_menu.open; }
bool menuFailed() { return g_menu.failed; }
// A row's setting as --set names it (SOTC_VR_HEAD_LEASH for head_leash): one given at the start wins over the file.
bool menuSetAtStart(const MenuItem &it)
{
    std::string name = "SOTC_VR_";
    for (const char *c = it.key; *c; ++c)
        name += static_cast<char>(std::toupper(static_cast<unsigned char>(*c)));
    if (std::strcmp(it.key, "buttons_new") == 0)
        name = "SOTC_VR_BUTTONS";
    return env(name.c_str()) != nullptr;
}
void menuSet(bool open, const char *why)
{
    VrMenu &u = g_menu;
    std::lock_guard<std::mutex> lock(u.m);
    if (u.open == open)
        return;
    menuBuild();
    u.open = open, u.dirty = true;
    if (open)
        u.place = true, u.row = 0, ++u.opens, u.openedAt = nowS();
    else
        u.swallow = true; // (the button that closed it is not the game's)
    std::fprintf(stderr, "[vr-menu] %s (%s)\n", open ? "opened" : "closed", why);
}
// A key of the menu: 'u' up, 'd' down, 'l' left, 'r' right, 'a' the row's action, 'b' close.
void menuKey(char k)
{
    VrMenu &u = g_menu;
    bool close = false;
    {
        std::lock_guard<std::mutex> lock(u.m);
        if (!u.open || u.items.empty())
            return;
        const int n = static_cast<int>(u.items.size());
        MenuItem &it = u.items[static_cast<size_t>(u.row)];
        const auto changed = [&]
        {
            ++u.changes;
            std::fprintf(stderr, "[vr-menu] %s: %s\n", it.label, menuValue(it).c_str());
            menuSave();
        };
        if (k == 'u')
            u.row = (u.row + n - 1) % n;
        else if (k == 'd')
            u.row = (u.row + 1) % n;
        else if (k == 'b')
            close = true;
        else if (k == 'l' || k == 'r' || k == 'a')
        {
            const int dir = k == 'l' ? -1 : 1;
            if (it.kind == 1)
            {
                // (A steps up and goes round to the lowest; left and right stop at the ends)
                float v = *it.f + it.step * static_cast<float>(dir);
                v = k == 'a' && v > it.hi + it.step * 0.5f ? it.lo : std::clamp(v, it.lo, it.hi);
                *it.f = std::round(v / it.step) * it.step;
                changed();
            }
            else if (it.kind == 2)
                *it.b = !*it.b, changed();
            else if (it.kind == 3)
            {
                int at = 0;
                for (int c = 0; c < it.choices; ++c)
                    if (it.value[c] == *it.i)
                        at = c;
                *it.i = it.value[(at + it.choices + dir) % it.choices];
                changed();
            }
            else if (k == 'a')
            {
                if (it.action == 1)
                    x.recentreRequest = true, std::fprintf(stderr, "[vr-menu] recentre asked for\n");
                else if (it.action == 2)
                    g_viewToggle = true, std::fprintf(stderr, "[vr-menu] view change asked for\n");
                else if (it.action == 3)
                {
                    static const Settings defaults;
                    Settings &s = settingsLive();
                    const char *base = reinterpret_cast<const char *>(&s), *from = reinterpret_cast<const char *>(&defaults);
                    for (MenuItem &o : u.items)
                        if (o.kind == 1)
                            *o.f = *reinterpret_cast<const float *>(from + (reinterpret_cast<const char *>(o.f) - base));
                        else if (o.kind == 2)
                            *o.b = *reinterpret_cast<const bool *>(from + (reinterpret_cast<const char *>(o.b) - base));
                        else if (o.kind == 3)
                            *o.i = *reinterpret_cast<const int *>(from + (reinterpret_cast<const char *>(o.i) - base));
                    ++u.changes;
                    menuSave();
                    std::fprintf(stderr, "[vr-menu] every setting back to its default\n");
                }
                else if (it.action == 4)
                    close = true;
                else if (it.action == 5 || it.action == 6)
                    g_stateAsk.store(it.action - 4, std::memory_order_relaxed), close = true, std::fprintf(stderr, "[vr-menu] quick %s asked for\n", it.action == 5 ? "save" : "load");
            }
        }
        u.dirty = true;
    }
    if (close)
        menuSet(false, "closed from the menu");
}
// The pad while the menu is open: the left stick and A, B are the menu's; the game gets nothing.
void menuPad(uint32_t &b, float axes[4], bool aBtn, bool bBtn, double now)
{
    VrMenu &u = g_menu;
    if (!u.open)
    {
        if (u.swallow)
        {
            if (b == 0u && !aBtn && !bBtn)
                u.swallow = false;
            b = 0u;
        }
        u.aWas = aBtn, u.bWas = bBtn;
        return;
    }
    // (a panel that cannot be shown must not keep the buttons: it closes itself)
    if (!x.fake && (u.failed || (!u.ready && nowS() - u.openedAt > 2.0)))
    {
        std::fprintf(stderr, "[vr-menu] the panel could not be shown (%s): closed, the buttons are the game's again\n", u.failed ? "its layer was refused" : "no picture of it after 2 s");
        menuSet(false, "not shown");
        return;
    }
    // (a held stick repeats: after 0.4 s, then eight times a second)
    const int want[2] = {axes[1] < -0.6f ? -1 : axes[1] > 0.6f ? 1 : 0, axes[0] < -0.6f ? -1 : axes[0] > 0.6f ? 1 : 0};
    for (int k = 0; k < 2; ++k)
    {
        if (want[k] != u.navDir[k])
            u.navDir[k] = want[k], u.navCount[k] = 0, u.navAt[k] = now;
        if (want[k] != 0 && now >= u.navAt[k])
        {
            menuKey(k == 0 ? (want[k] < 0 ? 'u' : 'd') : (want[k] < 0 ? 'l' : 'r'));
            u.navAt[k] = now + (u.navCount[k]++ == 0 ? 0.4 : 0.125);
        }
    }
    if (aBtn && !u.aWas)
        menuKey('a');
    if (bBtn && !u.bWas)
        menuKey('b');
    u.aWas = aBtn, u.bWas = bBtn;
    b = 0u;
    for (int i = 0; i < 4; ++i)
        axes[i] = 0.0f;
}
// The panel's picture, drawn with the system's own text drawing (GDI) into u.pixels.
void menuRender()
{
    VrMenu &u = g_menu;
    const int W = static_cast<int>(kMenuW), H = static_cast<int>(kMenuH);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = W, bi.bmiHeader.biHeight = -H; // (top row first)
    bi.bmiHeader.biPlanes = 1, bi.bmiHeader.biBitCount = 32, bi.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bm = dc ? CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
    u.pixels.assign(static_cast<size_t>(W) * H * 4u, 255);
    if (!dc || !bm || !bits)
    {
        if (dc)
            DeleteDC(dc);
        return;
    }
    HGDIOBJ oldBm = SelectObject(dc, bm);
    const auto fill = [&](int x0, int y0, int x1, int y1, COLORREF c)
    {
        RECT r{x0, y0, x1, y1};
        HBRUSH br = CreateSolidBrush(c);
        FillRect(dc, &r, br);
        DeleteObject(br);
    };
    const auto font = [](int px, int weight) { return CreateFontA(-px, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, "Segoe UI"); };
    const auto text = [&](const char *t, int x0, int y0, int x1, int y1, COLORREF c, UINT how)
    {
        RECT r{x0, y0, x1, y1};
        SetTextColor(dc, c);
        DrawTextA(dc, t, -1, &r, how | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    };
    fill(0, 0, W, H, RGB(20, 22, 26));
    fill(0, 0, W, 92, RGB(34, 38, 46));
    SetBkMode(dc, TRANSPARENT);
    HFONT fTitle = font(44, FW_SEMIBOLD), fRow = font(29, FW_NORMAL), fBold = font(29, FW_SEMIBOLD), fFoot = font(24, FW_NORMAL);
    HGDIOBJ oldFont = SelectObject(dc, fTitle);
    text("VR settings", 40, 0, W - 40, 92, RGB(240, 240, 235), DT_LEFT);
    // (a page that scrolls with the picked row, each row as high as its text needs. Until 2026-12-23 every row was put on
    // one page: 66 rows of 12 pixels for letters of 29, drawn over each other - "all of the text is crammed together".)
    const int n = static_cast<int>(u.items.size()), top = 104, bottom = H - 70, view = bottom - top, right = W - 56;
    const auto valueOf = [&](const MenuItem &it, bool sel) { return it.kind == 0 ? std::string(sel ? "press A" : "") : (sel ? "<  " : "") + menuValue(it) + (sel ? "  >" : ""); };
    std::vector<int> at(static_cast<size_t>(n) + 1u, 0), lines(static_cast<size_t>(n), 0), wide(static_cast<size_t>(n), 0);
    SelectObject(dc, fBold); // (measured as picked, the widest it gets: a row keeps its height as the pick moves)
    for (int i = 0; i < n; ++i)
    {
        const MenuItem &it = u.items[static_cast<size_t>(i)];
        const std::string v = valueOf(it, true);
        SIZE size{};
        GetTextExtentPoint32A(dc, v.c_str(), static_cast<int>(v.size()), &size);
        RECT r{40, 0, right - static_cast<int>(size.cx) - 28, 10};
        wide[static_cast<size_t>(i)] = r.right;
        DrawTextA(dc, it.label, -1, &r, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT);
        lines[static_cast<size_t>(i)] = r.bottom - r.top;
        at[static_cast<size_t>(i) + 1u] = at[static_cast<size_t>(i)] + (r.bottom - r.top) + 16;
    }
    const auto y = [&](int i) { return at[static_cast<size_t>(i)]; };
    int first = 0; // (the picked row in the middle of the page, but no empty space under the last one)
    while (first < u.row && (y(u.row) + y(u.row + 1)) / 2 - y(first) > view / 2 && y(n) - y(first) > view)
        ++first;
    int last = first;
    for (; last < n && y(last + 1) - y(first) <= view; ++last)
    {
        const MenuItem &it = u.items[static_cast<size_t>(last)];
        const int y0 = top + y(last) - y(first), y1 = top + y(last + 1) - y(first);
        const bool sel = last == u.row;
        if (sel)
            fill(16, y0, right + 16, y1, RGB(66, 96, 150));
        SelectObject(dc, sel ? fBold : fRow);
        SetTextColor(dc, sel ? RGB(255, 255, 255) : it.kind == 0 ? RGB(200, 215, 240) : RGB(215, 215, 210));
        RECT r{40, y0 + 8, wide[static_cast<size_t>(last)], y0 + 8 + lines[static_cast<size_t>(last)]};
        DrawTextA(dc, it.label, -1, &r, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
        text(valueOf(it, sel).c_str(), 40, y0, right, y1, sel ? RGB(255, 255, 255) : RGB(150, 200, 255), DT_RIGHT);
    }
    if (y(n) > view)
    {
        fill(W - 26, top, W - 16, bottom, RGB(40, 44, 52));
        fill(W - 26, top + view * y(first) / y(n), W - 16, last == n ? bottom : top + view * y(last) / y(n), RGB(120, 150, 200));
    }
    SelectObject(dc, fFoot);
    char count[32];
    std::snprintf(count, sizeof count, "%d of %d", u.row + 1, n);
    text(count, 40, 0, W - 40, 92, RGB(170, 175, 180), DT_RIGHT);
    fill(0, H - 58, W, H, RGB(34, 38, 46));
    text("Left stick: pick and change      A: do / next      B or Menu: close      Kept for next time", 40, H - 58, W - 40, H, RGB(170, 175, 180), DT_LEFT);
    GdiFlush();
    const uint8_t *src = static_cast<const uint8_t *>(bits);
    for (int y = 0; y < H; ++y)
    {
        const uint8_t *in = src + static_cast<size_t>(y) * W * 4u;
        uint8_t *out = u.pixels.data() + static_cast<size_t>(H - 1 - y) * W * 4u; // (the layer's picture has its bottom row first)
        for (int px = 0; px < W; ++px)
            out[px * 4 + 0] = in[px * 4 + 2], out[px * 4 + 1] = in[px * 4 + 1], out[px * 4 + 2] = in[px * 4 + 0], out[px * 4 + 3] = 255;
    }
    SelectObject(dc, oldFont);
    SelectObject(dc, oldBm);
    DeleteObject(fTitle), DeleteObject(fRow), DeleteObject(fBold), DeleteObject(fFoot);
    DeleteObject(bm);
    DeleteDC(dc);
}
// (test only: the picture as a PPM, top row first)
void menuDump(const char *path)
{
    VrMenu &u = g_menu;
    if (FILE *f = std::fopen(path, "wb"))
    {
        std::fprintf(f, "P6\n%u %u\n255\n", kMenuW, kMenuH);
        for (uint32_t y = 0; y < kMenuH; ++y)
            for (uint32_t px = 0; px < kMenuW; ++px)
                std::fwrite(u.pixels.data() + (static_cast<size_t>(kMenuH - 1u - y) * kMenuW + px) * 4u, 1, 3, f);
        std::fclose(f);
    }
}
// Render thread, once an eye frame: is there a new picture to put into the layer? Gives the layer's GL texture
// (acquired) and the pixels; menuReleased() must follow the upload.
bool menuAcquireInner(uint32_t &texture, const uint8_t *&pixels)
{
    VrMenu &u = g_menu;
    std::lock_guard<std::mutex> lock(u.m);
    if (!u.open || x.fake || u.failed || x.session == XR_NULL_HANDLE || (u.ready && !u.dirty))
        return false;
    if (u.chain == XR_NULL_HANDLE)
    {
        XrSwapchainCreateInfo sc{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        sc.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
        sc.format = x.format;
        sc.sampleCount = 1, sc.width = kMenuW, sc.height = kMenuH, sc.faceCount = 1, sc.arraySize = 1, sc.mipCount = 1;
        if (!ok(a.xrCreateSwapchain(x.session, &sc, &u.chain), "xrCreateSwapchain (menu)"))
        {
            u.failed = true, u.chain = XR_NULL_HANDLE;
            return false;
        }
        uint32_t ic = 0;
        a.xrEnumerateSwapchainImages(u.chain, 0, &ic, nullptr);
        std::vector<XrSwapchainImageOpenGLKHR> imgs(ic, {XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR});
        a.xrEnumerateSwapchainImages(u.chain, ic, &ic, reinterpret_cast<XrSwapchainImageBaseHeader *>(imgs.data()));
        for (const XrSwapchainImageOpenGLKHR &im : imgs)
            u.images.push_back(im.image);
        std::fprintf(stderr, "[vr-menu] the panel's layer: %ux%u, %zu images\n", kMenuW, kMenuH, u.images.size());
    }
    menuRender();
    XrSwapchainImageAcquireInfo ai{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
    if (!ok(a.xrAcquireSwapchainImage(u.chain, &ai, &u.index), "xrAcquireSwapchainImage (menu)"))
        return false;
    XrSwapchainImageWaitInfo wi{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
    wi.timeout = XR_INFINITE_DURATION;
    const bool waited = ok(a.xrWaitSwapchainImage(u.chain, &wi), "xrWaitSwapchainImage (menu)");
    u.acquired = true;
    if (!waited || u.index >= u.images.size())
    {
        XrSwapchainImageReleaseInfo ri{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
        a.xrReleaseSwapchainImage(u.chain, &ri);
        u.acquired = false;
        return false;
    }
    u.dirty = false;
    texture = u.images[u.index], pixels = u.pixels.data();
    return true;
}
void menuReleasedInner()
{
    VrMenu &u = g_menu;
    std::lock_guard<std::mutex> lock(u.m);
    if (!u.acquired)
        return;
    XrSwapchainImageReleaseInfo ri{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    ok(a.xrReleaseSwapchainImage(u.chain, &ri), "xrReleaseSwapchainImage (menu)");
    u.acquired = false, u.ready = true;
}
// Eye thread, each frame: the head in the local space; a panel just opened is hung before it.
void menuHead(const float headP[3], const float headQ[4])
{
    VrMenu &u = g_menu;
    std::lock_guard<std::mutex> lock(u.m);
    if (!u.place)
        return;
    u.place = false;
    const float ahead[3] = {0, 0, -1};
    float f[3];
    quatRotate(headQ, ahead, f);
    const float yaw = std::atan2(-f[0], -f[2]), len = std::max(0.05f, std::hypot(f[0], f[2]));
    float q[4];
    quatYaw(yaw, q);
    u.pose.orientation = {q[0], q[1], q[2], q[3]};
    u.pose.position = {headP[0] + f[0] / len * 1.3f, headP[1] - 0.10f, headP[2] + f[2] / len * 1.3f};
}
// (test only, SOTC_VR_TEST_MENU="open,d,d,r,a,..."; one key every 0.4 s from the 20th second of a scripted run;
// with a dump folder set, the panel's picture after each key)
void menuTest(double t)
{
    static const char *script = env("SOTC_VR_TEST_MENU");
    static int done = 0;
    if (!script || t < 20.0)
        return;
    const int due = static_cast<int>((t - 20.0) / 0.4) + 1;
    while (done < due)
    {
        const char *p = script;
        for (int k = 0; k < done && p; ++k)
            p = std::strchr(p, ','), p = p ? p + 1 : nullptr;
        if (!p || !*p)
            return;
        ++done;
        if (std::strncmp(p, "open", 4) == 0)
            menuSet(true, "test");
        else
            menuKey(*p);
        VrMenu &u = g_menu;
        std::lock_guard<std::mutex> lock(u.m);
        menuRender();
        if (settings().dumpDir)
        {
            char path[512];
            std::snprintf(path, sizeof path, "%s/menu-%02d.ppm", settings().dumpDir, done);
            menuDump(path);
        }
        if (u.open && !u.items.empty())
            std::fprintf(stderr, "[vr-menu] test key %d '%.4s': row %d \"%s\" = %s\n", done, p, u.row, u.items[static_cast<size_t>(u.row)].label,
                         menuValue(u.items[static_cast<size_t>(u.row)]).c_str());
    }
}
