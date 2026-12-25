// The VR side of the Shadow of the Colossus VR mod (milestone 1): an OpenXR session on the native renderer's own
// OpenGL context, the eyes drawn by the GL backend's render thread from the newest recorded game frame at the
// headset's rate, the controllers merged into the game's pad.
//
// Ported from astromaddie/sotc-vr (GPL-3.0), commit 256b05a "an OpenXR eye loop on the native renderer's GL context",
// file PS2Recomp/ps2xRuntime/include/runtime/native_vr.h, for Windows and the port's 1.2.38 renderer. What changed:
// the Win32 OpenGL binding, the runtime found without a loader DLL (xr_loader.h), Touch controllers, the camera read
// through a callback so the port's sotc_native.cpp stays as it is, and a run without any headset (fake session).
//
// Everything is compiled only with PS2X_VR and runs only with SOTC_VR=1.
#pragma once

#include <cstdint>

namespace native_vr
{
    // SOTC_VR=1. Read once.
    bool enabled();

    // ---- game thread ----
    // First person (milestone 2): where the play space sits in the game's world for a frame. Its origin (the head's
    // place at the last recentre) is at `pos`, its forward (-z) along `fwd` (level), its up along `up`; all in world
    // coordinates and game units. Not valid: the play space rides on the game's camera (third person, cutscenes).
    struct Anchor
    {
        bool valid = false;
        float pos[3] = {}, fwd[3] = {0, 0, -1}, up[3] = {0, 1, 0};
    };
    struct FrameCamera
    {
        float clip[16] = {}; // the camera context's clip matrix (+0x5A0: projection x view), columns
        float view[16] = {}; // its view matrix (+0x1A0: world to camera), columns
        float bars = 0.0f;   // the cutscene bars' amount (0 none, 1 full)
        uint64_t gameFrame = 0;
        bool valid = false;
        // The frame was culled and drawn through the head's wide camera (cullView below): its draws carry that
        // camera's clip, and wideInv takes it back to the game's own (clip_game = wideInv x clip_wide). clip and view
        // above stay the game's own camera.
        bool wide = false;
        float wideInv[16] = {};
        // The game builds its camera partway through a frame (doit_cameraman_manager), so a frame's first draws are
        // made with the camera of the frame before. `split` is the number of draws recorded before the camera was
        // built (0: none, or it was not built this frame); those were drawn with the `before` camera.
        uint32_t split = 0;
        float beforeClip[16] = {}, beforeView[16] = {}, beforeWideInv[16] = {};
        bool beforeWide = false, beforeValid = false;
        // First person. `own`: clip and view are those of the camera the draws were really made with (the head's own
        // camera at the time the game culled: turned and moved to the head), so the eyes need no way back; wideInv
        // then takes a point of that camera's space (canonical sense) to the game camera's clip, for the flat picture. `cut`: the view jumped at this frame (into
        // or out of first person, a respawn): the eyes fade in from black.
        Anchor anchor;
        bool own = false, beforeOwn = false, cut = false;
    };
    // The camera a frame's first `split` draws were made with, as a FrameCamera of its own (invalid: use the frame's).
    FrameCamera cameraBefore(const FrameCamera &frame);
    // The game built its camera (game thread, from the mod's hook): the renderer's recording notes how many draws came
    // before (cameraEpoch changes).
    void bumpCameraEpoch();
    uint32_t cameraEpoch();
    // The mod's game hooks give a function that reads the camera the frame being ended was drawn with; the GL backend's
    // endFrame calls takeFrameCamera on the game thread, which calls it. No reader, or false from it: an invalid camera.
    using CameraReader = bool (*)(FrameCamera &out);
    void setCameraReader(CameraReader reader);
    FrameCamera takeFrameCamera();
    // What the game should cull for (game thread, once a game frame): the newest head orientation in the play space
    // and the tangents of the angles the culling camera must cover left, right, up and down (the two eyes' own fov on
    // each side plus the margin). False: no head yet, or not wanted (SOTC_VR_CULL=game, the identity test).
    bool cullView(float quat[4], float tanSide[4]);
    // The newest head pose in the play space (metres; false: none yet).
    bool headPose(float pos[3], float quat[4]);
    // A hand's height over the room's floor (metres), from the runtime's floor level (STAGE). Negative: not known - no
    // floor level, the hand not tracked, or a seated player (the last height read was not a standing person's).
    // SOTC_VR_TEST_HAND_FLOOR=<m>: both hands that high (tests).
    float handOverFloor(int hand);
    // First person, set by the game thread once a game frame: whether the pad is the first-person one (the right
    // stick turns the view and does not reach the game; the left stick is turned so that pushing it forward walks
    // where the head looks), and `basis`: the play space's forward's turn to the left of the game camera's (radians).
    void setFirstPerson(bool active, float basis);
    // The game's memory card save script is running (a shrine's "save?" and "format?" questions, drawn over play):
    // while it is, the pad is the game's own, as in its pause menu (A Cross, the stick as held), and no gesture
    // presses a button. Set by the game thread once a game frame (DIALOG_PAD).
    void setGameDialog(bool on);
    // The pad as the game is about to read it (sticks -1..1, y down), changed in place for first person.
    // (riding: the left stick reaches the game as it is held, not turned by the head's way; yaw is kept for the log)
    void setStickYaw(bool on, float yaw);
    void setStickBody(bool on); // the left stick goes to the game as it is held: he holds on (STICK_BODY)
    void firstPersonPad(float &lx, float &ly, float &rx, float &ry, float turn);
    float camFollowPush(); // what CAM_FOLLOW pushes the game's right stick by now
    void camSenseOk(bool ok);  // the body: he stands or walks, the only states the camera's answer to the stick is judged in
    void camFollowOk(bool ok); // the body: on foot (not while he holds on to a ledge or a colossus) // turn: right positive, as the stick is held
    float turnStick();     // the right stick's x as last read (game thread: turning)
    float upStick();       // the right stick's y, up positive (game thread: the lock on a colossus while riding)
    bool takeViewToggle(); // both sticks held in for 0.6 s: first person <-> third person
    float takeRecentreYaw(); // the head's yaw (left positive) taken out of the play space by recentres since the last call
    unsigned recentres();    // how many recentres so far
    // Hands (milestone 3). A controller's grip pose in the play space (metres), the newest; 0 left, 1 right.
    struct Hand
    {
        bool valid = false;
        float pos[3] = {}, quat[4] = {0, 0, 0, 1};
        float grip = 0; // the squeeze, 0..1
        float trigger = 0; // the index finger's trigger, 0..1
    };
    bool hand(int which, Hand &out);
    // A fresh squeeze of a grip inside a holster zone since the last call: 0 none, else zone (1 at the left hip: the
    // bow; 2 behind a shoulder: the sword) + 16 x hand. The zones hang on his body under the head (PLAN.md section 4:
    // a fresh squeeze only; refused ones are counted in the log).
    int takeHolsterGrab();
    // The world's scale now (WORLD_SCALE, or the player's height / 1.25 once it is known).
    float worldScale();
    // His body's turn in the play space (radians, left positive, as headYaw): the holsters hang on it (game thread).
    void setBodyYaw(float yaw);
    // A grip squeezed as the game's grab (not one a holster took). 0 left, 1 right.
    bool gripHeld(int which);
    // Whether a hand is in a holster zone now (a reach for a weapon is not a swing).
    bool inHolster(int which);
    // A buzz in a controller, asked for by the game thread (made by the eye loop).
    void pulse(int which, float amplitude, double seconds);
    void holdingOn(bool held); // (the game thread: he holds on to something - no holster draws then)
    // Pad buttons held down for as long as the game thread keeps asking (each game frame; 0 lets go).
    void holdButtons(uint32_t mask);
    // The game clock's tick, as the game thread last gave it (tests: pictures from a tick on).
    void setGameTick(uint64_t tick);
    uint64_t gameTick();
    // A hand's grip and trigger are taken by the mod itself for now (the bow's string: not the game's grab, not its
    // L2/R2, not a holster's squeeze). Game thread.
    void setHandTaken(int which, bool taken);
    // The picture darkened by the game thread (0 clear .. 1 black): getting on and off the horse. Eased by the eye loop.
    void setDim(float amount);
    void setSkinDark(float amount); // the same while the eyes are inside a colossus (vr_body, skinStep)
    float dim(double now);
    // Tests: the left stick held by the mod itself (x to the right, forward where the head looks), in place of the pad's.
    void holdStick(bool on, float x, float forward);
    // Pad buttons (kLeft ...) held down for a while on the game's pad: how a holster changes the weapon.
    void pressButtons(uint32_t mask, double seconds);
    // The left stick pushed by a pull of the hands while he hangs, added to the player's own (the game camera's
    // frame: x right, forward).
    void climbStick(float x, float forward);
    // JUMP_GAZE: the stick the game is to see while Triangle is down and 0.35 s after, in place of the player's own
    // (right of the head, forward where the head looks; `valid` false: the player's own stick stays)
    // (`lead`, s: Triangle is kept back this long after the press while the stick already points the way - on foot he
    // jumps the way his body faces, and needs a moment to turn to a gaze that is not where he faces)
    void jumpStick(bool valid, float x, float forward, float lead = 0.0f);
    void blockJump(bool on); // the player's own Triangle is kept from the game (0.2 s at most without a repeat)
    void testTouch();        // (tests, FAKE_HANDS=touch: he has just touched or caught the colossus)
    bool jumpAsked();        // the player's own Triangle at the pad's last read, kept from the game or not
    bool jumpDown(); // Triangle went to the game at the pad's last read
    // The left stick goes to the game at rest (called each frame it is wanted; it ends 0.2 s after the last call)
    void muteStick(bool on);
    // The left stick as the pad last gave it: the player's own (x right, forward) and the pull's share on top of it.
    void climbSticks(float &ownX, float &ownF, float &pullX, float &pullF);
    // A quick save (1) or its load (2) asked for from the VR menu since the last call; 0: none.
    int takeStateAsk();
    // The comfort vignette. The game thread says how fast he is moving (0 still .. 1 a run, or a smooth turn); the
    // eye loop asks how dark the picture's rim is now (0 with VIGNETTE off, the default).
    void setMotion(float amount);
    float vignette(double now);
    // While a session runs unfocused the game thread waits here (SOTC_VR_HOLD=1 only; off by default). Called by the
    // GL backend's endFrame.
    void holdWhileUnfocused();
    bool held();

    // ---- input thread ----
    // The controllers as the game's pad. Buttons are PadButton bits (pressed = 1), axes left x, left y, right x,
    // right y in -1..1 with y down. False while there is no live input (no session, unfocused, or a control still
    // held from before focus came back).
    enum PadButton : uint32_t
    {
        kCross = 1u << 0, kCircle = 1u << 1, kSquare = 1u << 2, kTriangle = 1u << 3,
        kL1 = 1u << 4, kR1 = 1u << 5, kL2 = 1u << 6, kR2 = 1u << 7, kL3 = 1u << 8, kR3 = 1u << 9,
        kStart = 1u << 10, kSelect = 1u << 11, kUp = 1u << 12, kDown = 1u << 13, kLeft = 1u << 14, kRight = 1u << 15,
    };
    bool pad(uint32_t &buttons, float axes[4]);

    // ---- render thread (the GL backend's eye loop, its GL context current) ----
    struct View
    {
        float pos[3] = {};             // metres, in the recentred play space (x right, y up, z back)
        float quat[4] = {0, 0, 0, 1};  // x y z w
        float fov[4] = {-1, 1, 1, -1}; // angle left, right, up, down (radians)
    };
    struct Frame
    {
        bool render = false;     // draw the eyes
        bool submit = false;     // a real OpenXR frame (xrBeginFrame done): end it with endFrame
        bool focused = false;
        int64_t displayTime = 0; // predictedDisplayTime (ns)
        int64_t period = 0;      // predictedDisplayPeriod (ns)
        View eye[2];
        View head;               // the head between the eyes
        double now = 0;          // seconds (steady clock)
        uint64_t index = 0;      // eye frames so far
        bool recentred = false;  // this frame applied a recentre
        bool recentredSystem = false; // ... the runtime's own (the headset's button)
    };
    // Instance, session, swapchains and actions on the current GL context; eye size out. False: no runtime or no
    // headset, the game runs flat. A forced run (SOTC_VR_FORCE_RENDER=1) without a headset starts a fake session:
    // the same eye loop on its own clock, with a scripted head and no OpenXR at all (fake() is true).
    bool start(uint32_t &eyeWidth, uint32_t &eyeHeight);
    bool fake();
    bool beginFrame(Frame &f);
    bool quit();
    // The eye swapchains (0 left, 1 right): the GL texture to draw into this frame (0 in a fake session: the eye loop
    // draws into textures of its own).
    uint32_t acquire(int eye);
    void release(int eye);
    void endFrame(const Frame &f, bool drawn, uint32_t width, uint32_t height);
    void stop();

    // ---- the eye maths ----
    struct Intrinsics
    {
        float inv[9] = {};         // rows: canonical camera space = inv x (clip x, clip y, clip w)
        float fwd[9] = {};         // its inverse
        float sign[3] = {1, 1, 1}; // canonical = sign x the game's camera space, axis by axis
        float fx = 0, fy = 0, cx = 0, cy = 0;
        float level[9] = {};       // rows: the play space's axes (right, up, back) in the canonical camera frame
        float origin[3] = {};      // the play space's origin in the canonical camera frame (game units); 0: at the camera
        float pitchDeg = 0, rollDeg = 0;
        bool ok = false;
    };
    Intrinsics intrinsics(const FrameCamera &camera);
    enum class EyeMode : int
    {
        Gameplay, // the game camera, levelled, plus the head's pose; the runtime's fov
        Identity, // the game camera and projection, both eyes (the replay purity gate)
    };
    // G: canonical camera space to the eye's clip (x, y, w rows; z row = w row). Depth (w) stays in game units at any
    // world scale, so the game's fog and near plane keep their distances.
    void eyeMatrix(const Intrinsics &in, const View &eye, EyeMode mode, float G[16]);
    // A draw's clip matrix to the eye's: G x [inv x (clip rows x, y, w); 0 0 0 1].
    void eyeClip(const float G[16], const Intrinsics &in, const float clip[16], float out[16]);
    // The cutscene screen's corners (top left, top right, bottom left, bottom right) in the play space, placed at yaw
    // `yaw` (radians) in front of a head at `height`; `aspect` = height / width of the picture.
    void cinemaCorners(float yaw, float height, float aspect, float out[4][3]);
    // The HUD plane's corners for a head view (yaw and pitch of the head, no roll).
    void hudCorners(const View &head, float aspect, float out[4][3]);
    // A play-space point into the eye's clip (x, y, w; z = w).
    void project(const View &eye, const float p[3], float clip[4]);
    // (tests) points in the play space for the eye dumps' log: where each falls in the left eye's picture
    void setDebugMarks(const float *xyz, int count);
    int debugMarks(float out[8][3]);
    // The mark of the drawn bow (AIM_MARK): a point of the play space, drawn in each eye where it is. No point: no mark.
    // A mark not set again for a quarter of a second goes away by itself.
    void setAimMark(const float *p);
    bool aimMark(float p[3]);
    void aimMarkCorners(const View &head, const float p[3], float out[4][3]);
    float headYaw(const View &v); // radians, 0 looking down -z, left positive

    // ---- settings (SOTC_VR_<KEY> at start) ----
    struct Settings
    {
        // WORLD_SCALE: apparent size (2 = the world twice as big). At 1.0 a game unit is a metre and Wander stands
        // 1.25 m tall (measured 2026-12-17 from an eye pair, docs/MILESTONE-1.md; sotc-vr measured 1.249), so 1.36
        // makes him 1.7 m.
        float worldScale = 1.36f;
        float headTranslation = 1.0f; // HEAD_TRANSLATION
        bool levelPitch = true;       // LEVEL_PITCH: the game camera's pitch and roll taken out
        float hudDistance = 1.5f;     // HUD_DISTANCE (m)
        float hudFovDeg = 50.0f;      // HUD_FOV: degrees tall the game's 448 lines are on the HUD plane
        float hudScale = 2.0f;        // HUD_SCALE: the HUD picture's scale over 512 x 448
        float cinemaDistance = 3.0f;  // CINEMA_DISTANCE (m)
        float cinemaWidth = 3.6f;     // CINEMA_WIDTH (m)
        bool cinema = false;          // CUTSCENES=screen: cutscenes on a flat screen (default: in 3D around the head)
        uint32_t eyeWidth = 0;        // EYE_WIDTH: eye image width (0: the runtime's recommended size), height follows
        float eyeScale = 1.0f;        // EYE_SCALE: on the recommended size (the headset's own pictures: set at the start only)
        float eyeRes = 1.0f;          // EYE_RES (0.5 to 1): the eyes are drawn at this part of that size and stretched to it; can change while playing
        bool fastEdges = true;        // FAST_EDGES (1): leaves, grass and fur drawn in two passes a mesh in the eyes, not triangle by triangle as the PS2 did
        bool autoRes = false;         // AUTO_RES (0): EYE_RES goes down by itself, to 0.6 at least, while the graphics card needs longer than a frame
                                      // of the headset, and back up when there is room (a player's 90 Hz headset at 3040x3100: 12 to 17 ms of 11)
        // MIRROR: what the desktop window shows during play. eye (default): the left eye's picture, cropped to 4:3
        // (costs a copy). flat: the game's normal picture, drawn as well as the eyes (a third pass of every draw; the
        // scripted comparisons need it). 0: nothing new.
        bool mirror = false;          // flat
        bool mirrorEye = true;        // eye
        // REDRAW: display frames without a new game frame (12 a second at 72 Hz). always: the eyes are drawn again
        // for the new head pose. fresh: the last pictures go out again and the runtime turns them to the head.
        // auto (default): drawn again while there is time to spare, not when the frame time is short.
        int redraw = 2;               // 0 always, 1 fresh, 2 auto
        float farDetail = 1.0f;       // FAR_DETAIL: the far scenery's picture as a fraction of the eye's size; 0 = the PS2's 256 x 256
        bool eyeCull = true;          // EYE_CULL=0: every draw the game made goes to both eyes, also those neither eye sees
        bool eyeCullCheck = false;    // EYE_CULL=check (test): the left eye's view drawn with and without, and compared
        bool hudReuse = true;         // HUD_REUSE=0: the HUD's picture is drawn again every game frame even when nothing changed
        bool hold = false;            // HOLD: the game waits while the headset is not focused
        float refresh = 0.0f;         // REFRESH: ask the runtime for this rate (0: leave it)
        bool forceRender = false;     // FORCE_RENDER: eyes from a scripted head, for runs without anyone in the headset
        bool headPath = false;        // HEAD_PATH: the scripted head moves (30 s cycle)
        float diagYaw = 0, diagPitch = 0; // DIAG_YAW, DIAG_PITCH (degrees)
        float forceHz = 72.0f;        // FORCE_HZ: a fake session's rate
        int dumpEvery = 0;            // DUMP_EVERY: eye pictures every n eye frames
        uint64_t dumpFrom = 0;        // DUMP_FROM: ... from this game clock tick on
        const char *dumpDir = nullptr;// DUMP_DIR
        EyeMode eyeMode = EyeMode::Gameplay; // EYE=identity
        bool cullHead = true;         // CULL=game: the game culls for its own camera (things missing at the eyes' edges)
        // ---- first person (milestone 2) ----
        bool firstPerson = true;      // VIEW=third: the view rides on the game's camera, as milestone 1
        int turn = 1;                 // TURN: 0 off, 1 snap (default), 2 smooth
        float snapDeg = 30.0f;        // SNAP_DEG
        float turnSpeed = 90.0f;      // TURN_SPEED (degrees a second, smooth turning)
        float eyeUp = 0.09f;          // EYE_UP: the eyes above Wander's head joint (game units)
        float eyeForward = 0.07f;     // EYE_FORWARD: and ahead of it
        float headSmooth = 0.30f;     // HEAD_SMOOTH (s): how slowly the view follows his head's bob over his body
        bool hideHead = true;         // HIDE_HEAD=0: his head is drawn (you look out through it)
        float climbSteady = 0.0f;    // CLIMB_STEADY (s): holding on, the view follows his head through a filter this slow (0: off)
        float climbSlack = 1.5f;      // CLIMB_SLACK: the most the steadied view may be from his head (game units)
        float headSlack = 0.04f;      // HEAD_SLACK: the most the smoothed view may be behind his head (game units)
        float vignette = 0.0f;        // VIGNETTE (0..1): the picture's rim darkens this much while he moves (0: off)
        bool hands = true;            // HANDS=0: his arms stay the game's (milestone 3)
        bool holstersClimbOff = true; // HOLSTERS_CLIMB_OFF (1): no bow from the hip while he holds on and 1 s after; the sword stays (in play on 2026-12-20 a hand
                                      // reaching down by the hip to grab fur took out the bow 3 times)
        bool holsters = true;         // HOLSTERS=0: no weapon zones behind the shoulders (sword) and at the left hip (bow)
        float holsterSize = 1.0f;     // HOLSTER_SIZE: the zones' radius, times this
        float forearmTwist = 0.6f;    // FOREARM_TWIST: the forearm's share of a turn of the hand about it (0: all of it at the wrist)
        float wristBack = 0.065f;     // WRIST_BACK (m): his wrist behind the controller's grip point
        float handPitchDeg = 0.0f;    // HAND_PITCH: his hand tipped from straight out of the controller's grip (degrees)
        float gripPitchDeg = 0.0f;    // GRIP_PITCH: each controller's whole pose turned about its own side axis before
                                      // anything reads it (degrees; + tips its top forward). For controllers whose grip
                                      // pose sits at another angle than the Quest's (PS VR2 through SteamVR, a guess)
        bool xyMenu = true;           // XY_MENU (1): X and Y together are a second Menu button (tap Start, hold the VR menu)
        bool rideLock = true;         // RIDE_LOCK (1): on Agro, the right stick pushed up keeps the view on the colossus; again: along the horse
        bool rideASpur = true;        // RIDE_A_SPUR (1): on Agro, A spurs him (the game's Cross); 0: A holds on (R1)
        bool dialogPad = true;        // DIALOG_PAD (1): while the game's save script runs, the pad is the game's own
        float weaponTiltDeg = 0.0f;   // WEAPON_TILT: the sword's blade tipped forward (+) or back (-) from the controller's handle
        // The player's own size. HEIGHT (metres): typed in; 0: measured from the headset's height over the floor while
        // they stand (at the start and at each recentre: Menu held 1 s). Wander is 1.25 units tall, so the world's
        // scale becomes height / 1.25: he is as tall as the player and his arms as long. WORLD_SCALE given: kept.
        float playerHeight = 0.0f;
        bool worldScaleSet = false;
        float armScale = 1.07f;       // ARM_SCALE: his arm's length, times this (a person's arm is 0.332 of their height)
        float armStretch = 1.25f;     // ARM_STRETCH: and how far it may stretch past that to reach the controller
        // His body under the view. BODY=head (default): it faces where the headset faces, turning once the head is
        // BODY_DEAD_ZONE degrees past it (70 while looking down at it), at BODY_TURN_SPEED degrees a second.
        // BODY=game: it faces where the game turns him (the way the stick walks).
        bool bodyFollow = true;
        bool bodyUpper = true;        // BODY_UPPER (1): his upper body turns with the head as his legs do (0: only his legs, as before)
        bool bodySquare = true;       // BODY_SQUARE (1): his hips are squared under his chest (the game stands them 27 degrees to the left of it)
        float bodyDeadDeg = 10.0f, bodyTurnSpeed = 300.0f;
        // The sword by motion (milestone 4). SWING=0: no attack from a swing. SWING_SPEED: the blade's middle must
        // move this fast (m/s). RAISE=0: holding the sword up does not raise it in the game (the light, and the stab's
        // charge while a grip holds on).
        bool bow = true;              // BOW (1): the bow's string is drawn by the right hand at the bow hand (0: Square, as in the game)
        bool bowAim = true;           // BOW_AIM (1): the arrow flies along the line from the string hand to the bow hand
        float bowNock = 0.45f;        // BOW_NOCK (metres): how near the bow hand the string hand's grip must be squeezed
        bool bowTrigger = true;       // BOW_TRIGGER (1): the right trigger takes the string wherever that hand is, while the bow hand is held out (0: only within BOW_NOCK)
        bool bowArrow = true;         // BOW_ARROW (1): while the string is held the arrow lies on the bow, over the bow hand, and the string runs to the string hand (0: both as the game hangs them)
        int aimMark = 1;              // AIM_MARK: the drawn bow's mark: 1 in the world, where the arrow's line meets something; 2 none; 0 the game's own, which goes by its hidden camera
        int swordLight = 1;           // SWORD_LIGHT: what aims the raised sword's light: 1 the blade, 2 where the player looks, 0 the game's hidden camera
        bool bowPose = true;          // BOW_POSE (1): the bow turns to the line of the hands while drawn, the arrow lies from the string hand through the bow hand
        // KEEP_BODY (1): first person, his own body, what he holds and the horse under him are drawn whichever way the
        // head looks (the game leaves out what its camera does not see, and they are under the eyes, not before them)
        bool keepBody = true;
        bool keepBig = true;   // KEEP_BIG (1): first person, the colossus he is on or by is never left out for the view alone
        bool cullDepth = true; // CULL_DEPTH (1): first person, what the game leaves out as behind its own camera or too far from it is asked about again from the head
        bool nearShow = false; // NEAR_SHOW (0): first person, no model is left out for being close to the eyes (no difference seen, runs nr, nh: off)
        // HEAD_LOCK (lean): the real head moves the view freely near his body, so leaning and ducking work; once it
        // has been more than HEAD_LEASH metres away along the floor (or HEAD_LEASH_DOWN up or down) for
        // HEAD_LEASH_WAIT seconds, or 1.75 times as far at any moment, the view glides back onto his body in
        // HEAD_LEASH_GLIDE seconds and the lean starts again from there. 1: the view never leaves his head (no
        // leaning). xz: the same along the floor only. 0: the head moves freely and is never brought back.
        float skinKeep = 0.15f;       // SKIN_KEEP (0.15): while he holds on the eyes stay this far (m) out of the skin he holds (0: off)
        bool shakeLock = true;        // SHAKE_LOCK (1): while a colossus shakes him on its fur (9f40, 9f58) the view moves with his body, not held
                                      // where the hands hold: his body and sword stay with the player (asked 2026-12-20, "try a")
        bool ledgeLock = true;        // LEDGE_LOCK (1): hanging from a ledge the view is locked on him there (it goes where the ledge takes him) and
                                      // his own hands grip the edge as the game animates them, the controller's hand while it holds (asked 2026-12-20)
        bool climbLedges = false;      // CLIMB_LEDGES: hanging from a ledge's edge the view hangs from the hands too (off: ledges climb as in build 97ac775b)
        int bodyShow = 1;             // BODY_SHOW: 0 his whole body is drawn, 1 only his arms while he holds on (the view hangs from the hands then, and his body swings about it), 2 only his arms always, 3 only his hands always
        int headLock = 3;             // 0 off, 1 all three ways, 2 along the floor only, 3 lean
        float headLeash = 0.20f;      // HEAD_LEASH, metres along the floor
        float headLeashDown = 0.45f;  // HEAD_LEASH_DOWN, metres up or down
        float headLeashWait = 0.35f;  // HEAD_LEASH_WAIT, seconds past the distance before the view is brought back
        float headLeashGlide = 0.2f;  // HEAD_LEASH_GLIDE, seconds the glide takes (0: at once)
        // BUTTONS (new): in first person A is the grab and crouch (R1), B the jump (Triangle), X the attack (Square),
        // Y the call and the spur (Cross). In menus and cutscenes A is Cross (yes) and B Triangle (back).
        // BUTTONS=old: A Cross, B Circle, X Square, Y Triangle everywhere.
        bool buttonsNew = true;
        // CULL_BACK (0: off): first person, the camera the game culls for stands this far behind the head (game units). Any value
        // above 0 has his body drawn whichever way the head looks, but the sun's glare is lost (docs/MILESTONE-5.md)
        float cullBack = 0.0f;
        // CAM_FOLLOW (0: off): first person on foot, the game's own camera is turned after the head by its right
        // stick (the sign is the stick's sense), so the game decides what to draw, fade and load for where the head looks.
        float camFollow = 1.0f;
        float cullUp = 0.2f;          // CULL_UP: ... and this far above the head's line
        float aimGain = 0.0f;         // AIM_GAIN: a trial, off (0): the game's own aim led to the hand's line through its stick inputs. Does not turn the bow's aim
        bool climbHands = true;       // CLIMB_HANDS (1): a grip is the game's grab only when the hand takes hold of something (reached out, or he
                                      // hangs already), and while he hangs pulling the hands moves him (0: any squeeze is the grab, the stick climbs)
        bool climbBody = true;        // CLIMB_BODY (1): while the hands hold, his body is drawn under the view (0: where the game has it, up to a metre or two off)
        bool climbOverJump = false;   // CLIMB_OVER_JUMP (0): 1 = the hands pushed down on a ledge press the jump. Off since 2026-12-20: in play it pressed jump 48 times
                                      // the player never asked for, and on a high ledge the game leapt him instead of pulling him over, about 40 times in a loop
                                      // ("it was jumping without me clicking any buttons while on a ledge"). B, looking toward the wall, pulls him over.
        float worldSize = 1.0f;       // WORLD_SIZE (1): the world's size times this, on top of the scale from the player's height (menu "World size")
        float ledgeJumpWait = 5.0f;   // LEDGE_JUMP_WAIT (5 s): B pressed while a colossus swings him on a ledge (the game takes no B then) is
                                      // given to the game when he hangs still again within this long (0: off)
        bool jumpGaze = true;         // JUMP_GAZE (1): the jump goes where the head looks - up, sideways or off a surface he holds, ahead on foot (0: where the stick points)
        float climbSwap = 0.20f;      // CLIMB_SWAP (0.20 s; 0: off): hanging, a hand that lets go before the other has closed keeps its hold this long
        bool climbSnap = true;        // CLIMB_SNAP (1): the first hand to take hold is brought onto the game's own grab (the view glides with it), so the hand is on what he holds
        float climbOver = 0.30f;      // CLIMB_OVER (0.30 m): hanging from a ledge, the hands pushed down this far climb him over it
        bool climbSeat = true;        // CLIMB_SEAT (1): with CLIMB_PHYSICAL, while he holds on the view keeps its place on his body as he hangs still (0: it follows his animated head, thrown about by climbing moves and shakes)
        bool climbPhysical = true;    // CLIMB_PHYSICAL (1): while he holds on, his body goes where the holding hands pull it, at their speed
                                      // (the game's own slide over the surface, handed the hands' speed); 0: a pull pushes the game's stick
        float climbReachUp = -0.20f;  // CLIMB_REACH_UP: metres from the eyes (down negative) from which a squeezed hand takes hold
        float climbReachOut = 0.45f;  // CLIMB_REACH_OUT: or metres out from the head's line
        float climbLow = 0.50f;       // CLIMB_LOW (0.50 m): or a hand reached down this near the room's floor (the fur at his feet on a
                                      // colossus's head or back; a player's report 2026-12-20). 0: off. No floor level or seated: off
        float climbFront = 0.45f;     // CLIMB_FRONT (0.45 m): or, while he stands, held up before the chest: this far under the eyes at most (0: off).
                                      // A player's session of 2026-12-21: 14 squeezes there refused, "grabbing not always working"
        float earlyCatch = 0.35f;     // EARLY_CATCH: a jump at a colossus with a hand held up: the hold is caught at the touch and kept this many seconds for the hand to close (0: off)
        bool shakePull = true;        // SHAKE_PULL (1): what the hands pull while he is shaken is climbed as soon as he can move
        bool climbBoss = true;        // CLIMB_BOSS (1): standing on a colossus any squeeze takes hold, wherever the hand is, and the hip gives no bow
        float climbPull = 0.22f;      // CLIMB_PULL: metres of pull that push the game's stick all the way
        float climbEase = 1.5f;       // CLIMB_EASE: seconds of climbing in which a held pull is used up (one pull is one move, not a held stick)
        float climbView = 0.0f;       // CLIMB_VIEW: how much of a pull moves the view at once (1: the hand stays where it took hold). 0 by
                                      // default: the view moves as his body does. Not shown yet that the body follows a pull closely
                                      // enough for more: where the game cannot climb, the view would slide out and spring back.
        bool headBob = true;          // HEAD_BOB (1): the view goes up and down with his steps (0: its height is smoothed on foot)
        bool vrMenu = true;           // MENU (1): the left Menu button held 1 s opens the VR settings menu (0: it recentres, as before)
        bool actionTrigger = true;    // ACTION_TRIGGER (1): the left trigger away from the mouth is Circle (pray and save at a shrine; the sword held up)
        bool whistle = true;          // WHISTLE (1): a trigger squeezed with the hand at the mouth calls Agro (Cross)
        bool ride = true;             // RIDE_VIEW (1): on Agro the view sits over the horse, not on his bobbing head
        bool rideTurn = true;         // RIDE_TURN (1): on Agro the view turns as the horse turns
        float rideUp = 0.0f, rideBack = 0.0f; // RIDE_UP, RIDE_BACK (game units): the riding view's place, moved
        float rideLean = 0.0f;        // RIDE_LEAN (0..1): how much of his leaning forward at a gallop the riding view goes along with (1 until 2026-12-24)
        float rideFade = 0.0f;        // RIDE_FADE (0..1): how dark the picture goes while he gets on and off (1 until 2026-12-23: it blinded the leap from Agro to a colossus)
        bool swing = true, raise = true;
        float swingSpeed = 3.0f;
        bool torchWave = true;     // TORCH_WAVE (1): the eleventh colossus's burning stick lies in the hand as the sword does, and a wave of it is its swing
        bool stabAnywhere = false; // STAB=anywhere: the stab's moves also count while he stands on the ground
        bool stickBody = true;     // STICK_BODY (1): holding on, every stick goes to the game by the surface he holds, as the game reads it there (0: by its camera, as before 2026-12-22)
        bool grabAny = false;      // GRAB_ANY: cheat, the parts of a colossus the game marks as no hold are held and climbed like its fur
        bool endlessGrip = false;  // ENDLESS_GRIP: cheat, his grip never tires
        float stabPower = 40.0f;   // STAB_POWER: a stab strikes with at least this much of the game's charge (0 to 100; 0: only what it was held for: nothing under 0.6 s, all of it at 2.4 s)
        bool stabUndo = true;      // STAB_UNDO (1): a raise given up with the game's sword back lowers it again, so that he can climb
        float stabWait = 0.4f;     // STAB_WAIT (s): with STAB_TRIGGER off, how long the hand stays up open before the sword is drawn back
        bool stabForward = true;   // STAB_FORWARD (1): holding on with the right trigger held, the sword hand pulled back and thrust forward is a stab too (for a weak point before him)
        bool stabCrouch = true;    // STAB_CROUCH (1): the stab's moves also count while he crouches (on the ground or on a colossus's back)
        bool stabFind = true;      // STAB_FIND (1): a stab whose own line misses the fur lands on the fur he holds, under his hand or his chest (0: it is lost, as in the game)
        bool stabFlat = true;      // STAB_FLAT (1): ... and while he clings to fur that lies level, where the game has a stab of its own
        bool stabEasy = true;      // STAB_EASY (1): with the right trigger held, holding on, a hand a bit up or out is raised enough, and a short quick jab strikes
        bool stabTrigger = true;   // STAB_TRIGGER (1): the stab's raise counts only with the right trigger held (a reach for a hold or for the holster is no stab)
        bool fakeHands = false;       // FAKE_HANDS=1 (tests): scripted controllers in a session without a headset
        float cullMarginDeg = 15.0f;  // CULL_MARGIN: degrees past the eyes' fov on every side
        int startDelayMs = 0;         // START_DELAY_MS (tests): the render thread waits this long before its first frame
    };
    const Settings &settings();
    // The VR menu's panel (render thread): true when there is a new picture to put into its layer's texture
    // (RGBA, w x h, bottom row first); menuReleased() after the upload.
    bool menuAcquire(uint32_t &texture, const uint8_t *&pixels, uint32_t &w, uint32_t &h);
    void menuReleased();
    // A run that must never be shown to a person: forced render or an input script. It stops itself if a real session
    // goes visible or focused.
    bool testRun();
    // [vr-perf] parts the eye loop times (render thread).
    // busyMs: how long the eye loop kept the renderer to itself this frame (the game thread cannot hand a frame over
    // meanwhile); gpuMs: the GPU's time for the frame's eye passes (0: not read yet).
    struct PerfNote
    {
        double busyMs = 0, gpuMs = 0; // the renderer kept from the game thread; the GPU's time for the frame
        double flatMs = 0, hudMs = 0, eyesMs = 0, finishMs = 0; // the render thread's own time in each part
        bool fresh = false, reused = false;
        bool handed = false; // the game handed a frame over this round, drawn or held back (a cut still loading)
        const char *scene = nullptr;  // "play", "screen", "none"
        uint32_t draws = 0, culled = 0; // per eye pass: drawn, left out as outside the eye's view
        uint32_t w = 0, h = 0;          // the size the eyes were drawn at
        uint32_t meshes = 0, textures = 0; // the renderer's caches
    };
    void notePerf(const PerfNote &note);
    // The stall watch. The game thread says where it is (a fixed text) at the mod's own doors; when the headset loop
    // has had no new game frame for 3 s it writes that place and the game thread's own call stack to the log, so a
    // freeze names where it stands. Addresses are read with tools\checks\resolve.py.
    void gameThreadMark(const char *where);
    void setStallReporter(void (*more)()); // (called by the stall watch after its own lines, on the headset's thread)
    // Small host helpers for the eye loop (kept here so the renderer needs no Windows header).
    double clockSeconds();              // a steady clock
    void testStartDelay();              // START_DELAY_MS
    void makeDir(const char *path);     // one level; no error if it is there
}
