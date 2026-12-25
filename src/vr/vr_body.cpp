// The VR mod's hooks on Wander's body (milestones 2 and 3): first person, and his arms to the controllers.
//
// 1. First person. Each game frame, once the game has posed Wander and built its camera, the play space is fixed in
//    the world at his head: its origin at his head joint (his body's place plus the smoothed offset of the head over
//    it, so a walk's bob and a colossus's shaking are evened out), its forward a direction of its own that only the
//    player's turning changes. The head's rotation is the headset's alone (PLAN.md section 4): never the head bone's.
//    The game's own camera goes on underneath, as the game's logic reads it. The design follows Disonomouss/RDRVR
//    (MIT; src/core/pose.cpp: root plus a slow head height, turning on a heading of its own, the stick turned to the
//    head); no code is copied.
// 2. His head is left out of the picture in first person: its bone's matrix in the drawn palette is shrunk to the
//    joint (the shadow, which the port reads from the game's own palette, keeps it).
// 3. His arms go to the controllers (milestone 3): after the game has posed his upper body, each arm's shoulder,
//    elbow and wrist bones are turned so the wrist sits where the controller's grip pose puts it (two-bone IK), and
//    the hand's bones follow the wrist. Written into the pose the game itself draws from, so what he holds comes
//    along. Off, with a quarter second's blend, in third person, in cutscenes and when a controller is not tracked.
//    After Disonomouss/RDRVR (MIT; src/interaction/arm_ik.cpp: the analytic two-bone solve, the reach kept inside
//    the arm's length, an elbow hint down and outward); no code is copied.
// 4. Holsters: a squeeze of a grip at a hip takes the sword, over a shoulder the bow, and the same again puts it
//    away (native_vr.cpp finds the squeeze; here the game's own D-pad weapon change is pressed until it shows).
//
// What was read from the running game (USA disc SCUS-97472, port 1.2.38; docs/MILESTONE-2.md):
//   player object = *0x01465EA4: +0xA0 position (his hips), +0x1D4 model instance, +0x1E8 bone matrices (world,
//   0x40 each, columns), +0x3E8 skeleton (29 bones). Bones run along their own -z: 9 waist, 10 chest, 11 neck,
//   12 head; 13/21 collar, 14/22 shoulder, 15/23 elbow, 16/24 wrist, 17/25 hand, 18/26 fingers, 19-20/27-28 thumb;
//   1-4 and 5-8 the legs. The world's up is +y. A frame runs: poses (GetMotionMatrix, 4 or 5 passes), the camera
//   manager, then the draws. The drawn palette's matrix n is view x bone n x a constant.
//   Arms: 13-20 is his left (the side of leg 1-4), 21-28 his right (the world is mirrored against the picture, so
//   +x is his right when he faces +z). A hand bone (16 / 24): -z towards the fingers, -y out of the palm, +x the
//   thumb's side on the right hand; 17 / 25 are the fingers (curled), 19-20 / 27-28 the thumb. Quaternions x y z w.
//   The weapon in use is the word at 0x01466E70 (getSelectWeapon, 0x01407310).
#include "ps2_runtime.h"
#include "runtime/ee_scheduler.h"
#include "ps2_runtime_macros.h"
#include "game_overrides.h"
#include "runtime/ps2_stats.h"
#include "runtime/state_manager.h"

#include <array>
#include <map>
#include "native_vr.h"
#include "vr_reach.h"

#include <chrono>
#include <thread>
#include <string>
#include <utility>
#include <vector>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

bool sotcVrHeadView(uint32_t &context, float view[16], float eye[4]); // vr_game.cpp
namespace
{
    constexpr uint32_t kSkeletonPose = 0x010B8590u; // manager: a skeleton's pose, bone by bone (the port's decomp_skeleton.cpp)
    constexpr uint32_t kFrameInit = 0x001C3628u;    // iosGPFrameInit (kernel): once per game frame
    constexpr uint32_t kPlayerPointer = 0x01465EA4u;
    constexpr uint32_t kPlayerPos = 0xA0u, kPlayerInstance = 0x1D4u, kPlayerMatrices = 0x1E8u, kPlayerSkeleton = 0x3E8u;
    constexpr uint32_t kContextTable = 0x0122A8F0u, kContextIndex = 0x0118FE4Cu, kCameraView = 0x1A0u;
    constexpr uint32_t kBones = 29u, kHead = 12u;
    constexpr uint32_t kSelectWeapon = 0x01466E70u; // getSelectWeapon's word
    constexpr uint32_t kWeaponGeometry = 0x0137E198u; // nico_weaponUpdateGeometry: a weapon's object put on its parent bone
    constexpr uint32_t kMotionMatrix = 0x010B1D60u;   // GetMotionMatrix: a character's whole pose from its root's turn and place
    constexpr uint32_t kPlayerRootQuat = 0x1CCu;      // -> his own turn (a quaternion, the game's way round: -x -y -z w)
    constexpr uint32_t kPlayerHorse = 0x9E0u;         // the horse he rides (himself: on foot)
    constexpr double kPi = 3.14159265358979323846;

    PS2Runtime::RecompiledFunction g_poseOriginal = nullptr, g_frameInitOriginal = nullptr;
    uint8_t *g_ram = nullptr;
    R5900Context *g_guestCtx = nullptr; // the game's context, while the camera step runs (for calls of the game's own routines)
    PS2Runtime *g_guestRt = nullptr;
    bool g_probe = false;

    uint32_t raw32(uint32_t a)
    {
        uint32_t v;
        std::memcpy(&v, g_ram + (a & 0x1FFFFFCu), 4);
        return v;
    }
    float real(uint32_t a)
    {
        float v;
        std::memcpy(&v, g_ram + (a & 0x1FFFFFCu), 4);
        return v;
    }
    bool inRam(uint32_t a, uint32_t size) { return a >= 0x00100000u && (a & 3u) == 0u && (a & 0x1FFFFFFFu) + size <= PS2_RAM_SIZE; }

    // ---- small vector helpers (world space, doubles) ----
    struct V3
    {
        double x = 0, y = 0, z = 0;
    };
    V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
    V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
    V3 operator*(V3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
    double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
    double length(V3 a) { return std::sqrt(dot(a, a)); }
    bool finite(V3 a) { return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z); }
    const V3 kUp{0, 1, 0};
    V3 level(V3 a) // laid flat and made a unit; zero if it was upright
    {
        a = a - kUp * dot(a, kUp);
        const double n = length(a);
        return n > 0.05 ? a * (1.0 / n) : V3{};
    }

    // ---- the player ----
    struct Player
    {
        uint32_t object = 0, matrices = 0, instance = 0;
        V3 root, head;
        bool ok = false;
    };
    V3 bonePos(uint32_t matrices, uint32_t bone)
    {
        const uint32_t m = matrices + bone * 0x40u + 0x30u;
        return {real(m), real(m + 4u), real(m + 8u)};
    }
    Player player()
    {
        Player p;
        if (!g_ram)
            return p;
        p.object = raw32(kPlayerPointer);
        if (!inRam(p.object, 0x800u))
            return p;
        p.matrices = raw32(p.object + kPlayerMatrices);
        p.instance = raw32(p.object + kPlayerInstance);
        if (!inRam(p.matrices, kBones * 0x40u) || !inRam(raw32(p.object + kPlayerSkeleton), 16u))
            return p;
        p.root = {real(p.object + kPlayerPos), real(p.object + kPlayerPos + 4u), real(p.object + kPlayerPos + 8u)};
        p.head = bonePos(p.matrices, kHead);
        const V3 rel = p.head - p.root;
        p.ok = finite(p.root) && finite(p.head) && length(rel) < 3.0 && length(rel) > 0.01;
        return p;
    }

    // ---- first person ----
    struct Body
    {
        bool first = false;     // this frame is shown from Wander's head
        bool chosen = true;     // the player's choice (both sticks held in changes it)
        bool have = false;      // the smoothing has a start
        V3 fwd{0, 0, -1};       // the play space's forward in the world (level)
        V3 off;                 // his head over his body, smoothed
        V3 lastRoot;
        double hand = 1.0;      // +1: the world is right-handed as the picture shows it; -1: mirrored
        V3 camF{0, 0, -1}, camR{1, 0, 0}; // the game camera's forward and right, laid flat
        uint64_t lastVblank = 0;
        int calm = 0;           // frames in a row that could be first person
        int cutFrames = 0;      // frames left that carry the cut flag
        bool snapArmed = true;
        bool managerRan = false;
        double stepDt = 1.0 / 59.94; // the last frame's length (the arms' guess at this frame's)
        double pendingTurn = 0; // a turn asked for at this frame's camera, made before the next frame's poses
        // his body under the view (BODY=head): its turn in the play space, as the head leads it
        bool bodyHave = false, bodyTurning = false;
        double bodyYaw = 0, bodyBlend = 0, lastHeadYaw = 0;
        double drawnYaw = 0;     // the body as last posed, in the play space (the holsters hang on it)
        double bodyDelta = 0;    // the turn last given to his pose over the game's own (radians, left positive)
        V3 drawnFwd{0, 0, -1};
        uint64_t bodyPoses = 0, bodyTurned = 0;
        double bodyDeltaMax = 0, shoulderOffSum = 0, shoulderOffMax = 0;
        // BODY_SQUARE: his hips stand turned from his chest in the game's poses (27 degrees left, standing). The
        // slow part of that turn is taken out of his legs and put back into his upper body, so hips and chest both
        // face where the head leads. hipAnim: the hips' turn from his own facing in the game's pose (radians, left).
        double hipAnim = 0, untwist = 0, untwistUsed = 0, upperTurn = 0;
        uint64_t upperFrame = 0; // the game frame upperTurn was worked out in
        uint64_t untwisted = 0, untwistKept = 0;
        double chestOffSum = 0, chestOffMax = 0;
        uint64_t chestOffN = 0;
        uint64_t shoulderOffN = 0;
        // on Agro (RIDE_VIEW): the view sits over the horse
        bool rideWas = false, rideEver = false, rideFaced = false, seatHave = false, horseHave = false;
        uint32_t horse = 0;      // the horse he rides, or last rode
        double rideW = 0;        // 0 the view on his own head .. 1 over the horse
        // CLIMB_STEADY: while he holds on to something that throws him about, the view follows a steadied place
        V3 steadyPos, steadyVel; // the steadied place of his head (world) and its speed
        double steadyW = 0;      // 0 the view on his own head .. 1 on the steadied place
        bool steadyHave = false;
        // HEAD_BOB off: on foot the view's height follows his head's through a quarter-second filter
        double bobY = 0, bobW = 0;
        double steadyIn = 0, steadyOut = 0; // how far his head and the view moved from frame to frame, summed (for the report)
        uint64_t steadyN = 0;
        double rideSince = 0;    // when he last got on or off (wall seconds)
        V3 seat;                 // his head from the horse's root in the horse's level frame (right, up, ahead), slowed
        V3 horseFwd{0, 0, 1};    // the horse's heading, slowed over a quarter second (its gait's sway is left out)
        double rideYaw0 = 0;     // how far left of the play space's forward the horse was put when the view was set to it
        uint64_t rides = 0;
        native_vr::Anchor anchor;
        uint64_t frames = 0, firstFrames = 0;
        // (the log's check that pushing the stick forward walks where the head looks)
        V3 statRoot;
        double statAlong = 0, statAcross = 0;
    } g_body;

    V3 right(V3 f) { return cross(f, kUp) * g_body.hand; }
    V3 turnLeft(V3 f, double a)
    {
        const V3 r = right(f);
        const V3 o = f * std::cos(a) - r * std::sin(a);
        const V3 l = level(o);
        return length(l) > 0.5 ? l : f;
    }
    double headYaw()
    {
        float pos[3], quat[4];
        if (!native_vr::headPose(pos, quat))
            return 0.0;
        native_vr::View v;
        std::memcpy(v.quat, quat, sizeof(quat));
        return native_vr::headYaw(v);
    }

    double headPitch() // radians, up positive
    {
        float pos[3], q[4];
        if (!native_vr::headPose(pos, q))
            return 0.0;
        return std::asin(std::clamp(-2.0 * (static_cast<double>(q[1]) * q[2] - static_cast<double>(q[3]) * q[0]), -1.0, 1.0));
    }
    double wrapPi(double a)
    {
        while (a > kPi)
            a -= 2.0 * kPi;
        while (a < -kPi)
            a += 2.0 * kPi;
        return a;
    }
    // How far `to` is turned to the left of `from` (both level).
    double leftOf(V3 from, V3 to) { return std::atan2(-dot(to, right(from)), dot(to, from)); }

    // ---- his arms to the controllers ----
    struct Mat // a bone's matrix as the game keeps it: columns x, y, z, then its place
    {
        V3 x, y, z, t;
    };
    Mat loadMat(uint32_t a)
    {
        float f[16];
        std::memcpy(f, g_ram + (a & 0x1FFFFFCu), 64);
        return {{f[0], f[1], f[2]}, {f[4], f[5], f[6]}, {f[8], f[9], f[10]}, {f[12], f[13], f[14]}};
    }
    void storeMat(uint32_t a, const Mat &m)
    {
        float f[16];
        std::memcpy(f, g_ram + (a & 0x1FFFFFCu), 64); // (the fourth row stays as it is)
        const V3 *c[4] = {&m.x, &m.y, &m.z, &m.t};
        for (int i = 0; i < 4; ++i)
            f[i * 4] = static_cast<float>(c[i]->x), f[i * 4 + 1] = static_cast<float>(c[i]->y), f[i * 4 + 2] = static_cast<float>(c[i]->z);
        std::memcpy(g_ram + (a & 0x1FFFFFCu), f, 64);
    }
    V3 unit(V3 v)
    {
        const double n = length(v);
        return n > 1e-9 ? v * (1.0 / n) : V3{};
    }
    V3 turn(const Mat &m, V3 v) { return m.x * v.x + m.y * v.y + m.z * v.z; }
    // the shortest turn that takes unit a to unit b
    struct Arc
    {
        V3 axis;
        double c = 1, s = 0;
        V3 operator()(V3 v) const { return s == 0 && c == 1 ? v : v * c + cross(axis, v) * s + axis * (dot(axis, v) * (1.0 - c)); }
    };
    Arc arc(V3 a, V3 b)
    {
        const V3 ax = cross(a, b);
        const double s = length(ax);
        if (s < 1e-9)
            return {};
        return {ax * (1.0 / s), dot(a, b), s};
    }
    Mat turned(const Arc &r, const Mat &m) { return {r(m.x), r(m.y), r(m.z), m.t}; }
    // a x b for bone matrices, and a's inverse (rotation with a scale)
    Mat mulMat(const Mat &a, const Mat &b) { return {turn(a, b.x), turn(a, b.y), turn(a, b.z), turn(a, b.t) + a.t}; }
    bool invMat(const Mat &m, Mat &o)
    {
        const V3 r0 = cross(m.y, m.z), r1 = cross(m.z, m.x), r2 = cross(m.x, m.y);
        const double det = dot(m.x, r0);
        if (std::fabs(det) < 1e-12)
            return false;
        const double k = 1.0 / det;
        o.x = {r0.x * k, r1.x * k, r2.x * k};
        o.y = {r0.y * k, r1.y * k, r2.y * k};
        o.z = {r0.z * k, r1.z * k, r2.z * k};
        o.t = turn(o, m.t) * -1.0;
        return true;
    }
    struct Quat
    {
        double x = 0, y = 0, z = 0, w = 1;
    };
    Quat quatOf(const Mat &m) // of its rotation (columns made units)
    {
        const V3 a = unit(m.x), b = unit(m.y), c = unit(m.z);
        const double m00 = a.x, m10 = a.y, m20 = a.z, m01 = b.x, m11 = b.y, m21 = b.z, m02 = c.x, m12 = c.y, m22 = c.z, tr = m00 + m11 + m22;
        Quat q;
        if (tr > 0)
        {
            const double s = std::sqrt(tr + 1.0) * 2.0;
            q = {(m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s, 0.25 * s};
        }
        else if (m00 > m11 && m00 > m22)
        {
            const double s = std::sqrt(1.0 + m00 - m11 - m22) * 2.0;
            q = {0.25 * s, (m01 + m10) / s, (m02 + m20) / s, (m21 - m12) / s};
        }
        else if (m11 > m22)
        {
            const double s = std::sqrt(1.0 + m11 - m00 - m22) * 2.0;
            q = {(m01 + m10) / s, 0.25 * s, (m12 + m21) / s, (m02 - m20) / s};
        }
        else
        {
            const double s = std::sqrt(1.0 + m22 - m00 - m11) * 2.0;
            q = {(m02 + m20) / s, (m12 + m21) / s, 0.25 * s, (m10 - m01) / s};
        }
        return q;
    }
    void axesOf(const Quat &q, V3 &x, V3 &y, V3 &z)
    {
        x = {1 - 2 * (q.y * q.y + q.z * q.z), 2 * (q.x * q.y + q.z * q.w), 2 * (q.x * q.z - q.y * q.w)};
        y = {2 * (q.x * q.y - q.z * q.w), 1 - 2 * (q.x * q.x + q.z * q.z), 2 * (q.y * q.z + q.x * q.w)};
        z = {2 * (q.x * q.z + q.y * q.w), 2 * (q.y * q.z - q.x * q.w), 1 - 2 * (q.x * q.x + q.y * q.y)};
    }
    Quat slerp(Quat a, Quat b, double u)
    {
        double d = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
        if (d < 0)
            b = {-b.x, -b.y, -b.z, -b.w}, d = -d;
        double ka = 1.0 - u, kb = u;
        if (d < 0.9995)
        {
            const double th = std::acos(d), sn = std::sin(th);
            ka = std::sin((1.0 - u) * th) / sn, kb = std::sin(u * th) / sn;
        }
        Quat q{a.x * ka + b.x * kb, a.y * ka + b.y * kb, a.z * ka + b.z * kb, a.w * ka + b.w * kb};
        const double n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
        return n > 1e-9 ? Quat{q.x / n, q.y / n, q.z / n, q.w / n} : a;
    }

    struct ArmBones
    {
        uint32_t shoulder, elbow, wrist; // the wrist's own bones follow it: wrist + 1 .. wrist + 4
        double side;                     // +1 his right, -1 his left
    };
    constexpr ArmBones kArm[2] = {{14u, 15u, 16u, -1.0}, {22u, 23u, 24u, 1.0}}; // as OpenXR counts hands: 0 left, 1 right
    struct ArmState
    {
        double weight = 0;       // 0 the game's arm, 1 the controller's
        native_vr::Hand hand;    // the controller as last seen
        bool tracked = false;
        double twist = 0;        // the hand's turn about the forearm (radians), kept from frame to frame
        V3 target;               // where the wrist was last asked to be (world), and whether the arm could reach it
        bool solved = false, reached = false;
        uint64_t solves = 0, short_ = 0; // game frames solved; of them, out of the arm's reach
        double errSum = 0, errMax = 0;   // the wrist from the controller as the frame's camera sees it (metres)
        uint64_t errN = 0;
    } g_arm[2];
    double headYawOf(const float q[4]);
    bool g_rideSwing = false; // he is getting on or off Agro: only his arms are drawn (his body swings through the view)
    double g_holdsFor = 0; // seconds left of "he holds on" (BODY_SHOW 1: only his arms are drawn then)
    int g_quatLayout = 0; // 0 not known yet, 1 the pose's quaternions are x y z w of the matrices (written too), -1 not

    // The play space for a frame whose camera is not built yet (the poses come first): this frame's body, the
    // smoothing as it stood.
    // The head's smoothed place over his hips, one frame on: the smoothing is for a walk's bob (a few centimetres).
    // When his head goes somewhere fast (onto the horse and off it, a roll, a crouch) the view goes with it: never
    // more than HEAD_SLACK behind. (In the player's first session the view was left up to half a metre behind,
    // looking at his own head.)
    V3 nextOff(V3 off, V3 rel, double dt)
    {
        const native_vr::Settings &s = native_vr::settings();
        off = off + (rel - off) * (s.headSmooth > 0.0f ? 1.0 - std::exp(-dt / s.headSmooth) : 1.0);
        const V3 lag = rel - off;
        if (length(lag) > s.headSlack)
            off = rel - lag * (s.headSlack / length(lag));
        return off;
    }
    // Agro: where he is and which way he faces (level), from the horse last ridden.
    bool horseNow(V3 &hp, V3 &f)
    {
        const uint32_t horse = g_body.horse;
        if (!inRam(horse, 0xA00u))
            return false;
        const uint32_t hq = raw32(horse + kPlayerRootQuat);
        if (!inRam(hq, 16u))
            return false;
        hp = {real(horse + kPlayerPos), real(horse + kPlayerPos + 4u), real(horse + kPlayerPos + 8u)};
        V3 hx, hy, hz;
        axesOf(Quat{-real(hq), -real(hq + 4u), -real(hq + 8u), real(hq + 12u)}, hx, hy, hz);
        f = level(hz);
        return finite(hp) && length(f) > 0.5;
    }
    // The view's place: his head over his hips (smoothed) on foot; on Agro a place over the horse's own, where his
    // head sits on average (the idea of Disonomouss/RDRVR's horse view, MIT: the camera over the horse, not on the
    // rider's bobbing head; no code is copied). Getting on and off, the one glides into the other.
    // CLIMB_STEADY. Holding on to a colossus the game throws his body about (its shake: his hips swing a metre or
    // more several times a second), and a view fixed to his head is thrown with it: "the camera was constantly
    // jittering" (the player, 2026-12-18). There the view follows his head through a filter that keeps a place and a
    // speed: it goes along with what carries him (a colossus walking, a climb) without falling behind, and lets the
    // fast swings pass under it. Never more than CLIMB_SLACK from his head.
    struct Steady { V3 pos, vel; };
    // (test only, SOTC_VR_TEST_STEADY=1: every state is taken as holding on, and his head is thrown about by 0.4
    // units three times a second, as a colossus would throw it)
    bool g_testSteady = false;
    V3 g_steadyLast; // (his head's place at the last frame, for the report)
    V3 steadyTarget(const Player &p, V3 off)
    {
        V3 t = p.root + off;
        if (g_testSteady)
        {
            const double w = static_cast<double>(g_body.frames) / 60.0 * 2.0 * kPi * 3.0;
            t = t + V3{0.4 * std::sin(w), 0.25 * std::sin(w * 1.3 + 1.0), 0.4 * std::cos(w * 0.8)};
        }
        return t;
    }
    Steady steadyNext(V3 pos, V3 vel, V3 target, double dt)
    {
        const native_vr::Settings &s = native_vr::settings();
        if (dt <= 0.0)
            return {pos, vel};
        const double th = std::exp(-dt / std::max(0.02f, s.climbSteady)), a = 1.0 - th * th, g = (1.0 - th) * (1.0 - th);
        const V3 pred = pos + vel * dt, r = target - pred;
        Steady n{pred + r * a, vel + r * (g / dt)};
        const V3 lag = target - n.pos;
        if (length(lag) > s.climbSlack)
            n.pos = target - lag * (s.climbSlack / length(lag));
        return n;
    }
    // (the states seen while holding on, climbing and hanging: 9e68 to a078. 9d90, just under them, is the crouch R1
    // gives on the ground: seen in run st9.)
    bool kneelMode(uint32_t mode) { return mode == 0x018D9D90u || mode == 0x018D9DA8u || mode == 0x018D9DC0u; } // crouched: at rest, the sword back, the strike
    // The game clings in two ways, by its own names for these states: "clinging 1" on fur that lies level (9dd8; its stab 9df0, the
    // strike 9e08, "clinging attack, level") and "clinging 2" on fur that stands (9eb0; 9ef8, 9f10, "clinging attack, upright").
    bool flatMode(uint32_t mode) { return mode == 0x018D9DD8u || mode == 0x018D9DF0u || mode == 0x018D9E08u; }
    bool holdMode(uint32_t mode) { return mode >= 0x018D9E00u && mode < 0x018DA100u; }
    // In the water: still (a090), swimming (a0a8), a stroke of 57 frames (a0d8), under it (a0f0). They lie in the range above,
    // and the view is steadied in them as in a hold, but there is no surface to hold: the game reads the stick by its camera, as
    // on foot. Until 2026-12-25 the stick went to it as in a hold, and he swam where the game's camera looked, not the head: a
    // player's report from the seventh colossus's lake, seen in runs st1 to st3. SOTC_VR_TEST_SWIM_OLD=1: so again.
    bool swimMode(uint32_t mode)
    {
        static const bool old = std::getenv("SOTC_VR_TEST_SWIM_OLD") != nullptr;
        return !old && mode >= 0x018DA090u && mode < 0x018DA100u;
    }
    // In the air: a jump (9bf8), and the falls and landings (9c10, 9c58, 9c88, 9cb8). The game catches a hold from 9c58
    // as from a jump (seen 7 times in a player's log of 2026-12-21: 9c58 -> 9ee0).
    bool airMode(uint32_t m) { return m == 0x018D9BF8u || m == 0x018D9C10u || m == 0x018D9C58u || m == 0x018D9C88u || m == 0x018D9CB8u; }
    // Standing, more or less still: at rest, turning, crouched, the sword raised, kept off his feet by a moving colossus [guess: 9a60]
    bool standMode(uint32_t m) { return m == 0x018D99D0u || m == 0x018D9A30u || m == 0x018D9D90u || m == 0x018D9B08u || m == 0x018D9A60u; }
    // Is he standing on a colossus: the game's own answer (GAMEUTIL_is_parent_collision_attribute_boss: what bears him is
    // marked as a colossus's), asked at a frame's start every 4th frame and kept half a second.
    constexpr uint32_t kOnBossAsk = 0x01343AC8u;
    struct BossFloor
    {
        bool now = false;      // the last answer
        uint64_t seen = 0;     // the frame of the last yes
        uint64_t asked = 0, yes = 0, failed = 0, told = 0;
    } g_bossFloor;
    // (`seen` is written as the frame after the asking one. Until 2026-12-24 this read `frame - seen`, which on the asking frame
    // itself wrapped round and said no: every 4th frame, standing on him, the colossus was left out of the picture (KEEP_BIG):
    // "the whole body starts to blink in and out of view", a player's clip of the fifth; 90 of 120 frames in that log.)
    bool onColossus(uint64_t frame) { return vr_reach::seenLately(frame, g_bossFloor.seen); }
    // Hanging from a ledge's edge: still (9fb8), along it (9fd0, 9fe8), pulling over (9fa0), swung by a colossus
    // (a060, a078). Not 9f88, the leap, which is a leap from fur too.
    bool ledgeMode(uint32_t m)
    {
        return m == 0x018D9FB8u || m == 0x018D9FD0u || m == 0x018D9FE8u || m == 0x018D9FA0u || m == 0x018DA060u || m == 0x018DA078u;
    }
    // LEDGE_LOCK: on a ledge the view is on him (where the ledge takes him), and a holding hand is his own on the edge
    bool ledgeLocked(uint32_t mode) { return native_vr::settings().ledgeLock && native_vr::settings().climbHands && ledgeMode(mode); }
    // SHAKE_LOCK: shaken on the fur the view is on him too (the session of 2026-12-20d: held where the hands were, the
    // view was 0.84 m from his body on average while he was swung, 1.80 m at worst, and his body and sword were not there)
    bool shakeLocked(uint32_t mode)
    {
        return native_vr::settings().shakeLock && native_vr::settings().climbHands && (mode == 0x018D9F40u || mode == 0x018D9F58u);
    }
    bool onHim(uint32_t mode) { return ledgeLocked(mode) || shakeLocked(mode); }
    // The hands' own climbing (the view hangs from the holds) in this control mode: everywhere he holds on, or with
    // CLIMB_LEDGES off not in the ledge modes (018d9f88 and up: an edge's hang, over it, along it), which then climb
    // as in build 97ac775b.
    bool handsWay(uint32_t mode)
    {
        const native_vr::Settings &s = native_vr::settings();
        if (onHim(mode) || swimMode(mode))
            return false; // (in the water there is nothing to hold: a squeeze is the game's dive, and the hands' moves steered him, run dv0)
        return s.climbPhysical && (s.climbLedges || mode < 0x018D9F88u);
    }
    // HEAD_BOB off: the view's height one frame on (his steps' rise and fall is left out; a jump, a drop or a slope
    // is followed, never more than 0.25 behind)
    double bobNext(double y, double target, double dt)
    {
        y += (target - y) * (1.0 - std::exp(-dt / 0.25));
        return std::clamp(y, target - 0.25, target + 0.25);
    }
    // ---- climbing by hand (milestone 6, stage 1) ----
    // In first person a squeeze of a grip is the game's grab (R1) only when the hand takes hold of something: it is
    // reached out (up beside the head or higher, or 35 cm out from it), or he hangs already. A squeeze with the hand at
    // rest by the body is nothing (no crouch by accident): counted and logged with where the hand was. Letting go with
    // both hands lets go in the game.
    // While he hangs (the game's own state), a hand that holds and is pulled moves him: the view goes the other way at
    // once, so the hand stays where it took hold, and the game's stick is pushed that way (down on the hand: up) so
    // that his body comes after. The pull is used up as it is held (CLIMB_EASE): one pull is one move. Two hands that
    // hold are averaged.
    struct Climb
    {
        bool grab[2] = {false, false}, was[2] = {false, false}, hanging = false, air = false;
        bool byAir[2] = {false, false};  // the hold was taken only because he was in the air
        double landed[2] = {0, 0};       // how long he has been out of the air since
        bool kept[2] = {false, false};   // the hand has let go, and its hold is kept a moment for the other hand to close (CLIMB_SWAP)
        double keptFor[2] = {0, 0};
        uint64_t swaps = 0, swapsTaken = 0, swapsLost = 0;
        V3 anchor[2]; // where a holding hand took hold (play space, metres), brought after the hand as the pull is used up
        V3 pull;      // the view's shift (play space, metres)
        uint64_t grabs = 0, refused = 0, lowGrabs = 0, frontGrabs = 0, bossGrabs = 0, airDropped = 0, caught = 0, lost = 0, frames = 0, pulling = 0, told = 0;
        double pulled = 0; // metres of pull taken in all
        double stickX = 0, stickF = 0, wentR = 0, wentU = 0, wentF = 0;
        uint64_t moved = 0;
        uint32_t lastMode = 0;
        uint64_t moves = 0, movesPull = 0, movesStick = 0; // the game's own climbing moves begun, and what pushed the stick then
        V3 lastRoot;
        bool haveLast = false;
    } g_climb;
    // Climbing by the hands themselves (CLIMB_PHYSICAL). While he holds on at rest, the game's own slide over the
    // surface (xzfit: the routine its stick climbs him with) is handed the speed of the holding hands in place of its
    // animation's: his body goes where the hands pull it, as far and as fast, and stays put when they are still. The
    // view goes with the pull at once (the hand stays where it took hold); his body catches it up within frames.
    // ---- a point of a surface, as the game keeps one ----
    // The game's "geometry pointer" (0x40 bytes; his own, for the point he holds, is at his root + 0xC0): the collision
    // object, the polygon, the place on it, and the way to read them. The game's own GetGeometryPointerQuatPos
    // (0x01132270: a0 out - the surface's turn, then at +0x10 its place in the world; a1 the pointer) follows the
    // point as its surface moves: a colossus's limb as it walks and shakes. A copy kept from the moment a hand took
    // hold is that hand's hold on the colossus. Called on the game thread while the camera step has the game's
    // context (below its stack pointer, which nothing else uses then).
    // The game's scheduler can cut a game routine short at any call inside it (an interrupt is due): the routine
    // returns to the hook at once, half done, and is gone on with later, after the hook's own work has run. Counted
    // here per hook: how often its original came back cut. (0 the pose, 1 the weapon, 2 the motion matrix, 3 the
    // draw test, 4 the slide, 5 the frame's start, 6 the camera getter, 7 the camera manager, 8 a surface point's
    // place asked by the mod itself, on a copy of the registers.)
}
void sotcVrGuestThreads();
namespace
{
    PS2Runtime *g_rtKept = nullptr; // (for the stall watch, which runs on the headset's thread)
    struct Cuts
    {
        uint64_t calls[9] = {}, cut[9] = {}, before[9] = {};
        uint64_t finished = 0, unfinished = 0, steps = 0;         // the mod's own calls that were cut: run on to their end, or not
        uint64_t managerFinished = 0, managerUnfinished = 0, managerSteps = 0; // the camera manager, cut: run on to its end before the mod's step
    } g_cuts;
    inline bool cutNote(PS2Runtime *rt, int i, bool was)
    {
        const bool now = rt->eeScheduler().unwinding();
        ++g_cuts.calls[i];
        g_cuts.before[i] += was ? 1u : 0u;
        g_cuts.cut[i] += now && !was ? 1u : 0u;
        return now && !was;
    }
    inline bool cutWas(PS2Runtime *rt) { return rt->eeScheduler().unwinding(); }
    // Game code run on from where a set of registers stands until the routine begun there has returned (pc at
    // `back`, the stack at `sp`): each step is what the game's scheduler would run next for it. Stopping after any
    // step leaves the registers good to go on from, so the number of steps is bounded.
    bool guestFinish(uint8_t *rdram, R5900Context &c, PS2Runtime *rt, uint32_t back, uint32_t sp, int most, uint64_t &steps)
    {
        for (int i = 0; i < most; ++i)
        {
            if (c.pc == back && GPR_U32(&c, 29) == sp)
                return true;
            if (!rt->hasFunction(c.pc))
                return false;
            rt->lookupFunction(c.pc)(rdram, &c, rt);
            ++steps;
        }
        return c.pc == back && GPR_U32(&c, 29) == sp;
    }
    // One of the game's routines called by the mod on registers of its own (a copy: the game's are not touched),
    // run to its end. Before 2026-12-19 a call the scheduler cut short was left half done (its answer was thrown
    // away, but whatever the routine had begun in the game's memory stayed begun): now it is gone on with here.
    bool guestCall(uint8_t *rdram, R5900Context &c, PS2Runtime *rt, uint32_t address)
    {
        const uint32_t back = GPR_U32(&c, 31), sp = GPR_U32(&c, 29);
        const bool was = cutWas(rt);
        c.pc = address;
        rt->lookupFunction(address)(rdram, &c, rt);
        cutNote(rt, 8, was);
        if (c.pc == back && GPR_U32(&c, 29) == sp)
            return true;
        const bool done = guestFinish(rdram, c, rt, back, sp, 6000, g_cuts.steps);
        ++(done ? g_cuts.finished : g_cuts.unfinished);
        return done;
    }
    void cutReport(uint64_t frame)
    {
        static const char *const names[9] = {"pose", "weapon", "motion", "draw test", "slide", "frame start", "camera getter", "camera manager", "surface point (mod's own)"};
        char line[900];
        int n = 0;
        for (int i = 0; i < 9; ++i)
            n += std::snprintf(line + n, sizeof line - static_cast<size_t>(n), "%s%s %llu of %llu (already cut on entry %llu)", i ? "; " : "", names[i], static_cast<unsigned long long>(g_cuts.cut[i]),
                               static_cast<unsigned long long>(g_cuts.calls[i]), static_cast<unsigned long long>(g_cuts.before[i]));
        std::fprintf(stderr, "[vr-cut] game frame %llu: originals that came back cut short by the scheduler, so far: %s\n", static_cast<unsigned long long>(frame), line);
        std::fprintf(stderr, "[vr-cut] the mod's own calls that were cut: %llu run on to their end (%llu steps), %llu not; the camera manager cut before the mod's step: %llu run on to its end (%llu steps), %llu not\n",
                     static_cast<unsigned long long>(g_cuts.finished), static_cast<unsigned long long>(g_cuts.steps), static_cast<unsigned long long>(g_cuts.unfinished),
                     static_cast<unsigned long long>(g_cuts.managerFinished), static_cast<unsigned long long>(g_cuts.managerSteps), static_cast<unsigned long long>(g_cuts.managerUnfinished));
    }
    struct Gp
    {
        uint8_t raw[0x40];
        bool have = false;
    };
    bool gpTake(Gp &g, uint32_t at)
    {
        g.have = inRam(at, 0x40u) && inRam(raw32(at), 0x40u);
        if (g.have)
            std::memcpy(g.raw, g_ram + (at & 0x1FFFFFFu), 0x40u);
        return g.have;
    }
    // (tests, SOTC_VR_TEST_PROF=1: where the mod's own time goes, by part, written every 600 game frames)
    struct Prof
    {
        const char *name;
        double ms = 0;
        uint64_t n = 0;
    } g_prof[6] = {{"surface point lookups"}, {"the tie step"}, {"the visibility hook's own part"}, {"the palette hook"}, {"the climb step"}, {"the arms"}};
    struct ProfScope
    {
        Prof &p;
        std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
        explicit ProfScope(int i) : p(g_prof[i]) {}
        ~ProfScope() { p.ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(), ++p.n; }
    };
    void profReport(uint64_t frames)
    {
        static const bool on = std::getenv("SOTC_VR_TEST_PROF") != nullptr;
        if (!on || frames % 600u != 0u)
            return;
        std::fprintf(stderr, "[vr-prof] over 600 game frames, ms a frame (calls a frame):");
        for (Prof &p : g_prof)
            std::fprintf(stderr, " %s %.3f (%.1f);", p.name, p.ms / 600.0, p.n / 600.0), p.ms = 0, p.n = 0;
        std::fprintf(stderr, "\n");
    }
    // The game's routine goes to the game's "recover point" when the pointer's kind (the word at +0x30) is not one of
    // its eleven: it calls iosJumpRecoverPoint 0x001B3410 with a message and then returns. This was suspected of the
    // freeze of 2026-12-19 on build 625c825f ("game fully froze", "when climbing on grass wall") and is NOT its cause
    // as far as the runs show: forced 967 times from inside a question of ours with the guards off the game ran on
    // (run bg2), and with his own hold point given kind 11 the game's own code went there twice, he fell off the wall
    // and the game ran on (run own1). The guards stay as a net: a pointer of another kind is never handed over, a
    // visit to the recover point from inside a question of ours is turned into "no answer", and every such visit
    // from the game's own code is written to the log. The freeze itself is not explained: see the stall watch
    // (native_vr::gameThreadMark).
    bool g_gpAsking = false, g_gpStopped = false;
    uint64_t g_gpBadKind = 0, g_gpStops = 0;
    PS2Runtime::RecompiledFunction g_recoverOriginal[2] = {nullptr, nullptr};
    template <int N>
    void recoverHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        static const bool raw = std::getenv("SOTC_VR_TEST_BAD_GP") && std::atoi(std::getenv("SOTC_VR_TEST_BAD_GP")) == 2; // (tests: the stop is let through, to see it)
        char text[121] = {0};
        const uint32_t at = GPR_U32(ctx, 4);
        for (int i = 0; i < 120 && inRam(at + static_cast<uint32_t>(i), 1u); ++i)
        {
            const char c = static_cast<char>(rdram[(at + static_cast<uint32_t>(i)) & 0x1FFFFFFu]);
            if (!c)
                break;
            text[i] = c >= 32 && c < 127 ? c : ' ';
        }
        if (g_gpAsking && !raw)
        {
            g_gpStopped = true;
            if (++g_gpStops <= 10u)
                std::fprintf(stderr, "[vr-tie] game frame %llu: the game went to its recover point while a surface point's place was asked (\"%s\"): turned back, the point counts as lost (%llu so far)\n",
                             static_cast<unsigned long long>(g_body.frames), text, static_cast<unsigned long long>(g_gpStops));
            ctx->pc = GPR_U32(ctx, 31);
            return;
        }
        static uint64_t said = 0;
        if (++said <= 20u)
            std::fprintf(stderr, "[vr] game frame %llu: the game goes to its recover point (routine %d, called from %08x%s): \"%s\"\n", static_cast<unsigned long long>(g_body.frames), N, GPR_U32(ctx, 31),
                         g_gpAsking ? ", from inside a question of the mod's, let through by the test switch" : "", text);
        g_recoverOriginal[N](rdram, ctx, runtime);
    }
    bool gpPlace(const Gp &g, V3 &pos, V3 &X, V3 &Y, V3 &Z)
    {
        if (!g.have || !g_guestCtx || !g_guestRt)
            return false;
        ProfScope prof(0);
        static const int bad = std::getenv("SOTC_VR_TEST_BAD_GP") ? std::atoi(std::getenv("SOTC_VR_TEST_BAD_GP")) : 0; // (tests: from game frame 700 on every pointer is of kind 11; 2: and the guards are off)
        uint32_t kind;
        std::memcpy(&kind, g.raw + 0x30u, 4);
        if (bad && g_body.frames >= 700u)
            kind = 11u;
        if (kind >= 11u && bad != 2)
        {
            if (++g_gpBadKind <= 10u)
                std::fprintf(stderr, "[vr-tie] game frame %llu: a surface point of kind %u, which the game's routine does not know: not asked, the point counts as lost (%llu so far)\n",
                             static_cast<unsigned long long>(g_body.frames), kind, static_cast<unsigned long long>(g_gpBadKind));
            return false;
        }
        static const bool have = g_guestRt->hasFunction(0x01132270u);
        if (!have)
            return false;
        const uint32_t sp = GPR_U32(g_guestCtx, 29), in = (sp - 0x100u) & ~0xFu, out = in - 0x40u, callSp = out - 0x40u;
        if (!inRam(callSp - 0x800u, 0xA00u))
            return false;
        std::memcpy(g_ram + (in & 0x1FFFFFFu), g.raw, 0x40u);
        std::memcpy(g_ram + ((in + 0x30u) & 0x1FFFFFFu), &kind, 4);
        std::memset(g_ram + (out & 0x1FFFFFFu), 0, 0x40u);
        R5900Context tmp = *g_guestCtx;
        SET_GPR_U32(&tmp, 4, out);
        SET_GPR_U32(&tmp, 5, in);
        SET_GPR_U32(&tmp, 29, callSp);
        g_gpAsking = true, g_gpStopped = false;
        native_vr::gameThreadMark("asking the game for a surface point's place");
        const bool done = guestCall(g_ram, tmp, g_guestRt, 0x01132270u);
        native_vr::gameThreadMark("past a surface point's place");
        g_gpAsking = false;
        if (g_gpStopped || !done)
            return false;
        const double x = -real(out), y = -real(out + 4u), z = -real(out + 8u), w = real(out + 12u), n = x * x + y * y + z * z + w * w;
        pos = V3{real(out + 0x10u), real(out + 0x14u), real(out + 0x18u)};
        if (!(n > 0.5 && n < 2.0) || !finite(pos))
            return false;
        // (the game's turns are read the other way round from the usual: see rootAxes)
        X = V3{1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w)};
        Y = V3{2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w)};
        Z = V3{2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)};
        return true;
    }
    struct OnBoss
    {
        int bone = -1;
        V3 local, first;
        V3 ax, ay, az, at; // the bone's own axes and place in the world, this frame
        bool ok = false;
    } g_onBoss;
    bool rootAxes(uint32_t object, V3 &X, V3 &Y, V3 &Z);
    struct Slide
    {
        V3 owed;                 // world metres his body has still to go (the view is this far ahead of it)
        V3 steady;               // what the slide is sent after: his surface point short of the hands' holds (tieStep)
        bool steadyHave = false;
        V3 prev[2], way;         // the holding hands a frame ago (play space); the late pulls' sum, for the stick's way
        bool have[2] = {false, false}, on = false;
        float stickX = 0, stickF = 1;
        uint64_t calls = 0, driven = 0, frames = 0, waited = 0, shaken = 0, told = 0;
        double pulled = 0, asked = 0, went = 0; // metres: the hands pulled, his body was sent, he went on the colossus (in its bone's frame)
        V3 lastLocal;
        int lastBone = -1;
        V3 sent;                    // what the slide was handed in the frame just run (world metres; zero if it was not)
        double gainUp = 0, gainDown = 0; // of what was sent, how much of it he went on the colossus: sums of step.sent and of sent.sent
        double slideUp = 0, slideDown = 0; // the same by the slide's own count: his place after it against before, with what it was sent
        uint64_t pushed = 0;        // frames the stick was pushed for the slide
        V3 seat;                    // his head from his root as he hangs still: the view's place on him while he holds on (not his animated head)
        bool seatHave = false;
        V3 plant[2], plantRel[2];   // where his root was on the colossus (its bone's frame) when a hand took hold, and the hand from there (world axes)
        int plantBone[2] = {-1, -1};
        bool plantHave[2] = {false, false};
        double plantSum = 0, plantWorst = 0; // how far a holding hand strayed from there at rest: metres summed over frames, the worst
        uint64_t plantN = 0;
        double startY = 0;          // his root's height when he first hung
        bool startHave = false;
        uint64_t blocked = 0;       // frames the slide was sent over 2 mm and moved him under a quarter of it that way
        double hold = 0;            // seconds the stick stays pushed after the last distance was owed
        uint64_t owedSince = 0, starts = 0, startFrames = 0, startWorst = 0; // frames from a pull's start to the slide's first run with it
    } g_slide;
    bool g_shakeDue = false; // SHAKE_PULL: pulls of the shake just over were handed to the holds
    constexpr double kSlideGain = 0.5;
    constexpr double kSlideDead = 0.015; // m a holding hand moves before its move counts (a hand's tremble does not climb him)
    // His head from his root, for the view: while he holds on by the hands it is where his head is as he hangs still,
    // not where the climbing or the shaking animation throws it.
    V3 headRel(const Player &p) { return g_slide.seatHave ? g_slide.seat : p.head - p.root; }
    constexpr double kSlideTop = 3.0, kSlideReach = 0.6, kSlideLean = 0.30; // m/s his body is sent at most; m the view may be ahead; m of it off the surface
    V3 playToWorld(const float v[3]);
    // ---- tied to what the hands hold (CLIMB_PHYSICAL) ----
    // A hand that takes hold is fixed to the thing it holds: to the point of the colossus's skin under it (the game's
    // own surface point of that moment, followed as the limb walks and shakes: see Gp), or to the world for a ledge.
    // While a hand holds, the play space hangs from the hands - the view is where the hands' holds put it, and his
    // body is no part of that. What his body is short of the view (`err`) is what the slide is sent after: his body
    // follows the player, not the player his body. A shake swings his body and leaves the view on its hold.
    // Session of 2026-12-19 on 97ac775b, where the view rode his body and his body chased the hands: a holding hand
    // was 0.55 m from its place on the colossus on average, 2.1 m at worst ("i would grab and drag behind it").
    struct Tie
    {
        bool on[2] = {false, false};
        Gp gp[2];
        bool onGp[2] = {false, false};
        V3 local[2], world[2], last[2]; // a hold in its surface point's axes, or in the world; and where it was last (world)
        native_vr::Hand hand[2];        // the holding hands as last read
        V3 adj;                         // a glide of the holds (a snap onto the game's grab): added to them, fades
        V3 origin, err;                 // the play space's origin the hands ask for; and that minus the one on his body
        bool have = false;
        bool snapDue = false;
        int lead = 0;
        double snapLeft = 0;
        unsigned recentres = 0;
        bool held[2] = {false, false};  // the hand has held since the hands last had nothing (its last hold still counts for his body's place)
        bool frozen[2] = {false, false}; // the hand has let go and its hold is kept a moment (CLIMB_SWAP): it is read no more, the view stays on the hold
        double since[2] = {0, 0};       // seconds since it let go
        V3 gameWrist[2];                // his wrists as the game posed them, before the controllers' arms (world)
        uint64_t gameWristAt = 0;
        double sticky = 0;              // the ledge's stick, kept on a moment
        int side = 0;
        bool over = false;
        uint64_t overAt = 0;     // the game frame the hands were first pushed down far enough (the jump is pressed from then)
        uint64_t frames = 0, ties = 0, gpTies = 0, snaps = 0, slips = 0, nRest = 0, nSwing = 0, told = 0, edgeFrames = 0, overs = 0;
        double slipM = 0, snapM = 0, errRest = 0, errSwing = 0, errRestWorst = 0, errSwingWorst = 0, flatRest = 0;
    } g_tie;
    constexpr double kTieReach = 0.70, kTieSwing = 1.80; // m the view may be from his body at rest, and while he is swung about
    V3 playToWorld(const float v[3]);
    V3 handAt(const native_vr::Hand &h, V3 origin) { return origin + playToWorld(h.pos) * (1.0 / native_vr::worldScale()); }
    V3 tieAnchor(int h)
    {
        Tie &t = g_tie;
        V3 pos, X, Y, Z;
        if (!t.onGp[h])
            t.last[h] = t.world[h];
        else if (gpPlace(t.gp[h], pos, X, Y, Z))
            t.last[h] = pos + X * t.local[h].x + Y * t.local[h].y + Z * t.local[h].z;
        return t.last[h] + t.adj;
    }
    // (`at`: the hold itself, in the world, without the glide)
    void tieSet(int h, V3 at, uint32_t object)
    {
        Tie &t = g_tie;
        V3 pos, X, Y, Z;
        static const bool noGp = std::getenv("SOTC_VR_TEST_TIE_WORLD") != nullptr; // (tests: every hold fixed to the world)
        t.onGp[h] = !noGp && gpTake(t.gp[h], object + 0x90u + 0xC0u) && gpPlace(t.gp[h], pos, X, Y, Z) && length(pos - at) < 2.5;
        if (t.onGp[h])
        {
            const V3 d = at - pos;
            t.local[h] = V3{dot(d, X), dot(d, Y), dot(d, Z)};
        }
        t.world[h] = at, t.last[h] = at;
    }
    // The play space's origin the holding hands ask for (`posed`: for a frame being posed - with the hands its arms
    // are solved to).
    bool tieOrigin(V3 &o, bool posed)
    {
        Tie &t = g_tie;
        V3 sum{};
        int n = 0;
        for (int h = 0; h < 2; ++h)
            if (t.on[h])
            {
                const native_vr::Hand &hd = posed && !t.frozen[h] ? g_arm[h].hand : t.hand[h];
                sum = sum + (tieAnchor(h) - playToWorld(hd.pos) * (1.0 / native_vr::worldScale())), ++n;
            }
        if (n == 0)
            return false;
        o = sum * (1.0 / n);
        return finite(o);
    }
    V3 viewPlace(const Player &p, V3 off, V3 steady, double bobY, bool hands);
    // How far the eyes are from the skin he holds: the game's own surface point under his grip and its axes, which go
    // with the limb through a shake (his body does not: it is flung about). Counted by what he does; metres of the player's.
    bool eyeFromSkin(const Player &p, V3 origin, double &d, V3 &n, V3 &pn)
    {
        Gp own;
        V3 gx, gy, gz;
        float hp[3], hq[4];
        if (!native_vr::headPose(hp, hq) || !gpTake(own, p.object + 0x90u + 0xC0u) || !gpPlace(own, pn, gx, gy, gz))
            return false;
        n = unit(gy);
        d = dot(origin + playToWorld(hp) * (1.0 / native_vr::worldScale()) - pn, n) * native_vr::worldScale();
        static const double wrong = std::getenv("SOTC_VR_TEST_SKIN_WRONG") ? std::atof(std::getenv("SOTC_VR_TEST_SKIN_WRONG")) : 0.0; // (tests: the skin taken for this much further out than it is, m)
        d -= wrong;
        return std::isfinite(d) && std::fabs(d) < 3.0;
    }
    // SKIN_KEEP: while he holds on, whatever the view hangs from (the hands' holds, or his own body while he is shaken:
    // that one is thrown against the limb, and the eyes went in with it), the eyes stay this far out of the skin he
    // holds. The view is pushed straight out from the skin: at once, and back over half a second. Worked out at the end
    // of the camera step for the next frame, so that the arms are posed and the camera is placed with the same push.
    V3 g_skinPush;
    void skinStep(const Player &p, V3 origin, double dt)
    {
        struct Count { uint64_t n = 0, in = 0, near = 0, bareIn = 0; double least = 9, bareLeast = 9, sum = 0; };
        static Count c[3];
        static uint64_t frames = 0, pushed = 0;
        static double most = 0;
        static const char *const name[3] = {"at rest", "shaken", "climbing or catching"};
        const uint32_t mode = p.ok ? raw32(p.object + 0x7E0u) : 0u;
        const double keep = native_vr::settings().skinKeep, scale = native_vr::worldScale();
        double d = 0;
        V3 n, pn, want{};
        // (nor in 9e98, the game's "afloat, clinging": at the seventh colossus's tail the eyes read as in the skin for 9 s on end)
        const bool on = p.ok && g_body.first && holdMode(mode) && mode != 0x018D9E68u && mode != 0x018D9E98u && !ledgeMode(mode) && eyeFromSkin(p, origin, d, n, pn);
        if (on)
        {
            const double bare = d - dot(g_skinPush, n) * scale; // (where they would be without the push)
            // (a slam against the limb comes at 1 to 3 m/s and the push is a frame late: where they will be 0.06 s on counts)
            static double bareWas = 0;
            static uint64_t wasAt = 0;
            const double rate = wasAt + 1u == g_body.frames && dt > 1e-4 ? std::clamp((bare - bareWas) / dt, -4.0, 0.0) : 0.0, soon = bare + rate * 0.06;
            bareWas = bare, wasAt = g_body.frames;
            if (keep > 0.0 && soon < keep)
                want = n * (std::min(keep - soon, 1.0) / scale);
            static const char *const inside = std::getenv("SOTC_VR_TEST_SKIN_IN"); // (tests: the eyes put that far INTO the skin, m)
            if (inside)
                want = n * ((-std::atof(inside) - bare) / scale);
            Count &k = c[mode == 0x018D9EB0u ? 0 : mode == 0x018D9F40u || mode == 0x018D9F58u ? 1 : 2];
            ++k.n, k.in += d < 0.0 ? 1u : 0u, k.near += d < 0.10 ? 1u : 0u, k.least = std::min(k.least, d), k.sum += d, k.bareIn += bare < 0.0 ? 1u : 0u, k.bareLeast = std::min(k.bareLeast, bare);
            static const bool each = std::getenv("SOTC_VR_TEST_SKIN") != nullptr;
            if (each && frames % 6u == 0u)
                std::fprintf(stderr, "[vr-skin] frame %llu mode %04x: %.3f m, without the push %.3f\n", static_cast<unsigned long long>(g_body.frames), mode & 0xFFFFu, d, bare);
            if (++frames % 600u == 0u)
                for (int i = 0; i < 3; ++i)
                    if (c[i].n)
                        std::fprintf(stderr, "[vr-skin] %s: %llu frames held, the eyes in the skin in %llu, nearer than 0.10 m in %llu; nearest %.2f m, on average %.2f (without the push: in it in %llu, nearest %.2f); pushed out in %llu frames, %.2f m at most\n",
                                     name[i], static_cast<unsigned long long>(c[i].n), static_cast<unsigned long long>(c[i].in), static_cast<unsigned long long>(c[i].near), c[i].least, c[i].sum / c[i].n,
                                     static_cast<unsigned long long>(c[i].bareIn), c[i].bareLeast, static_cast<unsigned long long>(pushed), most);
        }
        // (The picture is NOT darkened for it. Builds ce78f4e7 and d3695aad did, for the frame or two in the skin seen on
        // the first colossus's calf; on the third's arm a player had it black for up to 2.7 s at a time (2026-12-23). The
        // skin is only known as a flat plane at his hold, so "in it" can be wrong for as long as he hangs there, and a
        // wrong push is a far smaller harm than no picture. SOTC_VR_TEST_SKIN_DARK=1: darkened as then.)
        static const bool dark = std::getenv("SOTC_VR_TEST_SKIN_DARK") != nullptr;
        native_vr::setSkinDark(dark && on && keep > 0.0 && d < -0.05 ? static_cast<float>(std::clamp((-0.05 - d) / 0.10, 0.0, 1.0)) : 0.0f);
        // (each stretch of it longer than a quarter second is written down, to learn which it was: his eyes in, or the plane wrong)
        {
            static double inFor = 0, deepest = 0, bareDeep = 0;
            static V3 n0;
            static uint32_t mode0 = 0, poly0 = 0;
            static uint64_t from = 0, told = 0;
            if (on && d < -0.05)
            {
                if (inFor <= 0.0)
                    deepest = bareDeep = 0, n0 = n, mode0 = mode, poly0 = raw32(p.object + 0x90u + 0xC4u), from = g_body.frames;
                inFor += dt, deepest = std::min(deepest, d), bareDeep = std::min(bareDeep, d - dot(g_skinPush, n) * scale);
            }
            else if (inFor > 0.0)
            {
                if (inFor > 0.25 && ++told <= 60u)
                    std::fprintf(stderr, "[vr-skin] game frames %llu to %llu: the eyes read as in the skin for %.2f s, %.2f m deep at most (%.2f without the push); mode %04x then %04x, surface %08x then %08x, its way out "
                                         "%.2f %.2f %.2f; hands holding %d%d\n", static_cast<unsigned long long>(from), static_cast<unsigned long long>(g_body.frames), inFor, -deepest, -bareDeep, mode0 & 0xFFFFu,
                                 mode & 0xFFFFu, poly0, p.ok ? raw32(p.object + 0x90u + 0xC4u) : 0u, n0.x, n0.y, n0.z, g_tie.on[0], g_tie.on[1]);
                inFor = 0;
            }
        }
        // (how the push changes the way the view moves: its change of speed from frame to frame, with it and without)
        {
            static V3 a1, a2, b1, b2;
            static int have = 0;
            static double with = 0, without = 0, worstWith = 0, worstWithout = 0;
            static uint64_t m = 0;
            const V3 bareAt = origin - g_skinPush;
            have = on ? have + 1 : 0;
            if (have > 2)
            {
                const double x = length(origin - a1 * 2.0 + a2) * scale, y = length(bareAt - b1 * 2.0 + b2) * scale;
                with += x, without += y, worstWith = std::max(worstWith, x), worstWithout = std::max(worstWithout, y);
                if (++m % 600u == 0u)
                    std::fprintf(stderr, "[vr-skin] the view's jerk, m a frame a frame: %.4f with the push, %.4f without; worst %.3f and %.3f\n", with / m, without / m, worstWith, worstWithout);
            }
            a2 = a1, a1 = origin, b2 = b1, b1 = bareAt;
        }
        const double grow = length(want) > length(g_skinPush) ? 0.03 : 0.25;
        g_skinPush = g_skinPush + (want - g_skinPush) * (1.0 - std::exp(-dt / grow));
        if (!finite(g_skinPush) || (length(want) < 1e-6 && length(g_skinPush) < 0.002))
            g_skinPush = V3{};
        if (length(g_skinPush) > 0.0)
            ++pushed, most = std::max(most, length(g_skinPush) * scale);
    }
    // Each frame, before the view is placed (game thread, in the camera step).
    double colossusFar(const Player &p);
    uint32_t g_bossNow();
    bool nearColossus(const Player &p) { return colossusFar(p) < 15.0; }
    // SHAKE_PULL. While a colossus shakes him the game moves him nowhere, and the holds are given up (SHAKE_LOCK): what the
    // hands pulled meanwhile was lost. On the sixth colossus's beard he is shaken 66 frames at a time with a median of 11
    // calm ones between (a player's log, 2026-12-24): hardly a pull counted. So the pulls are added up along his own axes, with
    // what was still owed as the shake began, and handed to the holds as they are taken again: the view glides there, his body after it.
    struct ShakePull
    {
        double x = 0, z = 0; // world units along his root's X (across) and Z (up him)
        double x0 = 0, z0 = 0; // of that, still owed as the shake began
        bool have = false, was[2] = {false, false};
        V3 at[2];
        uint64_t paid = 0, told = 0;
        double sum = 0;
        uint64_t stuck = 0;      // slides in a row that did not move him
        int after = 0;           // rest frames counted since the last shake
        double went = 0, asked = 0, totalAsked = 0, totalWent = 0; // what he then climbed of it, along its way
        V3 way;
    } g_shakePull;
    constexpr double kShakePullMost = 0.8, kShakePullLeast = 0.10; // m
    void shakePullStep(const Player &p, uint32_t mode)
    {
        ShakePull &k = g_shakePull;
        const native_vr::Settings &s = native_vr::settings();
        V3 X, Y, Z;
        const bool shaken = p.ok && shakeLocked(mode) && s.climbPhysical;
        if (!shaken || !rootAxes(p.object, X, Y, Z))
        {
            k.was[0] = k.was[1] = false;
            if (!p.ok || !holdMode(mode) || ledgeMode(mode) || !(g_climb.grab[0] || g_climb.grab[1]))
                k.have = false, k.x = k.z = 0;
            return;
        }
        if (!k.have)
        {
            k.have = true, k.x = k.z = 0;
            if (g_slide.steadyHave && g_slide.on && g_shakePull.stuck < 5u) // (nothing of a pull the game was not letting him make)
                k.x = dot(g_slide.steady, X), k.z = dot(g_slide.steady, Z);
            k.x0 = k.x, k.z0 = k.z;
        }
        V3 sum{};
        int n = 0;
        for (int h = 0; h < 2; ++h)
        {
            native_vr::Hand now;
            const bool holds = g_climb.grab[h] && !g_climb.kept[h] && native_vr::hand(h, now) && now.valid;
            if (holds)
            {
                const V3 is{now.pos[0], now.pos[1], now.pos[2]};
                if (k.was[h] && length(is - k.at[h]) < 0.25)
                    sum = sum + (k.at[h] - is), ++n;
                k.at[h] = is;
            }
            k.was[h] = holds;
        }
        if (n > 0)
        {
            const float v[3] = {static_cast<float>(sum.x / n), static_cast<float>(sum.y / n), static_cast<float>(sum.z / n)};
            const V3 w = playToWorld(v) * (1.0 / native_vr::worldScale());
            k.x += dot(w, X), k.z += dot(w, Z);
            const double most = kShakePullMost / native_vr::worldScale(), size = std::hypot(k.x, k.z);
            if (size > most)
                k.x *= most / size, k.z *= most / size;
        }
    }
    void tieStep(const Player &p, double dt)
    {
        ProfScope prof(1);
        profReport(g_body.frames);
        if (static const bool test = std::getenv("SOTC_VR_TEST_GRIP_FULL") != nullptr; p.ok)
        {
            // (ENDLESS_GRIP, a cheat row in the menu, and tests: his grip does not tire - the gauge is kept at the most it has been)
            const bool full = test || native_vr::settings().endlessGrip;
            static float most = 0.0f;
            float now;
            std::memcpy(&now, g_ram + (0x011E3EE0u & 0x1FFFFFCu), 4);
            if (now > most)
                most = now;
            else if (full && now < most)
                std::memcpy(g_ram + (0x011E3EE0u & 0x1FFFFFCu), &most, 4);
        }
        if (static const char *slot = std::getenv("SOTC_VR_TEST_EDGE_SAVE"); slot && *slot && p.ok)
        {
            // (tests: a state the moment he hangs from a ledge's edge, for runs that start there)
            static int held = 0;
            static bool done = false;
            held = raw32(p.object + 0x7E0u) == 0x018D9FB8u ? held + 1 : 0;
            if (held == 4 && !done)
            {
                done = true;
                _putenv_s("PS2X_INPUT_SCRIPT", "");
                const bool ok = savestates::tryRequest(savestates::Action::Save, std::atoi(slot));
                std::fprintf(stderr, "[vr-test] game frame %llu: he hangs from an edge at %.1f %.1f %.1f: a state to slot %s %s\n", static_cast<unsigned long long>(g_body.frames), p.root.x, p.root.y,
                             p.root.z, slot, ok ? "asked for" : "refused");
            }
        }
        if (static const bool phase = std::getenv("SOTC_VR_TEST_PHASE") != nullptr; phase)
        {
            // (tests: is his body's place of this frame in step with the surface's place of this frame? At rest, not
            // moving on it, his root from his own surface point should not change as the limb moves: the part of its
            // change that goes with the surface's travel, in frames of lag, is counted here.)
            static V3 pp, pr;
            static int run = 0;
            static double sAB = 0, sAA = 0, travel = 0, wobble = 0;
            static uint64_t n = 0;
            Gp now;
            gpTake(now, p.object + 0x90u + 0xC0u);
            V3 pn, x, y, z;
            if (raw32(p.object + 0x7E0u) == 0x018D9EB0u && gpPlace(now, pn, x, y, z))
            {
                const V3 r = p.root - pn;
                if (++run > 3)
                {
                    const V3 dp = pn - pp, dr = r - pr;
                    sAB += dot(dr, dp), sAA += dot(dp, dp), travel += length(dp), wobble += length(dr), ++n;
                    if (n % 150u == 0u)
                        std::fprintf(stderr, "[vr-phase] %llu rest frames: the surface travelled %.4f m a frame, his root from it changed %.4f m a frame; the part that goes with the travel: %.2f frames of lag\n",
                                     static_cast<unsigned long long>(n), travel / n, wobble / n, sAA > 1e-9 ? -sAB / sAA : 0.0);
                }
                pp = pn, pr = r;
            }
            else
                run = 0;
        }
        const native_vr::Settings &s = native_vr::settings();
        Tie &t = g_tie;
        Body &b = g_body;
        const Climb &c = g_climb;
        const uint32_t mode = p.ok ? raw32(p.object + 0x7E0u) : 0u;
        // (mode 9e68 is his reach in the air: R1 with nothing caught yet. In the session of 2026-12-19 it began 7
        // "holds" and none became one: 5 ended in a crouch 37 frames on, the view pinned in mid-air on a hold that was
        // not there and then slid up to 0.6 m back onto him. The view stays on his body through a reach; it is tied
        // when the game has caught, mode 9ee0. SOTC_VR_TEST_TIE_REACH=1: tied in a reach too, as before.)
        static const bool tieReach = std::getenv("SOTC_VR_TEST_TIE_REACH") != nullptr;
        const bool reach = mode == 0x018D9E68u && !tieReach;
        const bool hangs = p.ok && holdMode(mode), can = s.climbHands && handsWay(mode) && hangs && !reach;
        {
            static bool was = false;
            static uint64_t told = 0;
            if (reach && !was && told < 100u && ++told)
                std::fprintf(stderr, "[vr-tie] game frame %llu: he reaches in the air with nothing caught yet (mode 9e68): the view stays on his body\n", static_cast<unsigned long long>(b.frames));
            was = reach;
        }
        shakePullStep(p, mode);
        if (ShakePull &k = g_shakePull; k.after > 0 && !(p.ok && mode == 0x018D9EB0u && --k.after > 0))
        {
            k.after = 0, k.totalAsked += k.asked, k.totalWent += k.went;
            if (k.told <= 200u)
                std::fprintf(stderr, "[vr-shake] game frame %llu: of the %.2f m pulled in the shake he climbed %.2f m in the calm after it (in all %.1f of %.1f m, SHAKE_PULL %s)\n", static_cast<unsigned long long>(g_body.frames),
                             k.asked * native_vr::worldScale(), k.went * native_vr::worldScale(), k.totalWent * native_vr::worldScale(), k.totalAsked * native_vr::worldScale(), native_vr::settings().shakePull ? "on" : "off");
        }
        const V3 base = p.ok ? viewPlace(p, b.off, b.steadyPos, b.bobY, false) : V3{};
        const V3 cur = t.have ? t.origin : base + g_slide.owed; // (where the play space's origin is seen now)
        t.adj = t.adj * std::exp(-dt / 0.06);
        if (length(t.adj) < 0.002)
            t.adj = V3{};
        bool turned = false;
        if (const unsigned r = native_vr::recentres(); r != t.recentres)
            t.recentres = r, turned = true; // (a recentre moves the hands in the play space: the holds are taken again where they are)
        const bool had = t.on[0] || t.on[1];
        for (int h = 0; h < 2; ++h)
        {
            native_vr::Hand now;
            const bool tracked = s.hands && native_vr::hand(h, now) && now.valid;
            if (!(can && c.grab[h] && tracked) || (c.kept[h] && !t.on[h]))
            {
                t.on[h] = t.frozen[h] = false;
                continue;
            }
            if (c.kept[h])
            {
                t.frozen[h] = true; // (let go, kept for the other hand: where the open hand goes now moves nothing)
                continue;
            }
            const bool back = t.frozen[h]; // (closed again before the other took over: held anew where it is now)
            t.frozen[h] = false;
            const bool fresh = !t.on[h];
            const V3 was{t.hand[h].pos[0], t.hand[h].pos[1], t.hand[h].pos[2]}, is{now.pos[0], now.pos[1], now.pos[2]};
            const bool jumped = !fresh && length(is - was) > 0.25; // (a tracking jump is no pull)
            t.hand[h] = now;
            if (fresh || turned || jumped || back)
            {
                tieSet(h, handAt(now, cur) - t.adj, p.object);
                t.on[h] = true;
                if (fresh)
                {
                    ++t.ties;
                    if (t.onGp[h])
                        ++t.gpTies;
                    if (!had && !t.on[1 - h])
                        t.snapDue = s.climbSnap, t.lead = h, t.snapLeft = 1.0;
                    if (V3 X, Y, Z; t.told < 200u && rootAxes(p.object, X, Y, Z) && ++t.told)
                        std::fprintf(stderr, "[vr-tie] game frame %llu: the %s hand holds (%s); the surface is %.0f deg left of the play space's forward, the head looks %.0f deg left of it\n",
                                     static_cast<unsigned long long>(b.frames), h ? "right" : "left", t.onGp[h] ? "a point of a moving surface" : "a place in the world",
                                     leftOf(b.fwd, level(Y * -1.0)) * 180.0 / kPi, headYaw() * 180.0 / kPi);
                }
            }
        }
        if (!(t.on[0] || t.on[1]))
        {
            if (t.have)
                g_slide.owed = t.origin - base; // (let go: the view glides back onto his body from where it is)
            t.have = t.snapDue = false, t.adj = V3{}, t.side = 0, t.over = false;
            t.held[0] = t.held[1] = false, t.frozen[0] = t.frozen[1] = false, g_slide.steadyHave = false;
            return;
        }
        const bool rest = mode == 0x018D9EB0u, edge = mode == 0x018D9FB8u;
        // The first hand to take hold lands on what the game grabbed: once he hangs still, the holds are moved - both
        // by the same step - so that this hand is where the game's own hand of that side grips, and the view glides
        // with them (CLIMB_SNAP). After that the hands hold wherever they are put.
        if (t.snapDue)
        {
            t.snapLeft -= dt;
            if ((rest || edge) && t.on[t.lead] && t.gameWristAt + 3u >= b.frames)
            {
                const V3 shift = t.gameWrist[t.lead] - tieAnchor(t.lead);
                if (finite(shift) && length(shift) < 1.5)
                {
                    for (int h = 0; h < 2; ++h)
                        if (t.on[h])
                            tieSet(h, t.last[h] + shift, p.object);
                    t.adj = t.adj - shift;
                    ++t.snaps, t.snapM += length(shift);
                    if (t.told < 200u && ++t.told)
                        std::fprintf(stderr, "[vr-tie] game frame %llu: the %s hand's hold is moved %.2f m onto the game's grab (%.2f %.2f %.2f); the view glides with it\n",
                                     static_cast<unsigned long long>(b.frames), t.lead ? "right" : "left", length(shift), shift.x, shift.y, shift.z);
                }
                t.snapDue = false;
            }
            else if (t.snapLeft <= 0.0 || !t.on[t.lead])
                t.snapDue = false;
        }
        if (ShakePull &k = g_shakePull; k.have && rest)
        {
            if (V3 X, Y, Z; std::hypot(k.x, k.z) * native_vr::worldScale() > kShakePullLeast && rootAxes(p.object, X, Y, Z))
            {
                const V3 shift = X * k.x + Z * k.z;
                k.after = 20, k.went = 0, k.asked = length(shift), k.way = unit(shift);
                if (s.shakePull)
                {
                    for (int h = 0; h < 2; ++h)
                        if (t.on[h])
                            tieSet(h, t.last[h] + shift, p.object);
                    t.adj = t.adj - shift, g_shakeDue = true;
                }
                ++k.paid, k.sum += length(shift) * native_vr::worldScale();
                if (++k.told <= 200u)
                    std::fprintf(stderr, "[vr-shake] game frame %llu: the shake is over: %.2f m across and %.2f m up him, pulled meanwhile (owed before it: %.2f and %.2f), are climbed now (%llu such, %.1f m)\n",
                                 static_cast<unsigned long long>(b.frames), k.x * native_vr::worldScale(), k.z * native_vr::worldScale(), k.x0 * native_vr::worldScale(), k.z0 * native_vr::worldScale(), static_cast<unsigned long long>(k.paid), k.sum);
            }
            k.have = false, k.x = k.z = 0;
        }
        V3 o;
        if (!tieOrigin(o, false))
        {
            t.have = false;
            return;
        }
        V3 err = o - base;
        // (his body cannot always come: a place the game will not climb, a fall. Past the reach the holds slip toward
        // him - the hand slides on the surface - so the view is never far from the body the game plays.)
        // (after a swing his body is given a second to come back before the reach is the one at rest)
        static double wide = 0.0;
        wide = rest || edge ? std::max(0.0, wide - dt / 1.0) : 1.0;
        const double limit = kTieReach + (kTieSwing - kTieReach) * wide;
        // (at rest on a surface "from his body" is his grip point from the holds - below - as of the frame before; his
        // animated body hangs from that point now over it, now half a metre under it)
        const V3 far = rest && g_slide.steadyHave ? g_slide.steady : err;
        if (length(far) > limit)
        {
            const V3 excess = far * (1.0 - limit / length(far));
            for (int h = 0; h < 2; ++h)
                if (t.on[h])
                    tieSet(h, t.last[h] - excess, p.object), native_vr::pulse(h, 0.25f, 0.02);
            o = o - excess, err = o - base;
            ++t.slips, t.slipM += length(excess);
        }
        // (the face stays out of the fur: the game's hand grips the skin under it, and a hand held close to the chest
        // would bring the eyes into the fur's depth. At rest the view comes no nearer the surface than his own head
        // hangs from it, less 5 cm: the holds are moved out from the skin by the rest.)
        // (also while he catches hold, mode 9ee0, with 15 cm of leave. Not while he is shaken: his own body's lean is
        // the measure, and it is flung about then.)
        // SOTC_VR_KEEPOUT_CATCH=0: at rest only, as before.
        static const bool catchToo = !(std::getenv("SOTC_VR_KEEPOUT_CATCH") && std::atoi(std::getenv("SOTC_VR_KEEPOUT_CATCH")) == 0);
        if (V3 X, Y, Z; (rest || (catchToo && mode == 0x018D9EE0u)) && rootAxes(p.object, X, Y, Z))
            if (const double keep = rest ? 0.05 : 0.15, n = dot(err, Y); n < -keep)
            {
                const V3 in = Y * (n + keep);
                if (static uint64_t told = 0; !rest && ++told <= 40u)
                    std::fprintf(stderr, "[vr-tie] game frame %llu: catching hold, the view was %.2f m into the surface past his own body: the holds are moved out by %.2f m (its %llu)\n",
                                 static_cast<unsigned long long>(g_body.frames), -n * native_vr::worldScale(), -(n + keep) * native_vr::worldScale(), static_cast<unsigned long long>(told));
                for (int h = 0; h < 2; ++h)
                    if (t.on[h])
                        tieSet(h, t.last[h] - in, p.object);
                o = o - in, err = err - in;
            }
        t.origin = o, t.err = err, t.have = true;
        g_slide.owed = err;
        {
            // What the slide is sent is not measured from his body or from the view. It is measured on the surface
            // alone: the game holds him by a point of the surface, which moves only when he slides, and that point is
            // sent to where the hands hold - the middle of the two holds, a hand that has let go counting for a
            // second more, fading, so that hand over hand he is not thrown from side to side. So his body's grip is
            // where the player's is, and nothing of his animation comes into it. (Measured from his body it did:
            // hanging at rest his body sways about its hold by a centimetre a frame, run ph1, and once the stick is
            // let go the game lowers him from "over the point" to "hanging from it by the hands", 10 cm in a few
            // frames; a slide that chased those pushed the stick nearly all the time under hands held still, 12.6 m
            // sent in 20 s, runs t5, v6.)
            Slide &sl = g_slide;
            Gp own;
            gpTake(own, p.object + 0x90u + 0xC0u);
            V3 pn, gx, gy, gz, X, Y, Z, sum{};
            double weight = 0.0;
            for (int h = 0; h < 2; ++h)
            {
                t.since[h] = t.on[h] ? 0.0 : t.since[h] + dt;
                const double w = t.on[h] ? 1.0 : t.held[h] ? std::max(0.0, 1.0 - t.since[h]) : 0.0;
                if (t.on[h])
                    t.held[h] = true;
                if (w > 0.0)
                    tieAnchor(h), sum = sum + t.last[h] * w, weight += w;
            }
            sl.steadyHave = false;
            if (rest && weight > 0.0 && gpPlace(own, pn, gx, gy, gz) && rootAxes(p.object, X, Y, Z) && length(sum * (1.0 / weight) - pn) < 2.5)
                sl.steady = sum * (1.0 / weight) - pn, sl.steadyHave = true;
            if (static const bool log = std::getenv("SOTC_VR_TEST_TIE_LOG") != nullptr; log && rootAxes(p.object, X, Y, Z))
            {
                static int lines = 0;
                if (b.frames > 500u && lines < 500 && ++lines)
                    std::fprintf(stderr, "[vr-tielog] %llu mode %04x poly %08x st %.3f %.3f raw %.3f %.3f %.3f seat %.2f %.2f %.2f sent %.3f stick %d hands %d%d\n", static_cast<unsigned long long>(b.frames),
                                 mode & 0xFFFFu, raw32(p.object + 0x90u + 0xC4u), sl.steadyHave ? dot(sl.steady, X) : 9.0, sl.steadyHave ? dot(sl.steady, Z) : 9.0, dot(err, X), dot(err, Y), dot(err, Z),
                                 real(p.object + 0x90u + 0xC8u), real(p.object + 0x90u + 0xCCu), t.onGp[1] ? length(t.local[1]) : -1.0, length(sl.sent), static_cast<int>(sl.pushed), t.on[0], t.on[1]);
            }
        }
        ++t.frames;
        if (rest || edge)
            t.errRest += length(err), ++t.nRest, t.errRestWorst = std::max(t.errRestWorst, length(err));
        else
            t.errSwing += length(err), ++t.nSwing, t.errSwingWorst = std::max(t.errSwingWorst, length(err));
    }
    V3 viewPlace(const Player &p, V3 off, V3 steady, double bobY, bool hands = true)
    {
        const native_vr::Settings &s = native_vr::settings();
        const Body &b = g_body;
        V3 at = p.root + off, hp, f;
        if (b.bobW > 0.0)
            at.y += (bobY - at.y) * b.bobW;
        if (b.steadyW > 0.0 && b.steadyHave)
        {
            const double u = b.steadyW, e = u * u * (3.0 - 2.0 * u);
            at = at + (steady - at) * e;
        }
        if (b.rideW > 0.0 && b.seatHave && horseNow(hp, f))
        {
            // RIDE_LEAN, asked for by a player, 2026-12-24 ("at full run, Agro's head constantly smacks you in the face"): at a walk his
            // head is 0.16 behind the horse's middle, at a full gallop he leans to 0.20 before it, and the horse's neck comes up to
            // 0.40 from there at every stride (run gz1; game units). The view stays where it sits at a walk, only he leans, and it
            // rises by 0.18 with a full lean, as a rider stands in the stirrups: kept back alone it was still in the mane for 6
            // frames of a stride, 0.2 further back as well; 0.15 higher the horse's head stayed under the horizon (runs ln0, lu1, lu2).
            constexpr double kUpright = -0.12, kLean = 0.32, kRise = 0.18;
            const double over = std::max(0.0, b.seat.z - kUpright), kept = 1.0 - s.rideLean;
            const double z = b.seat.z - over * kept, rise = kRise * std::min(1.0, over / kLean) * kept;
            const V3 seat = hp + right(f) * b.seat.x + kUp * (b.seat.y + rise + s.rideUp) + f * (z - s.rideBack);
            const double u = b.rideW, e = u * u * (3.0 - 2.0 * u);
            if (length(seat - at) < 6.0)
                at = at + (seat - at) * e;
        }
        {
            const float pull[3] = {static_cast<float>(g_climb.pull.x), static_cast<float>(g_climb.pull.y), static_cast<float>(g_climb.pull.z)};
            at = at + playToWorld(pull) * (1.0 / native_vr::worldScale()) + (hands ? g_slide.owed + g_skinPush : V3{});
        }
        // The eyes are ahead of his head joint along his body's own front - the way the head leads his body - not along
        // the play space's forward. Until 2026-12-19 it was the play space's: facing the way he started the eyes were
        // 0.13 ahead of his chest, turned a quarter round 0.06 ahead and 0.075 to one side, turned right round on
        // his shoulders' line (run un1): "whenever i turn and the body follows me it'll get offcenter unless im facing
        // the same way i started" (the player, 2026-12-19).
        static const bool old = std::getenv("SOTC_VR_TEST_EYE_OLD") != nullptr;
        const V3 front = b.bodyHave && !old ? turnLeft(b.fwd, b.bodyYaw) : b.fwd;
        return at + kUp * s.eyeUp + front * s.eyeForward;
    }
    // (while the frame is being posed, before its camera: where the play space's origin will be put this frame)
    V3 poseBase(const Player &p, bool hands)
    {
        const V3 off = g_body.first && g_body.have ? nextOff(g_body.off, headRel(p), g_body.stepDt) : g_body.off;
        const V3 steady = g_body.first && g_body.have && g_body.steadyHave ? steadyNext(g_body.steadyPos, g_body.steadyVel, steadyTarget(p, off), g_body.stepDt).pos : g_body.steadyPos;
        const double bobY = g_body.first && g_body.have ? bobNext(g_body.bobY, (p.root + off).y, g_body.stepDt) : g_body.bobY;
        return viewPlace(p, off, steady, bobY, hands);
    }
    // (LEDGE_LOCK: as the view leaves the hands' holds for its place on him on a ledge, the difference glides out in
    // a quarter second, not in one frame)
    V3 g_ledgeGlide, g_lastOrigin;
    bool g_lastTied = false;
    V3 poseOrigin(const Player &p)
    {
        // (hands that hold: the play space hangs from them, wherever his body is this frame)
        if (V3 o; g_tie.have && tieOrigin(o, true))
            return g_lastTied = true, g_lastOrigin = o + g_skinPush;
        return g_lastOrigin = poseBase(p, true) + g_ledgeGlide;
    }
    // ---- his body drawn under the view while the hands hold (CLIMB_BODY) ----
    // While a hand holds, the view hangs from the hands and the game keeps his body where its own climbing has it: in
    // the player's session of 2026-12-19 (build d1b75b9b, 20,100 frames held) the view was 0.61 m from its place on
    // his body on average at rest, 0.84 while he was swung, 1.9 at worst, and only 0.21 of that was along the surface,
    // where the slide can bring him after: "you can see the model far behind me or not even near me". His place is
    // the game's to keep (writing it does nothing while he holds on), so it is his picture that is moved: every bone
    // by one step - his arms' in the pose itself, before they are solved to the controllers (armsToHands), the rest as
    // they are drawn (hideHead), so nothing the game or the mod reads of him changes.
    // The step puts the middle between his shoulders where it is under the eyes on foot: 0.18 below them and 0.14
    // behind, by his own chest's front (measured standing, run un2). Not his head joint on the eyes: as he hangs his
    // head lies back and his chest comes up before it, and the eyes were then inside his tunic (pictures of run wb2).
    // It comes on in a fifth of a second as a hand takes hold and fades after a let-go as the view glides back.
    constexpr double kChestDown = 0.18, kChestBack = 0.137;
    struct Attach
    {
        double w = 0;            // how much of it is on (0 to 1)
        uint64_t out[3] = {0, 0, 0}; // the count of results: models left out whole (face and hair, cloak, things worn)
        double handMin[2] = {9, 9}, handMax[2] = {0, 0}; // each wrist to its hand's first bone, as posed (units): a bone's length, always
        double shMin[2] = {9, 9}, shMax[2] = {0, 0};     // each shoulder joint from the eyes while only his arms are drawn in a climb (m)
        uint64_t shN = 0;
        V3 step;                 // this frame's, in the world (zero: none)
        uint64_t frame = ~0ull;  // the game frame it was worked out for
        bool arms = false;       // the arms' bones carry it in the pose already
        uint64_t frames = 0, told = 0;
        double sum = 0, worst = 0;
    } g_attach;
    V3 attachStep(const Player &p)
    {
        Attach &a = g_attach;
        if (a.frame == g_body.frames)
            return a.step;
        a.frame = g_body.frames, a.step = V3{}, a.arms = false;
        const native_vr::Settings &s = native_vr::settings();
        if (!g_body.first || !g_body.have || !s.climbBody || !s.climbPhysical || s.bodyShow >= 2 || (s.bodyShow == 1 && g_holdsFor > 0.0))
            return a.step; // (off; or only his arms are drawn: they come from under the head, see armsToHands)
        float hp[3], hq[4];
        if (!(a.w > 0.0) || !native_vr::headPose(hp, hq))
            return a.step;
        const V3 sl = bonePos(p.matrices, 14u), sr = bonePos(p.matrices, 22u), across = level(sr - sl);
        const V3 chest = length(across) > 0.5 ? turnLeft(across, kPi * 0.5) : turnLeft(g_body.fwd, g_body.bodyYaw);
        const V3 eye = poseOrigin(p) + playToWorld(hp) * (1.0 / native_vr::worldScale());
        const V3 step = (eye - kUp * kChestDown - chest * kChestBack - (sl + sr) * 0.5) * a.w;
        if (!finite(step) || length(step) < 0.005 || length(step) > 3.0)
            return a.step;
        a.step = step;
        ++a.frames, a.sum += length(step), a.worst = std::max(a.worst, length(step));
        return a.step;
    }
    // (as his body is drawn: the step of this frame's pose, none if he was not posed in it)
    V3 attachDrawn() { return g_attach.frame == g_body.frames ? g_attach.step : V3{}; }
    V3 playOrigin(const Player &p) { return viewPlace(p, g_body.off, g_body.steadyPos, g_body.bobY); }
    V3 playToWorld(const float v[3]) { return right(g_body.fwd) * v[0] + kUp * v[1] - g_body.fwd * v[2]; }
    // A weapon as the game hangs it on a wrist (measured each frame where the game places it): the blade's way and the
    // hilt's place in the wrist bone's own frame. With these his hand is turned so that the blade runs along the
    // controller's handle and the hilt sits at the controller's grip point.
    struct Held
    {
        bool have = false;
        V3 blade{1, 0, 0}, hilt;
        uint64_t seen = 0; // the game frame it was last measured at
    } g_held[2];
    uint32_t g_bowObj = 0; // the bow's object, once known
    uint64_t g_bowSeen = 0, g_bowMoved = 0, g_bowLeft = 0;
    Mat g_bowRel; // the bow in his left wrist's own frame, as the game holds it while it draws
    bool g_bowRelHave = false;
    bool g_bowJustMoved = false; // its place was just rewritten: the game's own routine must make its matrix again
    // What a controller asks of his hand (world): the grip point, the fingers' way, the palm's way out, and the way the
    // handle runs from the little finger to the thumb (a blade's way), tipped by WEAPON_TILT.
    struct Ask
    {
        V3 grip, fingers, palm, handle;
    };
    Ask handAsk(const native_vr::Hand &hd, double side, V3 origin)
    {
        const native_vr::Settings &s = native_vr::settings();
        const Quat q{hd.quat[0], hd.quat[1], hd.quat[2], hd.quat[3]};
        V3 X, Y, Z;
        axesOf(q, X, Y, Z);
        // The grip pose (OpenXR): -z along the handle from the little finger to the thumb, +x through the palm (out
        // of it on the left hand, into it on the right), so the hand itself points along -y; HAND_PITCH tips it.
        const double a = s.handPitchDeg * kPi / 180.0, w = s.weaponTiltDeg * kPi / 180.0;
        const V3 F = Y * -std::cos(a) - Z * std::sin(a), N = X * -side, H = Z * -std::cos(w) - Y * std::sin(w);
        const auto world = [](V3 v)
        {
            const float f[3] = {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
            return unit(playToWorld(f));
        };
        return {origin + playToWorld(hd.pos) * (1.0 / native_vr::worldScale()), world(F), world(N), world(H)};
    }
    V3 g_handleAsk; // (tests) the way the right controller's handle points, in the world, as last asked
    struct StabFind
    {
        PS2Runtime::RecompiledFunction original = nullptr;
        uint64_t struckAt = 0, asked = 0, missed = 0, refused = 0, found = 0, weak = 0;
        uint32_t strikeMissed = 0, strikeRefused = 0, strikeTakes = 0, strikeFound = 0, strikeWeak = 0, strikeAsked = 0; // (of the strike under way, for its line in the log)
    } g_find;
    bool bowDrawn(uint32_t mode); // the game's own draw, by the control mode
    bool bowLine(V3 &aim); // the bow is drawn and the hands are apart: the way from the string hand to the bow hand (world)
    void lineStep(uint32_t matrices); // the arrow's line, from the hands just posed
    double g_arrowSign = 1.0; // (TEST_ARROW_SIGN) which end of the arrow the game calls its front
    // His wrist bone as the controller holds it: its matrix (unit axes; .t the wrist's place). With a sword in the
    // hand the blade lies along the handle; else the fingers point out of the grip.
    Mat wristAsk(const Ask &k, int h)
    {
        const native_vr::Settings &s = native_vr::settings();
        const Held &held = g_held[h];
        if (h == 1)
            g_handleAsk = k.handle;
        if (held.have && h == 1 && (raw32(kSelectWeapon) == 1u || (s.torchWave && raw32(kSelectWeapon) == 9u)) && g_body.frames - held.seen < 30u)
        {
            // two frames, one in the bone, one in the world: the blade and the palm's way out (the bone's -y)
            const V3 e1 = held.blade, pl{0, -1, 0};
            const V3 e2 = unit(pl - e1 * dot(pl, e1)), e3 = cross(e1, e2);
            const V3 E1 = k.handle, E2 = unit(k.palm - E1 * dot(k.palm, E1)), E3 = cross(E1, E2);
            if (length(e2) > 0.5 && length(E2) > 0.5)
            {
                const V3 X = E1 * e1.x + E2 * e2.x + E3 * e3.x, Y = E1 * e1.y + E2 * e2.y + E3 * e3.y, Z = E1 * e1.z + E2 * e2.z + E3 * e3.z;
                return {X, Y, Z, k.grip - (X * held.hilt.x + Y * held.hilt.y + Z * held.hilt.z)};
            }
        }
        // The bow drawn (BOW_POSE): both hands turn to the line from the string hand to the bow hand. The bow hand:
        // the bow's limbs stand along the wrist's x and it looks along the wrist's -z (seen in the eyes' pictures,
        // run bowp-4), so -z goes along the line and x stays as near the controller's handle as it can. The string
        // hand: the arrow the game hangs on it (measured as a blade is) lies along the line, its end at the grip.
        V3 aim;
        if (s.bowPose && bowLine(aim))
        {
            static const bool stringOld = std::getenv("SOTC_VR_TEST_STRING_OLD") != nullptr;
            // (the string hand too, since v0.1.3: in line with its forearm, which runs back along the line; x as near
            // the controller's handle as it can. Before, it kept the controller's own turn unless the game had just hung
            // an arrow on it, which it never measured while drawing. SOTC_VR_TEST_STRING_OLD=1: so again)
            if (h == 0 || !stringOld)
            {
                // (which side is up: along the handle, so the bow's limbs stand as the controller does; and against it for
                // the bow hand, as the bare left hand's x runs, his world being left-handed. Along it for both hands
                // the bow hand was turned over about the line, half a turn from the player's own, until v0.1.3: "bow
                // hand still inverted", a player's video. SOTC_VR_TEST_BOW_FLIP=1: so again)
                static const bool flipOld = std::getenv("SOTC_VR_TEST_BOW_FLIP") != nullptr;
                const V3 z = aim * -1.0, x = unit(k.handle - z * dot(k.handle, z)) * (h == 0 && !flipOld ? -1.0 : 1.0);
                static const bool rollLog = std::getenv("SOTC_VR_TEST_BOWARM") != nullptr;
                if (rollLog && g_body.frames % 30u == 0u)
                {
                    // (the palm's side against the bare hand's: above 0, the hand is not turned over)
                    const V3 zb = k.fingers * -1.0, yb = unit(k.palm * -1.0 - zb * dot(k.palm * -1.0, zb));
                    std::fprintf(stderr, "[vr-bowarm] game frame %llu: %s hand's y against the bare hand's %.2f, x against the bare hand's %.2f\n",
                                 static_cast<unsigned long long>(g_body.frames), h ? "right" : "left", dot(cross(z, x), yb), dot(x, cross(yb, zb)));
                }
                // (the string hand: the arrow does not lie along the wrist's -z but some 16 deg to the palm's side of it.
                // Read off the game's own full draw, where the arrow runs to the bow hand (left wrist from the right one,
                // in the right one's frame: -0.023 -0.170 -0.584). Laid along -z the arrow passed 9 cm under the bow's
                // grip: "the arrow is not resting in the middle of the bow but more below it", a player's video.
                // SOTC_VR_TEST_ARROW=<x>,<y>,<z>,<rest>: another way of the arrow in the wrist's frame, and how far over the bow hand it lies (m))
                static const std::array<float, 4> way = []
                {
                    std::array<float, 4> v{-0.035f, -0.27f, -0.962f, 0.04f};
                    if (const char *e = std::getenv("SOTC_VR_TEST_ARROW"))
                        std::sscanf(e, "%f,%f,%f,%f", &v[0], &v[1], &v[2], &v[3]);
                    return v;
                }();
                const double unitM = 1.0 / native_vr::worldScale();
                if (h == 1 && length(x) > 0.5 && !flipOld)
                {
                    // (to the place over the bow hand where the arrow rests; the shot itself goes along the hands' line)
                    const double sep = std::max(0.2, length(g_arm[0].target - g_arm[1].target));
                    const V3 E1 = unit(aim * sep + x * (way[3] * unitM)), E2 = unit(x - E1 * dot(x, E1)), E3 = cross(E1, E2);
                    const V3 e1 = unit(V3{way[0], way[1], way[2]}), e2 = unit(V3{1, 0, 0} - e1 * e1.x), e3 = cross(e1, e2);
                    const V3 X = E1 * e1.x + E2 * e2.x + E3 * e3.x, Y = E1 * e1.y + E2 * e2.y + E3 * e3.y, Z = E1 * e1.z + E2 * e2.z + E3 * e3.z;
                    return {X, Y, Z, k.grip + Z * (s.wristBack * unitM)};
                }
                if (length(x) > 0.5)
                    return {x, cross(z, x), z, (flipOld ? k.grip - k.fingers * (s.wristBack * unitM) : k.grip + z * (s.wristBack * unitM))};
            }
            else if (held.have && g_body.frames - held.seen < 30u)
            {
                const V3 e1 = held.blade * g_arrowSign, pl{0, -1, 0};
                const V3 e2 = unit(pl - e1 * dot(pl, e1)), e3 = cross(e1, e2);
                const V3 E1 = aim, E2 = unit(k.palm - E1 * dot(k.palm, E1)), E3 = cross(E1, E2);
                if (length(e2) > 0.5 && length(E2) > 0.5)
                {
                    const V3 X = E1 * e1.x + E2 * e2.x + E3 * e3.x, Y = E1 * e1.y + E2 * e2.y + E3 * e3.y, Z = E1 * e1.z + E2 * e2.z + E3 * e3.z;
                    return {X, Y, Z, k.grip - (X * held.hilt.x + Y * held.hilt.y + Z * held.hilt.z)};
                }
            }
        }
        // the bare hand: z against the fingers, y against the palm's way out
        const V3 z = k.fingers * -1.0;
        const V3 y = unit(k.palm * -1.0 - z * dot(k.palm * -1.0, z));
        return {cross(y, z), y, z, k.grip - k.fingers * (s.wristBack / native_vr::worldScale())};
    }

    Mat g_gameHand[2]; // his wrists' matrices as the game posed them this frame, before the controllers' arms
    uint64_t g_strikeUntil = 0; // (the game frame until which a strike just asked for keeps the arms the game's)
    // After the game posed the player's upper body: the arms.
    void armsToHands(uint32_t matrices, uint32_t quats)
    {
        const Player p = player();
        if (!p.ok || p.matrices != matrices || !native_vr::settings().hands)
            return;
        ProfScope prof(5);
        const V3 origin = poseOrigin(p);
        for (int h = 0; h < 2; ++h)
            g_tie.gameWrist[h] = bonePos(matrices, kArm[h].wrist), g_gameHand[h] = loadMat(matrices + kArm[h].wrist * 0x40u);
        g_tie.gameWristAt = g_body.frames;
        // (while the hands hold, the view hangs from them and his body may swing a metre from it: the arms then come
        // from where the player's own shoulders are - under the head - not from his body's)
        static double loose = 0.0;
        // (only with his body not drawn, BODY_SHOW: with it drawn the skin between his chest and an arm that has
        // left it would be pulled out across the view; there the arms stay on his shoulders and reach as far as they can)
        const int show = native_vr::settings().bodyShow;
        // (glued for as long as only his arms are drawn in a climb: through a let-go, a hand-over-hand gap, a reach and
        // the air between two holds, not only while a hand is tied. Until 2026-12-20 a tie was asked for, and the arms
        // went back to his body's shoulders, wherever the game had them, within 5 frames of every let-go.)
        loose = std::clamp(loose + (show != 0 && (g_tie.have || g_holdsFor > 0.0) && !onHim(raw32(p.object + 0x7E0u)) ? 0.2 : -0.2), 0.0, 1.0);
        if (static const bool off = std::getenv("SOTC_VR_TEST_NO_SHOULDERS") != nullptr; off)
            loose = 0.0; // (tests: the arms stay on his body's shoulders)
        float headP[3], headQ[4];
        const bool headOk = loose > 0.0 && native_vr::headPose(headP, headQ);
        // (with his body drawn under the view, CLIMB_BODY: the arms start from his shoulders as they will be drawn)
        const V3 attach = attachStep(p);
        g_attach.arms = length(attach) > 0.0;
        for (int h = 0; h < 2; ++h)
        {
            ArmState &st = g_arm[h];
            st.solved = false;
            const ArmBones &arm = kArm[h];
            const uint32_t as = matrices + arm.shoulder * 0x40u, ae = matrices + arm.elbow * 0x40u, aw = matrices + arm.wrist * 0x40u;
            V3 step = attach;
            if (headOk)
            {
                const double yaw = headYawOf(headQ);
                // (18 cm to the side, 24 cm under the eyes, 10 cm behind them: nearer the eyes his bare upper arm lay
                // across the view as a pale band, pictures of run we)
                const float sh[3] = {headP[0] + static_cast<float>(std::cos(yaw) * 0.18 * arm.side + std::sin(yaw) * 0.10), headP[1] - 0.24f,
                                     headP[2] + static_cast<float>(-std::sin(yaw) * 0.18 * arm.side + std::cos(yaw) * 0.10)};
                step = (origin + playToWorld(sh) * (1.0 / native_vr::worldScale()) - bonePos(matrices, arm.shoulder)) * loose;
                if (!finite(step) || length(step) > 4.0)
                    step = V3{};
            }
            if (!(st.weight > 0.0) || !st.hand.valid)
            {
                // (an arm no controller leads - a hand not tracked, an arm the game has for itself - comes under the
                // head too, whole and as the game posed it. Left on his body while the other hung from the head, the
                // skin between the two shoulders was drawn out across the view, a white wedge a metre long in the
                // arms-only pictures: runs pic4, wa.)
                if (length(step) > 0.0)
                    for (uint32_t k = arm.shoulder; k <= arm.shoulder + 6u; ++k)
                    {
                        float t[3];
                        const uint32_t a = (matrices + k * 0x40u + 0x30u) & 0x1FFFFFCu;
                        std::memcpy(t, g_ram + a, 12);
                        t[0] += static_cast<float>(step.x), t[1] += static_cast<float>(step.y), t[2] += static_cast<float>(step.z);
                        std::memcpy(g_ram + a, t, 12);
                    }
                continue;
            }
            Mat S = loadMat(as), E = loadMat(ae), W = loadMat(aw);
            S.t = S.t + step, E.t = E.t + step, W.t = W.t + step;
            const double l1g = length(E.t - S.t), l2g = length(W.t - E.t);
            if (!(l1g > 0.02) || !(l2g > 0.02) || !finite(S.t) || !finite(W.t))
                continue;
            if (g_quatLayout == 0 && inRam(quats, kBones * 16u))
            {
                // are the pose's quaternions these matrices' rotations, x y z w?
                const Quat q = quatOf(S);
                const uint32_t a = quats + arm.shoulder * 16u;
                // (the game keeps them turned the other way: -x -y -z w of the matrix's. Weapons and other things hung on
                // a bone take their turn from this table, not from the matrix: left as the animation's, the sword in his
                // hand kept the animation's tilt while the hand followed the controller. Checked on a bone the game posed.)
                const uint32_t g = quats + 9u * 16u;
                const Quat r = quatOf(loadMat(matrices + 9u * 0x40u));
                const double d = std::fabs(-r.x * real(g) - r.y * real(g + 4u) - r.z * real(g + 8u) + r.w * real(g + 12u));
                g_quatLayout = d > 0.999 ? 1 : -1;
                std::fprintf(stderr, "[vr-hands] the pose's quaternions %s the matrices' turned back (match %.4f): %s\n", g_quatLayout > 0 ? "are" : "are not", d,
                             g_quatLayout > 0 ? "written with the arms" : "left as they are (things in his hands keep the animation's turn)");
                (void)q, (void)a;
            }
            const Mat asked = wristAsk(handAsk(st.hand, arm.side, origin), h);
            const V3 want = asked.t;
            const V3 goal = W.t + (want - W.t) * st.weight; // (blended in and out)
            // His arm as long as the player's (ARM_SCALE), stretched past that when the hand is still further out
            // (ARM_STRETCH): a wrist that stops short of the controller is worse than an arm a little too long.
            const native_vr::Settings &set = native_vr::settings();
            const double r1 = l1g, r2 = l2g; // (as the game posed them)
            V3 d = goal - S.t;
            const double far = length(d);
            const double grow = 1.0 + (std::clamp(far / (r1 + r2 - 0.001), static_cast<double>(set.armScale), static_cast<double>(set.armScale * set.armStretch)) - 1.0) * st.weight;
            const double l1 = r1 * grow, l2 = r2 * grow;
            // two bones: the elbow's angle from the lengths, its side from a hint (down, outward, a little back)
            const double reach = std::clamp(far, std::fabs(l1 - l2) + 0.001, l1 + l2 - 0.001);
            const V3 dir = far > 1e-6 ? d * (1.0 / far) : unit(W.t - S.t);
            const V3 T = S.t + dir * reach;
            const double cosA = std::clamp((l1 * l1 + reach * reach - l2 * l2) / (2.0 * l1 * reach), -1.0, 1.0), sinA = std::sqrt(1.0 - cosA * cosA);
            V3 hint = kUp * -1.0 + right(g_body.drawnFwd) * (0.6 * arm.side) - g_body.drawnFwd * 0.3;
            // (the bow drawn: the string arm's elbow goes back along the arrow's line and a little out, as an
            // archer's does, not down under the hand. Until v0.1.3 it hung under the hand: at full draw the forearm
            // stood upright and the hand was bent 90 deg forward at the wrist, "his arm inverted" in a player's video)
            V3 bowAim;
            if (h == 1 && bowLine(bowAim))
                hint = bowAim * -1.0 + right(g_body.drawnFwd) * (0.35 * arm.side) - kUp * 0.15;
            V3 perp = hint - dir * dot(hint, dir);
            if (length(perp) < 1e-4)
                perp = (E.t - S.t) - dir * dot(E.t - S.t, dir);
            perp = unit(perp);
            const V3 elbow = S.t + dir * (l1 * cosA) + perp * (l1 * sinA);
            const Arc a1 = arc(unit(E.t - S.t), unit(elbow - S.t));
            const Arc a2 = arc(a1(unit(W.t - E.t)), unit(T - elbow));
            Mat S2 = turned(a1, S), E2 = turned(a2, turned(a1, E)), W2 = turned(a2, turned(a1, W));
            // (a bone runs to its child along its own -z: that axis carries the arm's new length)
            S2.z = S2.z * grow, E2.z = E2.z * grow;
            E2.t = elbow;
            W2.t = T;
            if (finite(asked.x) && length(asked.y) > 0.5)
            {
                // the hand as the controller holds it
                const Quat q = slerp(quatOf(W2), quatOf(asked), st.weight);
                V3 ax, ay, az;
                axesOf(q, ax, ay, az);
                W2 = {ax * length(W.x), ay * length(W.y), az * length(W.z), T};
            }
            {
                // FOREARM_TWIST: a turn of the hand about the forearm (palm up, palm down) is the forearm's own, its two
                // bones crossing. The game's arm has one bone there, and with all of the turn at the wrist joint the
                // skin between was wrung to a thread ("hands and wrists twist into knots", a player's video). So the
                // forearm takes its share, and the upper arm a little of that, about their own lengths: no joint moves.
                const V3 along = unit(E2.z);
                const V3 a = unit(E2.x - along * dot(E2.x, along)), b = cross(along, a), c = W2.x - along * dot(W2.x, along);
                // (counted from where the skin is not wrung: his hands' bones lie 100 deg round from the forearms', the left
                // one way and the right the other. Read off the game's own poses, 88 to 118, and seen in pictures of the
                // left wrist through a whole turn: full at 93 to 141 deg, a thread at -45 to -80)
                const double rest = (h == 0 ? 100.0 : -100.0) * kPi / 180.0;
                const double turn = length(c) > 0.2 * length(W2.x) ? wrapPi(std::atan2(dot(c, b), dot(c, a)) - rest) : st.twist;
                // (half a turn is the same to the left and to the right: past it the arm keeps to the side it came from)
                double full = turn + 2.0 * kPi * std::round((st.twist - turn) / (2.0 * kPi));
                if (std::fabs(full) > 1.25 * kPi)
                    full = turn;
                st.twist = full;
                const auto spin = [&](Mat &m, V3 axis, double by)
                {
                    const double cs = std::cos(by), sn = std::sin(by);
                    m.x = m.x * cs + cross(axis, m.x) * sn, m.y = m.y * cs + cross(axis, m.y) * sn;
                };
                const double share = std::clamp(static_cast<double>(set.forearmTwist), 0.0, 1.0);
                if (std::isfinite(full) && share > 0.0)
                {
                    spin(E2, along, full * share);
                    spin(S2, unit(S2.z), full * share * 0.35);
                }
                else if (!std::isfinite(full))
                    st.twist = 0.0;
                if (static const bool on = std::getenv("SOTC_VR_TEST_TWIST") != nullptr; on && g_body.frames % 10u == 0u)
                {
                    const V3 gz = unit(E.z), ga = unit(E.x - gz * dot(E.x, gz)), gb = cross(gz, ga);
                    std::fprintf(stderr, "[vr-twist] game frame %llu: %s hand turned %.0f deg about the forearm; as the game posed it %.0f (the forearm against the upper arm %.0f)\n",
                                 static_cast<unsigned long long>(g_body.frames), h ? "right" : "left", full * 180.0 / kPi, std::atan2(dot(W.x, gb), dot(W.x, ga)) * 180.0 / kPi,
                                 std::atan2(dot(E.x, cross(unit(S.z), unit(S.x))), dot(E.x, unit(S.x))) * 180.0 / kPi);
                }
            }
            {
                // (the wrist's bend against the forearm: a bone runs to its child along its -z, so the forearm runs
                // along -E2.z and the hand along -W2.z; logged while the bow is drawn, twice a second, with SOTC_VR_TEST_BOWARM=1)
                V3 aimNow;
                static const bool on = std::getenv("SOTC_VR_TEST_BOWARM") != nullptr;
                if (on && bowLine(aimNow) && g_body.frames % 30u == 0u)
                {
                    const V3 fore = unit(T - elbow), hand = unit(W2.z * -1.0);
                    const double bend = std::acos(std::clamp(dot(fore, hand), -1.0, 1.0)) * 180.0 / kPi;
                    std::fprintf(stderr, "[vr-bowarm] game frame %llu: %s wrist bent %.0f deg from the forearm (hand %.2f %.2f %.2f, forearm %.2f %.2f %.2f, aim %.2f %.2f %.2f)\n",
                                 static_cast<unsigned long long>(g_body.frames), h ? "right" : "left", bend, hand.x, hand.y, hand.z, fore.x, fore.y, fore.z, aimNow.x, aimNow.y, aimNow.z);
                }
            }
            Mat Wi;
            if (!invMat(W, Wi))
                continue;
            const Mat carry = mulMat(W2, Wi); // the wrist's move, for the hand's own bones
            storeMat(as, S2);
            storeMat(ae, E2);
            storeMat(aw, W2);
            // (the hand's own bones go with the wrist from where the wrist was taken: moved by the same step first. In
            // build ded030c5 they were carried from the game's place, and each hand lay as far from its wrist as the
            // arm had been moved - his body's step under the view, 0.7 m on average. SOTC_VR_TEST_HAND_OLD=1: so again.)
            static const bool handOld = std::getenv("SOTC_VR_TEST_HAND_OLD") != nullptr;
            for (uint32_t c = arm.wrist + 1u; c <= arm.wrist + 4u; ++c)
            {
                Mat H = loadMat(matrices + c * 0x40u);
                if (!handOld)
                    H.t = H.t + step;
                storeMat(matrices + c * 0x40u, mulMat(carry, H));
            }
            if (g_quatLayout > 0)
            {
                const auto put = [&](uint32_t bone)
                {
                    const Quat q = quatOf(loadMat(matrices + bone * 0x40u));
                    const float f[4] = {static_cast<float>(-q.x), static_cast<float>(-q.y), static_cast<float>(-q.z), static_cast<float>(q.w)};
                    std::memcpy(g_ram + ((quats + bone * 16u) & 0x1FFFFFCu), f, 16);
                };
                put(arm.shoulder), put(arm.elbow);
                for (uint32_t c = arm.wrist; c <= arm.wrist + 4u; ++c)
                    put(c);
            }
            st.target = want;
            st.solved = true;
            st.reached = std::fabs(far - reach) < 0.004;
        }
        lineStep(matrices);
    }

    // Once a game frame, with the frame's camera built: the controllers as they are now, the blend, and how far each
    // wrist the game will draw is from its controller (the count of results: PLAN.md section 9).
    void armsFrame(const Player &p, double dt, V3 origin)
    {
        Body &b = g_body;
        const native_vr::Settings &s = native_vr::settings();
        for (int h = 0; h < 2; ++h)
        {
            ArmState &st = g_arm[h];
            if (st.solved && st.weight >= 0.999 && p.ok)
            {
                // (measured before the controller is read again: the pose just made against the camera just built)
                const V3 want = wristAsk(handAsk(st.hand, kArm[h].side, origin), h).t;
                const double err = length(bonePos(p.matrices, kArm[h].wrist) - want) * native_vr::worldScale();
                ++st.solves;
                if (!st.reached)
                    ++st.short_;
                else
                    st.errSum += err, st.errMax = std::max(st.errMax, err), ++st.errN;
            }
            native_vr::Hand now;
            st.tracked = s.hands && native_vr::hand(h, now);
            if (st.tracked)
                st.hand = now;
            static const bool freeArms = std::getenv("SOTC_VR_TEST_ARMS_FREE") != nullptr; // (tests: the controllers are read, his arms stay the game's)
            // (a hand that has taken hold while he hangs is the game's own hand on the fur or the ledge: it stays where
            // it took hold while the pull moves the view, and the game's climbing has its own arm to work with)
            static const bool pin = !(std::getenv("SOTC_VR_CLIMB_PIN") && std::getenv("SOTC_VR_CLIMB_PIN")[0] == '0'); // (CLIMB_PIN=0: the hand stays on its controller)
            // (CLIMB_PHYSICAL: the view goes with the pull, so a holding hand on its controller stays where it took
            // hold by itself, and no arm of the game's climbing or shaking is in the way)
            const bool pinned = (pin && native_vr::settings().climbHands && !native_vr::settings().climbPhysical && g_climb.hanging && g_climb.grab[h]) ||
                                (p.ok && ledgeLocked(raw32(p.object + 0x7E0u)) && g_climb.grab[h]); // (LEDGE_LOCK: his own hand grips the edge)
            const double goal = st.tracked && b.first && !freeArms && !pinned ? 1.0 : 0.0, step = dt / (pinned ? 0.12 : 0.25);
            st.weight = std::clamp(st.weight + std::clamp(goal - st.weight, -step, step), 0.0, 1.0);
            // (the stab: with the sword arm on its controller the game ends the strike in a frame or two and nothing
            // lands - runs hs2 E and G: 2 hits of 8, against 14 of 14 with the arms its own; freed for the strike's 9
            // frames alone, 1 of 9; freed from the moment the sword is back, 17 of 17 (runs hs4). So while the sword
            // is back and while it strikes, the sword arm is the game's: its own raised arm, then its own strike.)
            static const int stabArm = std::getenv("SOTC_VR_STAB_ARM") ? std::atoi(std::getenv("SOTC_VR_STAB_ARM")) : 2; // 0: neither arm, 1: the right, 2: both
            // (Both arms while he clings, 2026-12-24. On level fur, with the holding arm on its controller, the game cuts the strike
            // short: 4 frames, 14 of 14; with both arms its own 7 to 10, 20 of 21 (runs fw, fx). On standing fur it makes no
            // difference that was shown: the holding arm is the game's there already. Crouched the left hand holds nothing: the right only.)
            static const bool stabBack = std::getenv("SOTC_VR_STAB_ARM_BACK") ? std::atoi(std::getenv("SOTC_VR_STAB_ARM_BACK")) != 0 : true; // (also while the sword is back)
            const uint32_t modeNow = p.ok ? raw32(p.object + 0x7E0u) : 0u;
            if (p.ok && (modeNow == 0x018D9F10u || modeNow == 0x018D9DC0u || (native_vr::settings().stabFlat && modeNow == 0x018D9E08u) ||
                         (stabBack && (modeNow == 0x018D9EF8u || modeNow == 0x018D9DA8u || (native_vr::settings().stabFlat && modeNow == 0x018D9DF0u))) || g_body.frames < g_strikeUntil) && (h == 1 ? stabArm >= 1 : stabArm == 2 && !kneelMode(modeNow)))
                st.weight = 0.0;
        }
    }

    // ---- holsters: the weapon a squeeze asked for ----
    // The game's weapon word: 1 the sword, 4 the bow, 8 the bare hand; D-pad right goes 1 -> 4 -> 8 -> 1, left the
    // other way (read from the running game: the icon beside the health bar against the word). The change is made
    // with the game's own D-pad presses, one at a time, until the word shows the weapon asked for.
    struct Weapons
    {
        uint32_t want = 0;     // 0: nothing asked
        int tries = 0;
        double wait = 0;       // seconds until the next press
        uint32_t before = 0;
        uint64_t asked = 0, done = 0, failed = 0;
        uint64_t drawnAt = 0;  // the game clock's tick of the last squeeze at a holster
    } g_weapons;
    int weaponIndex(uint32_t word) { return word == 1u ? 0 : word == 4u ? 1 : word == 8u ? 2 : -1; }
    const char *weaponName(uint32_t word) { return word == 1u ? "sword" : word == 4u ? "bow" : word == 8u ? "bare hand" : "?"; }
    void weaponsFrame(double dt, bool first)
    {
        Weapons &w = g_weapons;
        const int grab = native_vr::takeHolsterGrab();
        const uint32_t now = raw32(kSelectWeapon);
        {
            // tests: SOTC_VR_TEST_WEAPON=<word>@<game clock tick>[,<word>@<tick>...] asks for a weapon as a holster does
            static const char *list = std::getenv("SOTC_VR_TEST_WEAPON");
            if (list && *list && first)
            {
                char *end = nullptr;
                const unsigned long word = std::strtoul(list, &end, 10);
                const unsigned long long at = *end == '@' ? std::strtoull(end + 1, &end, 10) : 0ull;
                if (ps2_stats::vblanks.load(std::memory_order_relaxed) >= at)
                {
                    list = *end == ',' ? end + 1 : "";
                    w.want = static_cast<uint32_t>(word), w.tries = 0, w.wait = 0, w.before = now, ++w.asked;
                    std::fprintf(stderr, "[vr-test] the %s asked for\n", weaponName(w.want));
                }
            }
        }
        if (grab && first)
        {
            const uint32_t holstered = (grab & 15) == 2 ? 1u : 4u; // behind a shoulder: the sword; the left hip: the bow
            w.want = now == holstered ? 8u : holstered;             // the same place again puts it away
            w.tries = 0, w.wait = 0, w.before = now;
            ++w.asked;
            w.drawnAt = ps2_stats::vblanks.load(std::memory_order_relaxed);
            std::fprintf(stderr, "[vr-hands] holster: %s hand at the %s, the %s is out: asking for the %s\n", (grab >> 4) ? "right" : "left",
                         (grab & 15) == 1 ? "left hip" : "back", weaponName(now), weaponName(w.want));
        }
        if (!w.want)
            return;
        if (now == w.want)
        {
            ++w.done;
            std::fprintf(stderr, "[vr-hands] holster: the %s is out after %d press%s (asked %llu times, done %llu, given up %llu)\n", weaponName(now), w.tries,
                         w.tries == 1 ? "" : "es", static_cast<unsigned long long>(w.asked), static_cast<unsigned long long>(w.done),
                         static_cast<unsigned long long>(w.failed));
            w.want = 0;
            return;
        }
        w.wait -= dt;
        if (w.wait > 0)
            return;
        // (the burning stick, 9, comes after the bare hand and before the sword: one press on from it is the sword, and he drops it)
        const int from = now == 9u ? 2 : weaponIndex(now), to = weaponIndex(w.want);
        if (from < 0 || to < 0 || w.tries >= 8 || !first) // (the game lets some presses pass unanswered: 4 were needed once)
        {
            ++w.failed;
            std::fprintf(stderr, "[vr-hands] holster: gave up on the %s after %d presses (the game's weapon word is %u)\n", weaponName(w.want), w.tries, now);
            w.want = 0;
            return;
        }
        native_vr::pressButtons(now == 9u || (to - from + 3) % 3 == 1 ? native_vr::kRight : native_vr::kLeft, 0.10);
        ++w.tries;
        w.wait = 0.40;
    }

    // ---- the sword by motion (milestone 4) ----
    // With the sword out, in first person, the right hand's own moves are the game's buttons:
    //   a swing   the blade's middle faster than SWING_SPEED, not on its way back over the shoulder: Square, once.
    //   a raise   the hand held up over the eyes, at rest, no grip squeezed: Circle held while it stays up (the
    //             game raises the sword). The light is aimed as in the game, by the stick (see sightHook).
    //   a stab    while the left grip holds on: the hand raised 25 cm is Square (the game draws back to charge),
    //             the hand brought down 30 cm from its top is Square again (the stab).
    // Every move that was fast enough and still refused is counted with its reason, and the game's own starts of an
    // attack, a charge and a raise are counted beside what was asked: the user minds moves that fire by accident.
    // The thresholds are after Disonomouss/RDRVR (MIT: hand speed over 60 ms, a lockout, re-armed when slow) and
    // dariulone/cyberpunk-vr-port (MIT: 3 m/s at the blade, re-armed under 1 m/s, mute after a draw); no code is copied.
    constexpr uint32_t kSightDoit = 0x013A9508u;      // doit_nico_sight_on(sight, stick x, stick y): the aim of a raised sword or a drawn bow
    constexpr uint32_t kSightSword = 0x01465880u;     // the sword's aim settings (sight + 8)
    constexpr uint32_t kScrWeaponSword = 0x013B6858u; // the game's script starts a sword attack
    constexpr uint32_t kScrAccumulate = 0x013B6260u;  // ... begins the charge of a stab
    constexpr uint32_t kBeginHoist = 0x013B4F28u;     // ... raises the sword
    // Buttons the hands hold down on the game's pad: the raised sword's Circle, the drawn bow's Square.
    uint32_t g_holdSword = 0, g_holdBow = 0, g_holdAction = 0, g_holdClimb = 0, g_holdTest = 0;
    void applyHold() { native_vr::holdButtons(g_holdSword | g_holdBow | g_holdAction | g_holdClimb | g_holdTest); }
    bool g_takenStab = false; // the right trigger means the stab now (not the game's R2)
    void applyTaken();
    struct Sword
    {
        struct Sample
        {
            double t;
            V3 tip, hand; // from the head, play space, metres
        } ring[12];
        int count = 0;
        bool armed = true, raised = false, aimOn = false;
        bool moving = false, fired = false; // a fast move of the blade is under way; it has counted as a swing
        int why = -1, whyFrames[5] = {};
        double undoUntil = 0; // a raise of the gesture's own was given up: until then a sword seen back is lowered again
        double upAt = 0; // when the hand went up for the stab now wanted
        double moveBegan = 0, topSpeed = 0, topHandSpeed = 0;
        V3 topHand;
        uint64_t afterWindUp = 0;
        double slowFor = 0, lockUntil = 0, raiseRest = 0, raiseOff = 0, raiseEnded = -10;
        int stab = 0; // 0 the hand is down, 1 it is up (the sword wanted back)
        double low = 0, peak = 0, stabAt = 0, backAt = 0;
        // (STAB_FORWARD: the hand's place in the play space along the way he looked, level, as the trigger was squeezed)
        bool fwdOn = false, fwdNear = false, fwdOnly = false, fwdArmed = false; // squeezed; the hand lay by the body then; the raise began by a pull back; a thrust forward counts
        V3 fwdFrom, fwdWay{0, 0, -1}, fwdRear;
        bool easyFresh = true; // STAB_EASY: the trigger has been up since the last raise
        double easyFor = 0, easyLow = 0, easyFrom = 0; // (easyFrom: the hand's height as the raise began) and how long it has been squeezed without the grip (s), and the hand's lowest since
        double fwdFront = 0, fwdBack = 0;
        uint64_t thrusts = 0;
        bool hasty = false; // the hand was raised while a stab was owed: a stab for certain, not a reach
        bool wasBack = false;
        int tick = -1;
        uint64_t asks = 0, empty = 0, quick = 0, reaches = 0;
        bool reachTold = false;
        int backFrames = 0;
        double quickUntil = 0;
        V3 aim{0, 0, 1}; // the blade's way in the world
        V3 stepFrom, stepFwd{0, 0, 1};
        int stepFrames = 0;
        double facedBy = 0;
        uint64_t facedAt = 0, faced = 0;
        int facedCopies = 0;
        uint64_t swings = 0, refused[6] = {}, raises = 0, charges = 0, stabs = 0, aimed = 0;
        uint64_t gameAttacks = 0, gameCharges = 0, gameHoists = 0, told = 0;
        PS2Runtime::RecompiledFunction sightOriginal = nullptr, attackOriginal = nullptr, chargeOriginal = nullptr, hoistOriginal = nullptr;
    } g_sword;
    // ---- the bow by hand (milestone 5) ----
    // With the bow out, in first person: the right hand brought to the bow hand (within BOW_NOCK) and its trigger (or
    // grip) squeezed takes the string: Square held, the game draws. Letting go is Square let go: the game shoots.
    // The arrow's way is the line from the string hand to the bow hand, written into the game's own launch
    // (SCRSetupArrow1ByPlayer2: a2 the way, a3 the place), and the game's aim (the routine the stick steers) is led to
    // the same line through its own stick inputs, so his body turns to the shot as in the game.
    constexpr uint32_t kSightBow = 0x014658B0u;   // the bow's aim settings (sight + 8)
    constexpr uint32_t kArrowSetup = 0x0136CDE0u; // SCRSetupArrow1ByPlayer2(player, kind, way, place)
    constexpr uint32_t kArrowStart = 0x013B6290u; // SCRArrowStart: the game begins to draw the bow
    struct Bow
    {
        bool drawing = false, trigWas = false, gripWas = false, near = false, aimHave = false;
        bool lineOn = false; // drawn and the hands 16 cm or more apart: both hands are turned to their line
        int by = 0; // 1 the trigger, 2 the grip
        V3 aim{0, 0, 1}, from; // the arrow's way and the bow hand's place (world)
        double pull = 0, began = 0;
        uint64_t releasedAt = 0;
        uint32_t heldFrames = 0; // game frames the string has been held with the game not in a drawn state
        uint64_t again = 0;      // Square pressed again because the game had not begun its draw
        uint64_t nocksFar = 0; // strings taken by the trigger with the string hand away from the bow hand
        uint64_t nocks = 0, shots = 0, refusedFar = 0, refusedDrawn = 0, refusedLow = 0, gameDraws = 0, gameArrows = 0, steered = 0, told = 0, aimed = 0;
        double offSum = 0, offMax = 0;
        uint64_t offN = 0;
        PS2Runtime::RecompiledFunction arrowOriginal = nullptr, startOriginal = nullptr;
    } g_bow;
    double wallSeconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
    // ---- the arrow on the bow (BOW_ARROW) ----
    // The game hangs the arrow on the string hand as its own animation needs it, and the string's two halves on the
    // bow's tips, bent to where that animation's hand would be. With the player's hands anywhere else the arrow passed
    // beside or under the bow and the string ran to nowhere: "arrow hangs off bow", a player's video, 2026-12-22. So
    // while the string is held one line is made from the hands as they are drawn: from the string hand's fingers over
    // the bow hand; with the hands close together, where such a line has no steady way, the way the bow looks. The
    // arrow is laid on it, the string is drawn to its end, the shot leaves along it and the mark is where it ends.
    struct ArrowLine
    {
        V3 rest, way{0, 0, 1}, nock; // where it lies on the bow, its way, its end on the string (world)
        double side = 0;             // how far the string hand's fingers are from its end (the game's units)
        uint64_t frame = 0;
        bool have = false;
    } g_line;
    ArrowLine g_shot; // the line at the moment the string was let go
    bool lineNow() { return g_line.have && g_body.frames - g_line.frame <= 2u && native_vr::settings().bowArrow; }
    struct Pieces
    {
        uint32_t arrow = 0; // the arrow in the hand, while it is (its model)
        uint64_t arrowAt = 0, arrows = 0, strings = 0, second = 0, lines = 0;
    } g_pieces;
    void lineStep(uint32_t matrices)
    {
        const Bow &w = g_bow;
        if (!w.drawing)
            return void(g_line.have = false);
        // (tests: SOTC_VR_TEST_REST=<up>,<side>: where the arrow lies on the bow hand, from the middle of the grip)
        static const std::array<float, 2> at = []
        {
            std::array<float, 2> v{0.045f, 0.012f};
            if (const char *e = std::getenv("SOTC_VR_TEST_REST"))
                std::sscanf(e, "%f,%f", &v[0], &v[1]);
            return v;
        }();
        const Mat L = loadMat(matrices + 16u * 0x40u), R = loadMat(matrices + 24u * 0x40u);
        const V3 lx = unit(L.x), ly = unit(L.y), lz = unit(L.z);
        // (the bow's grip lies 6 cm ahead of the wrist; its limbs stand along the wrist's x, the thumb's end at -x)
        const V3 rest = L.t - lz * 0.06 - lx * at[0] + ly * at[1];
        const V3 fingers = R.t - unit(R.x) * 0.009 - unit(R.y) * 0.011 - unit(R.z) * 0.080;
        const V3 v = rest - fingers, looks = lz * -1.0;
        const double far = length(v), u = std::clamp((far - 0.08) / 0.14, 0.0, 1.0), share = dot(v, looks) > 0.0 ? u * u * (3.0 - 2.0 * u) : 0.0;
        V3 way = far > 1e-6 ? looks * (1.0 - share) + v * (share / far) : looks;
        way = length(way) > 0.2 ? unit(way) : looks;
        const V3 nock = rest - way * std::max(0.10, dot(v, way));
        if (!finite(rest) || !finite(way) || !finite(nock))
            return void(g_line.have = false);
        g_line = {rest, way, nock, length(nock - fingers), g_body.frames, true};
        ++g_pieces.lines;
    }
    // The pieces the game draws them from, told by the names in their data: 1 an arrow, 2 a half of the string.
    int bowPiece(uint32_t model)
    {
        const uint32_t head = raw32(model), data = inRam(head, 40u) ? raw32(head + 32u) : 0u;
        if (!inRam(data, 0x180u))
            return 0;
        const char *name = reinterpret_cast<const char *>(g_ram + ((data + 0x80u) & 0x1FFFFFFu));
        return std::memcmp(name, "arrow\0arrow", 12) == 0 ? 1 : std::memcmp(name, "bow_ref01\0bow_line", 18) == 0 ? 2 : 0;
    }
    constexpr double kStringLong = 0.524; // a half of the string, from the bow's tip (its origin) along its -z
    void layPiece(int piece, uint32_t model, uint32_t matrix, const Player &p)
    {
        if (!lineNow())
            return;
        Mat M = loadMat(matrix);
        const double lx = length(M.x), ly = length(M.y);
        static const bool each = std::getenv("SOTC_VR_TEST_MARK") != nullptr;
        if (each && g_body.frames % 30u == 0u)
            std::fprintf(stderr, "[vr-piece] game frame %llu: %s %08x: %.3f from the arrow's rest, %.3f from its end, %.3f from the string wrist; its axes %.3f %.3f %.3f long; its far end %.3f from the arrow's end\n",
                         static_cast<unsigned long long>(g_body.frames), piece == 1 ? "arrow" : "string", model, length(M.t - g_line.rest), length(M.t - g_line.nock), length(M.t - bonePos(p.matrices, 24u)), lx, ly, length(M.z),
                         length(M.t - M.z * kStringLong - g_line.nock));
        if (!finite(M.t) || !(lx > 0.1) || !(ly > 0.1))
            return;
        const double hand = dot(cross(M.x, M.y), M.z) >= 0.0 ? 1.0 : -1.0;
        V3 z, keep = M.y;
        if (piece == 1)
        {
            // (the one in the hand, not one in the quiver or in flight; once laid it is known by its model)
            if (!(model == g_pieces.arrow && g_body.frames - g_pieces.arrowAt <= 2u) && length(M.t - bonePos(p.matrices, 24u)) > 0.16)
                return;
            if (g_pieces.arrowAt == g_body.frames && model != g_pieces.arrow)
                return void(++g_pieces.second); // (never two)
            g_pieces.arrow = model, g_pieces.arrowAt = g_body.frames, ++g_pieces.arrows;
            z = g_line.way * (-length(M.z)), M.t = g_line.nock;
        }
        else
        {
            if (length(M.t - g_line.rest) > 1.2)
                return;
            z = (M.t - g_line.nock) * (1.0 / kStringLong), ++g_pieces.strings;
        }
        const V3 zu = unit(z);
        V3 y = keep - zu * dot(keep, zu);
        if (length(y) < 0.05 * ly)
            y = M.x - zu * dot(M.x, zu);
        y = unit(y);
        const double thin = piece == 2 && lx > 0.75 ? 0.5 : 1.0; // (made to be seen from behind his back; a hand's breadth from the eye it was a white bar)
        M.y = y * (ly * thin), M.x = cross(y, zu) * (hand * lx * thin), M.z = z;
        storeMat(matrix, M);
        if (each && piece == 2) // (tests: marks 0-1 one half's ends, 2-3 the other's, 4 the arrow's rest, for the eye dumps' log)
        {
            static float marks[5][3];
            static uint32_t first = 0;
            if (first == 0u)
                first = model;
            const V3 o = playOrigin(p), pts[3] = {M.t, M.t - M.z * kStringLong, g_line.rest};
            for (int i = 0; i < 3; ++i)
            {
                const V3 q = (pts[i] - o) * native_vr::worldScale();
                float *m = marks[i == 2 ? 4 : (model == first ? 0 : 2) + i];
                m[0] = static_cast<float>(dot(q, right(g_body.fwd))), m[1] = static_cast<float>(dot(q, kUp)), m[2] = static_cast<float>(-dot(q, g_body.fwd));
            }
            native_vr::setDebugMarks(&marks[0][0], 5);
        }
    }
    void bowProbe(const char *when);
    void swordRest()
    {
        Sword &w = g_sword;
        g_holdSword = 0u;
        applyHold();
        w.raised = w.aimOn = false;
        w.count = 0, w.stab = 0, w.raiseRest = w.raiseOff = 0;
        w.moving = w.fired = false;
    }
    // A swing is the game's own attack, and that steps and strikes the way he himself faces, which on a stick walked
    // sideways or backward is not the way his drawn body faces. So at a swing his own turn is set to the drawn
    // body's (about the vertical, the same turn the pose is given), and the pose's own turn falls to nothing.
    void faceBody()
    {
        Body &b = g_body;
        const uint32_t object = raw32(kPlayerPointer), own = inRam(object, 0xA00u) ? raw32(object + kPlayerRootQuat) : 0u;
        // (only where his body is turned at all: on foot, in a control mode seen there. Riding, climbing and every
        // mode not yet seen keep the game's own facing untouched.)
        if (!inRam(own, 16u) || !b.bodyHave || !native_vr::settings().bodyFollow || b.bodyBlend < 1.0)
            return;
        const Quat g{-real(own), -real(own + 4u), -real(own + 8u), real(own + 12u)};
        V3 ax, ay, az;
        axesOf(g, ax, ay, az);
        const V3 facing = level(az);
        if (length(facing) < 0.5)
            return;
        const double delta = leftOf(facing, turnLeft(b.fwd, b.bodyYaw));
        if (std::fabs(delta) < 10.0 * kPi / 180.0)
            return;
        const double th = delta * b.hand, s = std::sin(th * 0.5), c = std::cos(th * 0.5);
        const float f[4] = {static_cast<float>(-(c * g.x + s * g.z)), static_cast<float>(-(c * g.y + s * g.w)), static_cast<float>(-(c * g.z - s * g.x)),
                            static_cast<float>(c * g.w - s * g.y)};
        // The game keeps his turn in several places (found by a search of its memory at a swing: object + 0xE0, 0xF0,
        // 0x500 and 0x510 hold the same four numbers, and with only the first set the game put the old turn back the
        // next frame). Those that hold the same turn as his own are set together.
        uint8_t was[16];
        std::memcpy(was, g_ram + (own & 0x1FFFFFCu), 16);
        int also = 0;
        for (const uint32_t off : {0xF0u, 0x500u, 0x510u})
            if (std::memcmp(g_ram + ((object + off) & 0x1FFFFFCu), was, 16) == 0)
                std::memcpy(g_ram + ((object + off) & 0x1FFFFFCu), f, 16), ++also;
        if (g_probe)
            for (uint32_t at = 0x00100000u, found = 0; at + 16u <= PS2_RAM_SIZE && found < 40u; at += 4u)
                if (std::memcmp(g_ram + at, was, 16) == 0 && at != (own & 0x1FFFFFCu) && ++found)
                    std::fprintf(stderr, "[vr-sword] probe: his turn is also at %08x (object + %x), left as it is\n", at, at - (object & 0x1FFFFFCu));
        std::memcpy(g_ram + (own & 0x1FFFFFCu), f, 16);
        g_sword.facedCopies = also;
        g_sword.facedBy = delta, g_sword.facedAt = b.frames, ++g_sword.faced;
    }
    bool holdMode(uint32_t mode);
    // (the head's turn in the play space, left positive: its forward is (-sin, 0, -cos))
    double headYawOf(const float q[4])
    {
        V3 X, Y, Z;
        axesOf(Quat{q[0], q[1], q[2], q[3]}, X, Y, Z);
        return std::atan2(Z.x, Z.z);
    }
    // The game's stick for a way in the world, as a controller's: to the right of the head, and forward where the head
    // looks (the pad's own first-person turn takes it to the game camera from there). The game reads its stick by its
    // camera, flat on the ground, and on a surface he holds takes "toward the surface" for up: so there a way's rise
    // is sent as the way into the surface. (Until 2026-12-20 the rise was sent as "forward for the head": right with
    // the head square to the wall, wrong by as much as the head was turned along it. SOTC_VR_TEST_STICK_UP_OLD=1: so again.)
    bool wayToStick(V3 way, bool surface, V3 Y, double yaw, float &x, float &f)
    {
        static const bool upOld = std::getenv("SOTC_VR_TEST_STICK_UP_OLD") != nullptr;
        const Body &b = g_body;
        if (const V3 in = level(Y * -1.0); surface && !upOld && length(in) > 0.5)
            way = V3{way.x, 0, way.z} + in * way.y;
        const double px = dot(way, right(b.fwd)), py = way.y, pz = -dot(way, b.fwd);
        const double cy = std::cos(yaw), sy = std::sin(yaw);
        const double sx = px * cy - pz * sy, sf = -px * sy - pz * cy + py, size = std::hypot(sx, sf);
        if (!(size > 1e-4))
            return false;
        x = static_cast<float>(sx / size), f = static_cast<float>(sf / size);
        return true;
    }
    // STICK_BODY: holding on - fur, a wall, a ledge's edge - the game reads its stick by the surface he holds and not by
    // its camera: forward is up him, back is off the surface, the sides are his. Measured 2026-12-22 with the camera at
    // several places: hanging from the edge (runs sa*, sb*) forward pulls him over, the sides hop along it and he is
    // on it again, back leaps him off it; on the grass wall (ga*, gc*) forward leaps him up it, back off it. Until
    // then the mod turned these sticks by the camera and the head: a look away from a ledge, with the camera along it,
    // reached the game as a hop along it (a player's clip at the third colossus: four tries, back on the ledge each time).
    // The leap's own first frames (9a48, gathered from an edge) are not of the holding modes: they go on with it.
    bool g_stickBody = false;
    void stickBodyStep(const Player &p, double dt)
    {
        static double since = 9.0;
        const uint32_t mode = p.ok ? raw32(p.object + 0x7E0u) : 0u;
        const bool on = p.ok && g_body.first && holdMode(mode) && !swimMode(mode);
        since = on ? 0.0 : since + dt;
        g_stickBody = native_vr::settings().stickBody && (on || (p.ok && g_body.first && mode == 0x018D9A48u && since < 1.5));
        native_vr::setStickBody(g_stickBody);
    }
    // A way in the world as that stick: over the surface by his own axes (X his right, Z up him).
    bool wayToBodyStick(V3 way, V3 X, V3 Z, float &x, float &f)
    {
        const double sx = dot(way, X), sf = dot(way, Z), size = std::hypot(sx, sf);
        if (!(size > 1e-4))
            return false;
        x = static_cast<float>(sx / size), f = static_cast<float>(sf / size);
        return true;
    }
    // JUMP_GAZE: "make me jump where the headset's looking so any ledge i'm looking at, not the joystick" (the player,
    // 2026-12-20). What the game does with Triangle, measured (runs lg-jump*, fur-jump*): hanging from a ledge's edge
    // it pulls him over, whatever the stick; holding fur it leaps him 0.86 units up with the stick toward the surface,
    // a short hop with it sideways, and off the surface with it away. So while Triangle is down the stick is: holding
    // on, up - or to the side he looks, when he looks more than 30 degrees along the surface (45 on an edge) - and off
    // the surface when he looks away from it; hanging from an edge, none while he looks toward the wall (the game
    // pulls him over then); standing or walking, ahead where he looks, or none when he looks more than 45 degrees up
    // or down (a jump straight up). It sets the jump's way, not how far the game lets him jump.
    double g_overUp = 0;    // s left of "the hands were pushed down on an edge": that jump pulls him over, wherever he looks
    bool g_overWant = false; // a jump was pressed that is to pull him over an edge: the stick rests while he does
    void jumpAim(const Player &p, double dt)
    {
        const native_vr::Settings &s = native_vr::settings();
        Body &b = g_body;
        g_overUp = std::max(0.0, g_overUp - dt);
        float hp[3], hq[4];
        if (!s.jumpGaze || !p.ok || !b.first || b.rideW > 0.0 || b.rideWas || !native_vr::headPose(hp, hq))
            return native_vr::jumpStick(false, 0, 0);
        // The aim is taken while Triangle is up and kept from the press to half a second after it: the game's axes
        // for the surface are others once he gathers himself for the jump (run gz-up: 10 degrees became -71).
        struct Aim
        {
            float x = 0, f = 0, lead = 0;
            bool have = false, over = false;
            const char *what = "";
            double up = 0, surfLeft = 999.0, headLeft = 0, faceLeft = 999.0;
            uint32_t mode = 0;
        };
        static Aim a;
        static double kept = 0;
        const bool down = native_vr::jumpDown();
        kept = down ? 0.5 : std::max(0.0, kept - dt);
        if (kept <= 0.0)
        {
            V3 hx, hy, hz, X, Y, Z;
            axesOf(Quat{hq[0], hq[1], hq[2], hq[3]}, hx, hy, hz);
            const float fwd[3] = {static_cast<float>(-hz.x), static_cast<float>(-hz.y), static_cast<float>(-hz.z)};
            const V3 g = unit(playToWorld(fwd));
            a = Aim{};
            a.mode = raw32(p.object + 0x7E0u);
            a.have = true, a.what = "nowhere: straight up", a.up = std::asin(std::clamp(g.y, -1.0, 1.0)) * 180.0 / kPi;
            a.headLeft = headYawOf(hq) * 180.0 / kPi;
            if (static const bool dbg = std::getenv("SOTC_VR_TEST_JUMP_LOG") != nullptr; dbg && b.frames % 30u == 0u && rootAxes(p.object, X, Y, Z))
                std::fprintf(stderr, "[vr-jumpdbg] %llu mode %04x: compass (atan2 x z, deg) of the play space's forward %.0f, the gaze %.0f, his root's X %.0f Y %.0f Z %.0f; Y's rise %.2f, the camera's forward %.0f; his root %.2f %.2f %.2f\n",
                             static_cast<unsigned long long>(b.frames), a.mode & 0xFFFFu, std::atan2(b.fwd.x, b.fwd.z) * 180.0 / kPi, std::atan2(g.x, g.z) * 180.0 / kPi, std::atan2(X.x, X.z) * 180.0 / kPi,
                             std::atan2(Y.x, Y.z) * 180.0 / kPi, std::atan2(Z.x, Z.z) * 180.0 / kPi, Y.y, std::atan2(b.camF.x, b.camF.z) * 180.0 / kPi, p.root.x, p.root.y, p.root.z);
            const bool heldAxes = holdMode(a.mode) && !swimMode(a.mode) && rootAxes(p.object, X, Y, Z);
            if (heldAxes && g_stickBody)
            {
                // (by the surface he holds: away from it and to its sides by the head's look laid flat, or on a surface
                // that lies nearly flat by his own right side only; all else is up him)
                const V3 out = level(Y), along = length(out) > 0.5 && std::fabs(Y.y) < 0.95 ? V3{-out.z, 0, out.x} : level(X);
                const bool edge = a.mode >= 0x018D9F88u, wall = length(out) > 0.5 && std::fabs(Y.y) < 0.95;
                const double side = dot(g, along), off = wall ? dot(g, out) : 0.0;
                if (wall && length(level(g)) > 0.5)
                    a.surfLeft = leftOf(level(g), out * -1.0) * 180.0 / kPi;
                a.have = true, a.x = 0.0f, a.f = 1.0f, a.what = "up him";
                if (edge && g_overUp > 0.0)
                    a.over = true, a.f = 0.0f, a.what = "nowhere, he pulls over the edge (the hands pushed down on it)";
                // (from an edge any look past the wall's own line is away: 107 degrees from the wall)
                else if (off > (edge ? 0.30 : 0.5))
                    a.f = -1.0f, a.what = "off the surface";
                else if (std::fabs(side) > 0.92)
                    a.x = dot(along, X) * side > 0.0 ? 1.0f : -1.0f, a.f = 0.0f, a.what = "to the side he looks";
                else if (edge)
                    a.over = true, a.f = 0.0f, a.what = "nowhere, he pulls over the edge (he looks toward the wall)";
            }
            else if (heldAxes && length(level(Y)) > 0.5)
            {
                const V3 out = level(Y), along = V3{-out.z, 0, out.x};
                const double side = dot(g, along);
                if (length(level(g)) > 0.5)
                    a.surfLeft = leftOf(level(g), out * -1.0) * 180.0 / kPi;
                // Hanging from an edge (the modes from 9f88 up) the game pulls him over for Triangle with the stick at
                // rest, and makes a leap of it with the stick pushed. Measured on the one test ledge, which has a top:
                // at rest, on top 55 frames later (runs over4, over7*, lb-atedge); the stick held through it into the
                // wall or away from it, a hop and back on the edge 9 frames in (over5_*, lb-upwall); held along the
                // wall one way, a leap off (over5_0.26,-0.97), the other way for 20 frames, on top all the same
                // (lb-side). So there: looking toward the wall - at the edge, over it, up it - the stick rests and he
                // pulls over, the player's own stick too (pushed into the wall it bounced him back onto the edge, runs
                // own-0,1 and own-0.97,0.26 on ec11920b). A ledge with no top above it is not in any save state: what
                // B does there is untried.
                const bool edge = a.mode >= 0x018D9F88u;
                V3 way = kUp;
                a.what = "up";
                if (edge && g_overUp > 0.0)
                    a.over = true, a.what = "nowhere, he pulls over the edge (the hands pushed down on it)";
                else if (dot(g, out) > 0.5)
                    way = out, a.what = "off the surface";
                // (sideways only when the look is well along the surface: on an edge more than 67 degrees along it - in
                // play on 2026-12-20 six presses looking 57-63 degrees along a colossus's ledge all hopped sideways, while
                // the player wanted up; on fur more than 30 degrees along it and more along it than up - a look 48
                // degrees up and 90 along made a side hop of what was a look up the fur)
                else if (std::fabs(side) > (edge ? 0.92 : std::max(0.5, g.y)))
                    way = unit(along * side + kUp * std::max(0.0, g.y)), a.what = "to the side he looks";
                else if (edge)
                    a.over = true, a.what = "nowhere, he pulls over the edge (he looks toward the wall)";
                a.have = a.over || wayToStick(way, true, Y, headYawOf(hq), a.x, a.f);
            }
            else if (a.mode != 0x018D99D0u && a.mode != 0x018D99E8u)
                a.have = false, a.what = "by his own stick (not standing or walking)";
            else if (std::fabs(g.y) < 0.71) // (looking more than 45 degrees up or down: straight up, as with the stick at rest)
            {
                a.f = 1.0f, a.what = "ahead";
                // (on foot the game jumps the way his body faces and turns him in the air: standing, with the head
                // turned 90 degrees from his body, he went 74 degrees off the gaze - run fj-on. So the stick points
                // the way for a moment before Triangle goes down, when he does not face the gaze already.)
                // Measured with his body 91 degrees from the gaze: no lead 74 degrees off the gaze, 0.15 s 19 degrees
                // off, 0.30 s none (runs fj-on, fj-lead*). So 0.30 s for 90 degrees, less for less, none under 25.
                static const double leadS = std::getenv("SOTC_VR_JUMP_LEAD") ? std::atof(std::getenv("SOTC_VR_JUMP_LEAD")) : 0.30;
                if ((a.mode == 0x018D99D0u || a.mode == 0x018D99E8u) && rootAxes(p.object, X, Y, Z) && length(level(Z)) > 0.5 && length(level(g)) > 0.5)
                {
                    a.faceLeft = leftOf(level(g), level(Z)) * 180.0 / kPi;
                    if (std::fabs(a.faceLeft) > 25.0)
                        a.lead = static_cast<float>(std::min(leadS * 1.2, leadS * std::fabs(a.faceLeft) / 90.0));
                }
            }
            if (static const bool dbg = std::getenv("SOTC_VR_TEST_JUMP_LOG") != nullptr; dbg && b.frames % 30u == 0u)
                std::fprintf(stderr, "[vr-jumpdbg] %llu   -> head %.0f left, surface %.0f left of the gaze: %s (%.2f right %.2f forward)\n", static_cast<unsigned long long>(b.frames), a.headLeft,
                             a.surfLeft, a.what, a.x, a.f);
        }
        // (tests, SOTC_VR_TEST_JUMP_STICK=<right>,<forward>: the jump's stick is this)
        if (static const char *js = std::getenv("SOTC_VR_TEST_JUMP_STICK"); js && *js && std::strchr(js, ','))
            a.have = true, a.over = false, a.x = static_cast<float>(std::atof(js)), a.f = static_cast<float>(std::atof(std::strchr(js, ',') + 1));
        // (an aim taken on foot is by the head, one taken holding on by the surface: neither is any use past the change)
        static bool byBody = false;
        if (kept <= 0.0)
            byBody = g_stickBody;
        native_vr::jumpStick(a.have && byBody == g_stickBody, a.x, a.f, a.lead);
        static bool was = false;
        static uint64_t n = 0;
        if (down != was)
        {
            if (down && a.over)
                g_overWant = true;
            if (down && ++n <= 300u)
                std::fprintf(stderr, "[vr-jump] game frame %llu: jump (its %llu), control mode %04x at the press; the head looked %.0f deg up and %.0f deg left of the play space's forward, the surface he "
                                     "held was %.0f deg left of where he looked (999: none): the stick goes %s (%.2f right, %.2f forward by the head)%s; on foot his body faced %.0f deg left of where he looked (999: not on foot): Triangle %.2f s after the stick\n",
                             static_cast<unsigned long long>(b.frames), static_cast<unsigned long long>(n), a.mode & 0xFFFFu, a.up, a.headLeft, a.surfLeft, a.what, a.x, a.f,
                             a.have ? "" : " - no way found, the player's own stick stays", a.faceLeft, a.lead);
            was = down;
        }
    }
    // B on a colossus's ledge, and what each jump came to. While a colossus swings him on a ledge (control modes a060
    // and a078: seen on Valus's ledges only, never on the arena's) the game takes no B: in play on 2026-12-20, 9 of
    // 22 presses on Valus's ledges went that way (and B at the test ledge on Valus during a078 did nothing, run
    // vl-b-rest). So such a press is kept for LEDGE_JUMP_WAIT seconds and given to the game the moment he hangs still
    // again (3 frames into 9fb8, as in runs vl-eb-*), and dropped if he is let go or the time runs out.
    void jumpAfter(const Player &p, double dt)
    {
        const native_vr::Settings &s = native_vr::settings();
        Body &b = g_body;
        if (!p.ok)
            return;
        const uint32_t mode = raw32(p.object + 0x7E0u);
        // (LEDGE_LOCK: the view's glide from the hands' holds onto him, and a firm buzz as a ledge is caught)
        {
            static bool lockedWas = false;
            static uint64_t locks = 0;
            static double tau = 0.08;
            const bool locked = onHim(mode), ledge = ledgeLocked(mode);
            if (locked && !lockedWas)
            {
                const V3 base = poseBase(p, true);
                g_ledgeGlide = g_lastTied ? g_lastOrigin - base : V3{};
                if (!finite(g_ledgeGlide) || length(g_ledgeGlide) > 3.0)
                    g_ledgeGlide = V3{};
                // (longer for a longer way: from the fur a leap took him 2.45 m from the hold the view hung from before the
                // ledge was caught, run lkc-2 - in a quarter second that is a lurch; so about 0.25 s a metre on top)
                tau = 0.08 + 0.08 * length(g_ledgeGlide) * native_vr::worldScale();
                if (ledge)
                    native_vr::pulse(0, 0.6f, 0.08), native_vr::pulse(1, 0.6f, 0.08);
                if (++locks <= 400u)
                    std::fprintf(stderr, "[vr-ledge] game frame %llu: %s (control mode %04x): the view is locked on him%s; the view glides %.2f m onto him (%llu so far)\n",
                                 static_cast<unsigned long long>(b.frames), ledge ? "on a ledge" : "shaken on the fur", mode & 0xFFFFu, ledge ? ", his own hands grip it" : "",
                                 length(g_ledgeGlide) * native_vr::worldScale(), static_cast<unsigned long long>(locks));
            }
            lockedWas = locked;
            g_ledgeGlide = g_ledgeGlide * std::exp(-dt / tau);
            if (length(g_ledgeGlide) < 0.002)
                g_ledgeGlide = V3{};
            g_lastTied = false;
        }
        // (holding on, and for a second after: no weapon from a holster - a hand reaching down by the hip to grab is a grab)
        static double heldAgo = 9.0;
        heldAgo = holdMode(mode) ? 0.0 : heldAgo + dt; // (the game's holding modes only: a squeeze reached out on foot is not holding on)
        // (and while he stands on a colossus: a squeeze there is a grab, CLIMB_BOSS)
        native_vr::holdingOn(heldAgo < 1.0 || (native_vr::settings().climbBoss && native_vr::settings().climbHands && onColossus(b.frames)));
        const bool down = native_vr::jumpDown();
        static bool was = false;
        static double waiting = 0;
        static uint32_t still = 0, prevMode = 0;
        static uint64_t kept = 0, given = 0, dropped = 0;
        // Shaken on fur (9f40, 9f58) the game takes no B either, and a shake cuts short a jump begun (9f70 to 9f40): in
        // play on 2026-12-20 Valus shook him for some 100 frames at a time with 1 to 90 frames still between, and
        // presses were lost to it all the way from his calf to his ledge (31298-31463: ten presses, one leap). Still
        // again on fur the game takes B at once (pressed at 31473, the first frame of 9eb0: a gather at 31474).
        const bool onFur = mode == 0x018D9EB0u;
        still = mode == 0x018D9FB8u || onFur ? still + 1 : 0;
        const bool swung = mode == 0x018DA060u || mode == 0x018DA078u || mode == 0x018D9F40u || mode == 0x018D9F58u;
        // (a jump cut short is kept once for each press of the player's: never a chain of leaps from one press)
        static bool cutUsed = false, ownPress = false;
        if (down && !was)
        {
            if (!ownPress)
                cutUsed = false; // (a press of the player's, not the kept one given)
            ownPress = false;
        }
        const bool cut = !cutUsed && prevMode == 0x018D9F70u && (mode == 0x018D9F40u || mode == 0x018D9F58u);
        if (cut)
            cutUsed = true;
        prevMode = mode;
        if (((down && !was && swung) || cut) && s.ledgeJumpWait > 0.0f)
        {
            if (cut)
                std::fprintf(stderr, "[vr-jump] game frame %llu: a shake cut the jump short as he gathered himself: B is kept for when he is still\n",
                             static_cast<unsigned long long>(b.frames));
            waiting = s.ledgeJumpWait, ++kept;
            native_vr::pulse(0, 0.25f, 0.03), native_vr::pulse(1, 0.25f, 0.03); // (a light tick: the press is kept)
            if (kept <= 100u)
                std::fprintf(stderr, "[vr-jump] game frame %llu: B pressed while the colossus swings or shakes him (control mode %04x): the game takes none now; kept %.1f s for when "
                                     "he hangs still (%llu kept so far)\n",
                             static_cast<unsigned long long>(b.frames), mode & 0xFFFFu, static_cast<double>(s.ledgeJumpWait), static_cast<unsigned long long>(kept));
        }
        else if (waiting > 0.0)
        {
            waiting -= dt;
            if (!swung && mode != 0x018D9FB8u && !onFur)
                waiting = 0, ++dropped, std::fprintf(stderr, "[vr-jump] game frame %llu: the kept B is dropped: he holds on still no more (control mode %04x)\n",
                                                     static_cast<unsigned long long>(b.frames), mode & 0xFFFFu);
            else if (still >= (onFur ? 1u : 3u) && !down)
            {
                // (only if the head still looks up or at the wall: the aim is taken now, and a look away from the wall
                // or along it would make of it a jump off the colossus or a hop aside the player no longer asked for)
                float hp[3], hq[4];
                V3 X, Y, Z, hx, hy, hz;
                bool away = false;
                if (native_vr::headPose(hp, hq) && rootAxes(p.object, X, Y, Z) && length(level(Y)) > 0.5)
                {
                    axesOf(Quat{hq[0], hq[1], hq[2], hq[3]}, hx, hy, hz);
                    const float fwd[3] = {static_cast<float>(-hz.x), static_cast<float>(-hz.y), static_cast<float>(-hz.z)};
                    const V3 g = unit(playToWorld(fwd)), out = level(Y), along = V3{-out.z, 0, out.x};
                    away = dot(g, out) > 0.5 || std::fabs(dot(g, along)) > 0.92;
                }
                if (away && !std::getenv("SOTC_VR_TEST_KEEP_ANY_LOOK"))
                {
                    waiting = 0, ++dropped;
                    std::fprintf(stderr, "[vr-jump] game frame %llu: he hangs still again, but the head looks away from the wall or along it now: the kept B is dropped\n",
                                 static_cast<unsigned long long>(b.frames));
                    was = down;
                    return;
                }
                waiting = 0, ++given, ownPress = true;
                native_vr::pulse(0, 0.5f, 0.05), native_vr::pulse(1, 0.5f, 0.05); // (and a firmer one as it is given)
                native_vr::pressButtons(native_vr::kTriangle, 0.12);
                std::fprintf(stderr, "[vr-jump] game frame %llu: he hangs still again: the kept B is given to the game (%llu given, %llu dropped so far)\n",
                             static_cast<unsigned long long>(b.frames), static_cast<unsigned long long>(given), static_cast<unsigned long long>(dropped));
            }
            else if (waiting <= 0.0)
                ++dropped, std::fprintf(stderr, "[vr-jump] game frame %llu: the kept B is dropped: the colossus swung him longer than %.1f s\n",
                                        static_cast<unsigned long long>(b.frames), static_cast<double>(s.ledgeJumpWait));
        }
        // (what each press came to, a second on: the control mode then and where his root went - the control mode lines
        // alone could not tell it after their count ran out)
        static uint64_t at = 0, n = 0;
        static V3 from;
        static uint32_t fromMode = 0;
        if (down && !was)
            at = b.frames, from = p.root, fromMode = mode;
        if (at && b.frames - at == 60u)
        {
            const V3 d = p.root - from;
            if (++n <= 400u)
                std::fprintf(stderr, "[vr-jump] game frame %llu: 1 s after B at %llu (control mode %04x then): control mode %04x, his root went %.2f along the floor and %.2f up\n",
                             static_cast<unsigned long long>(b.frames), static_cast<unsigned long long>(at), fromMode & 0xFFFFu, mode & 0xFFFFu, std::hypot(d.x, d.z), d.y);
            at = 0;
        }
        was = down;
        // (where the view's eyes are over his feet, standing, against the player's own eyes over the floor: the first
        // five times he stands still a while)
        static uint64_t standing = 0, told = 0;
        standing = mode == 0x018D99D0u && b.first ? standing + 1 : 0;
        float hp[3], hq[4];
        if (standing == 120u && told < 5u && native_vr::headPose(hp, hq))
        {
            ++told;
            const float hz[3] = {hp[0], hp[1], hp[2]};
            const V3 eye = poseOrigin(p) + playToWorld(hz) * (1.0 / native_vr::worldScale());
            double low = 1e9, top = -1e9;
            for (uint32_t i = 0; i < kBones; ++i)
                low = std::min(low, bonePos(p.matrices, i).y), top = std::max(top, bonePos(p.matrices, i).y);
            std::fprintf(stderr, "[vr-floor] game frame %llu: standing, the view's eyes are %.3f m over his lowest joint and %.3f m over his root, his highest joint %.3f m over "
                                 "his lowest (scale %.3f; the head %.3f m over the play space's origin)\n",
                         static_cast<unsigned long long>(b.frames), (eye.y - low) * native_vr::worldScale(), (eye.y - p.root.y) * native_vr::worldScale(),
                         (top - low) * native_vr::worldScale(), native_vr::worldScale(), static_cast<double>(hp[1]));
            if (static const bool all = std::getenv("SOTC_VR_TEST_FLOOR_JOINTS") != nullptr; all)
                for (uint32_t i = 0; i < kBones; ++i)
                    std::fprintf(stderr, "[vr-floor]   joint %u: %.3f units over the lowest\n", i, bonePos(p.matrices, i).y - low);
        }
    }
    void climbFrame(double dt, const Player &p)
    {
        ProfScope prof(4);
        const native_vr::Settings &s = native_vr::settings();
        Climb &c = g_climb;
        Body &b = g_body;
        float hp[3], hq[4];
        // (the game's camera is turned after the head on foot only: while he holds on the camera is the game's own,
        // and a push that it did not answer turned the stick's sense over and over - he came off 7 times in run t-climb)
        static const bool followHeld = std::getenv("SOTC_VR_TEST_CAM_HELD") != nullptr; // (tests: the game's camera turned while he holds on too)
        native_vr::camFollowOk(p.ok && (followHeld || !holdMode(raw32(p.object + 0x7E0u)) || swimMode(raw32(p.object + 0x7E0u))));
        native_vr::camSenseOk(p.ok && (raw32(p.object + 0x7E0u) == 0x018D99D0u || raw32(p.object + 0x7E0u) == 0x018D99E8u));
        if (!s.climbHands || !p.ok || !native_vr::headPose(hp, hq))
        {
            c.grab[0] = c.grab[1] = c.was[0] = c.was[1] = c.hanging = false, c.pull = V3{};
            g_slide.on = false, g_slide.owed = V3{};
            g_holdClimb = 0;
            native_vr::climbStick(0, 0);
            return applyHold();
        }
        const uint32_t mode = raw32(p.object + 0x7E0u);
        const bool hangs = holdMode(mode);
        {
            // (and through the air after a hold - a jump to the next one, a drop: his body comes back into the picture
            // 0.4 s after he has landed, not in mid-air under the player)
            const bool air = airMode(mode);
            g_holdsFor = hangs && s.climbPhysical ? 0.4 : air && g_holdsFor > 0.0 ? g_holdsFor : std::max(0.0, g_holdsFor - dt);
        }
        V3 at[2];
        bool tracked[2];
        for (int h = 0; h < 2; ++h)
        {
            const ArmState &st = g_arm[h];
            tracked[h] = st.tracked;
            at[h] = V3{st.hand.pos[0], st.hand.pos[1], st.hand.pos[2]};
            const bool squeezed = st.tracked && native_vr::gripHeld(h);
            // (a recentre turns the play space under the hands: a holding hand's anchor is taken again where the
            // hand is now, so the recentre is not read as a pull)
            static unsigned recentresSeen = 0;
            if (const unsigned n = native_vr::recentres(); n != recentresSeen && h == 1)
                recentresSeen = n, c.anchor[0] = at[0], c.anchor[1] = at[1];
            // (a new squeeze; or one held from the ground - where it was refused - once he is in the air: squeezing
            // first and jumping after is how the grab was made before, and R1 in the air cannot crouch him)
            // (every way of being in the air since 2026-12-21, falls too: squeezes made falling off a colossus were refused)
            // (9e68, R1's reach in the air with nothing caught, is the air too and no hold: it goes on to the crouch, 9d90, when he lands)
            const bool reach = mode == 0x018D9E68u, airNow = airMode(mode) || reach, caught = hangs && !reach;
            c.air = airNow;
            vr_reach::Rule rule;
            rule.up = s.climbReachUp, rule.out = s.climbReachOut, rule.low = s.climbLow, rule.front = s.climbFront, rule.boss = s.climbBoss;
            if (raw32(kSelectWeapon) == 4u)
                rule.front = 0.0f; // (with the bow out, hands before the chest are holding and drawing it)
            vr_reach::State state;
            state.hangs = caught, state.air = airNow, state.boss = onColossus(b.frames), state.stands = standMode(mode);
            // (landed without a catch: a hold taken only because he was in the air is no crouch or roll on the ground,
            // unless the hand is where it would take hold there too)
            // (a tenth of a second's grace: a catch can come through another mode, 9c28, for a frame)
            c.landed[h] = airNow ? 0.0 : c.landed[h] + dt;
            if (c.grab[h] && c.byAir[h] && (caught || c.landed[h] > 0.10))
            {
                const V3 rel{at[h].x - hp[0], at[h].y - hp[1], at[h].z - hp[2]};
                if (vr_reach::takesHold(state, static_cast<float>(rel.y), static_cast<float>(std::sqrt(rel.x * rel.x + rel.z * rel.z)), native_vr::handOverFloor(h), rule) == vr_reach::kRefused)
                    c.grab[h] = false, c.kept[h] = false, c.keptFor[h] = 0.0, ++c.airDropped;
                c.byAir[h] = false;
            }
            if (squeezed && !c.grab[h] && (!c.was[h] || airNow))
            {
                const V3 rel{at[h].x - hp[0], at[h].y - hp[1], at[h].z - hp[2]};
                const double out = std::sqrt(rel.x * rel.x + rel.z * rel.z);
                // (a hand counts as reached out from 0.20 m under the eyes up, or 0.45 m out from the head's line; in
                // the air - a jump at a ledge or the colossus - any squeeze takes hold)
                const float overFloor = native_vr::handOverFloor(h);
                const vr_reach::Why why = vr_reach::takesHold(state, static_cast<float>(rel.y), static_cast<float>(out), overFloor, rule);
                c.lowGrabs += why == vr_reach::kDown ? 1u : 0u, c.frontGrabs += why == vr_reach::kFront ? 1u : 0u, c.bossGrabs += why == vr_reach::kBoss ? 1u : 0u;
                if (why != vr_reach::kRefused)
                {
                    c.grab[h] = true, c.byAir[h] = why == vr_reach::kAir, c.anchor[h] = at[h], ++c.grabs;
                    native_vr::pulse(h, 0.35f, 0.03);
                    if (c.told < 1500u && ++c.told)
                        std::fprintf(stderr, "[vr-climb] game frame %llu: the %s hand takes hold (%.2f %.2f %.2f from the head, %.2f out, %.2f m over the floor; %s; control mode %04x%s): R1\n",
                                     static_cast<unsigned long long>(b.frames), h ? "right" : "left", rel.x, rel.y, rel.z, out, overFloor, vr_reach::name(why), mode & 0xFFFFu,
                                     state.boss ? ", on a colossus" : "");
                }
                else
                {
                    ++c.refused;
                    if (c.told < 1500u && ++c.told)
                        std::fprintf(stderr, "[vr-climb] game frame %llu: a squeeze of the %s grip refused: the hand is at rest by the body (%.2f %.2f %.2f from the head, %.2f out, %.2f m over "
                                             "the floor (-1: not known); control mode %04x%s; it takes hold from %.2f up or %.2f out, under %.2f over the floor, before the chest standing, in the air or on a colossus)\n",
                                     static_cast<unsigned long long>(b.frames), h ? "right" : "left", rel.x, rel.y, rel.z, out, overFloor, mode & 0xFFFFu,
                                     state.boss ? ", on a colossus" : "", s.climbReachUp, s.climbReachOut, s.climbLow);
                }
            }
            // Hand over hand (CLIMB_SWAP): a hand that lets go while he hangs, the other not holding yet, keeps its hold
            // for a moment - the view stays on it, the open hand moves nothing - so a hand opened a few frames before
            // the other closes does not drop him. In the session of 2026-12-19 that happened at least four times, the
            // other hand closing 5 to 7 frames late (game frames 9767, 9798, 28344, 28370): caught, fell, caught, fell.
            if (squeezed)
                c.kept[h] = false, c.keptFor[h] = 0.0;
            else if (c.grab[h])
            {
                const bool alone = !(c.grab[1 - h] && !c.kept[1 - h]);
                if (hangs && alone && s.climbPhysical && c.keptFor[h] + dt <= static_cast<double>(s.climbSwap))
                {
                    if (!c.kept[h])
                        ++c.swaps;
                    c.kept[h] = true, c.keptFor[h] += dt;
                }
                else
                {
                    if (c.kept[h])
                    {
                        ++(alone ? c.swapsLost : c.swapsTaken);
                        if (c.told < 1500u && ++c.told)
                            std::fprintf(stderr, "[vr-climb] game frame %llu: the %s hand had let go %.2f s before: %s\n", static_cast<unsigned long long>(b.frames), h ? "right" : "left",
                                         c.keptFor[h], alone ? "no hand closed in time, he lets go" : "the other hand has closed, he holds on");
                    }
                    c.grab[h] = false, c.kept[h] = false, c.keptFor[h] = 0.0;
                }
            }
            c.was[h] = squeezed;
        }
        const bool any = c.grab[0] || c.grab[1];
        g_holdClimb = any ? native_vr::kR1 : 0u;
        {
            // B while a hand is closed on the ground. The game takes no jump while R1 crouches him: the press starts a slow
            // way of standing up (about 70 ticks) that takes nothing, and with R1 still held he crouches again. Let go of
            // R1 without it and he takes a jump 24 ticks after he stands [runs rj1, rj2, bk1 to bk4, 2026-12-21]. So
            // while a hand holds on the ground B is kept from the game; a press lets the hands' R1 go, B is pressed for
            // him once he can take it, and R1 comes back in the air (squeezing first and jumping after is a grab).
            static int phase = 0; // 1 waiting to press B, 2 pressed: waiting for the air
            static double t = 0, up = 0;
            static bool was = false, crouched = false;
            static uint64_t n = 0, took = 0;
            const bool down = native_vr::jumpAsked(), airNow = airMode(mode), ground = any && !hangs && !airNow && (standMode(mode) || mode == 0x018D99E8u);
            if (phase == 0 && down && !was && ground)
                phase = 1, t = up = 0, crouched = mode == 0x018D9D90u, ++n;
            else if (phase != 0)
            {
                t += dt;
                crouched = crouched || mode == 0x018D9D90u;
                up = mode == 0x018D9D90u ? 0.0 : up + dt;
                if (airNow || hangs || t > (phase == 1 ? 1.5 : 1.0))
                {
                    took += airNow || hangs ? 1u : 0u;
                    if (n <= 200u)
                        std::fprintf(stderr, "[vr-jump] game frame %llu: B with a hand closed on the ground: %s (control mode %04x; %llu such, %llu got him off the ground)\n",
                                     static_cast<unsigned long long>(b.frames), airNow || hangs ? "he is off the ground, the grab is back" : "no jump came", mode & 0xFFFFu,
                                     static_cast<unsigned long long>(n), static_cast<unsigned long long>(took));
                    phase = 0;
                }
                else if (phase == 1 && up >= (crouched ? 0.42 : 0.10))
                    native_vr::pressButtons(native_vr::kTriangle, 0.25), phase = 2, t = 0;
            }
            was = down;
            native_vr::blockJump(phase != 0 || ground);
            if (phase != 0)
                g_holdClimb = 0u;
            // EARLY_CATCH (vr_reach.h): the hold caught at the touch for a hand that closes a moment late
            static vr_reach::Early early;
            static bool downWas = false, caughtWas = false;
            static uint64_t jumps = 0, caughtN = 0, taken = 0, told = 0;
            static const bool always = std::getenv("SOTC_VR_TEST_EARLY") != nullptr; // (tests: every fall counts as a jump at a colossus)
            bool raised = false;
            for (int h = 0; h < 2; ++h)
                raised = raised || (tracked[h] && at[h].y - hp[1] > 0.0 && std::hypot(at[h].x - hp[0], at[h].z - hp[2]) > 0.22);
            const bool onFoot = standMode(mode) || mode == 0x018D99E8u, pressed = down && !downWas && onFoot && !onColossus(b.frames);
            downWas = down;
            static bool wasHang = false;
            static bool wasFoot = false;
            const bool fell = always && !hangs && (wasHang || (wasFoot && mode == 0x018D9BF8u));
            wasHang = hangs, wasFoot = onFoot;
            if ((pressed || fell) && ++jumps <= 200u)
                std::fprintf(stderr, "[vr-early] game frame %llu: B on foot (control mode %04x): the colossus's nearest bone is %.1f away (15 is near), a hand up %d, its bone list %08x\n",
                             static_cast<unsigned long long>(b.frames), mode & 0xFFFFu, std::min(colossusFar(p), 9999.0), raised ? 1 : 0, g_bossNow());
            if (fell)
                early = vr_reach::Early{}, early.armed = true;
            const bool wants = vr_reach::early(early, pressed, mode == 0x018D9BF8u || mode == 0x018D9C58u || mode == 0x018D9E68u, hangs && mode != 0x018D9E68u, raised && g_holdBow == 0u && (always || nearColossus(p)), any && !c.kept[0] && !c.kept[1], dt, s.earlyCatch);
            {
                static bool upWas = false;
                if (early.down && !upWas && !early.caught && told <= 100u)
                    std::fprintf(stderr, "[vr-early] game frame %llu: a jump%s, a colossus %s, a hand up: R1 is down for the touch (control mode %04x)\n", static_cast<unsigned long long>(b.frames),
                                 fell ? " (a test's)" : " by B", nearColossus(p) ? "near" : "NOT near", mode & 0xFFFFu);
                upWas = early.down;
                static uint32_t modeWas = 0;
                if ((mode == 0x018D9BE0u && modeWas != mode) || (early.caught && !caughtWas))
                    native_vr::testTouch();
                modeWas = mode;
            }
            if (early.caught && !caughtWas && ++caughtN && ++told <= 100u)
                std::fprintf(stderr, "[vr-early] game frame %llu: he caught hold with no hand closed yet (control mode %04x): held %.2f s for one\n", static_cast<unsigned long long>(b.frames), mode & 0xFFFFu, s.earlyCatch);
            if (caughtWas && !early.caught)
            {
                taken += any ? 1u : 0u;
                if (told <= 100u)
                    std::fprintf(stderr, "[vr-early] game frame %llu: %s (%llu jumps on foot, %llu caught early, %llu of them then held by a hand)\n", static_cast<unsigned long long>(b.frames),
                                 any ? "a hand has closed: he holds" : "no hand closed: let go", static_cast<unsigned long long>(jumps), static_cast<unsigned long long>(caughtN), static_cast<unsigned long long>(taken));
            }
            caughtWas = early.caught;
            if (wants && phase == 0)
                g_holdClimb = native_vr::kR1;
        }
        applyHold();
        if (hangs && !c.hanging)
        {
            // (the game has caught hold: the pull is counted from where the hands are now)
            ++c.caught;
            for (int h = 0; h < 2; ++h)
                if (c.grab[h])
                    c.anchor[h] = at[h], native_vr::pulse(h, 0.8f, 0.06);
            if (c.told < 1500u && ++c.told)
                std::fprintf(stderr, "[vr-climb] game frame %llu: he has hold (control mode %08x)\n", static_cast<unsigned long long>(b.frames), mode);
        }
        if (!hangs && c.hanging)
        {
            ++c.lost;
            if (c.told < 1500u && ++c.told)
                std::fprintf(stderr, "[vr-climb] game frame %llu: he hangs no more (control mode %08x; a hand %s; grip gauge %.1f; the view %.2f m from its place on his body)\n",
                             static_cast<unsigned long long>(b.frames), mode, any ? "still holds" : "let go", real(0x011E3EE0u), length(g_slide.owed) * native_vr::worldScale());
        }
        c.hanging = hangs;
        {
            // the view's place on his body while he holds on (see headRel): what "his body has come" is measured from
            Slide &sl = g_slide;
            if (s.climbPhysical && hangs && s.climbSeat)
            {
                const V3 rel = p.head - p.root;
                if (!sl.seatHave)
                    sl.seat = rel, sl.seatHave = true;
                else if (mode == 0x018D9EB0u && !sl.on)
                    sl.seat = sl.seat + (rel - sl.seat) * (1.0 - std::exp(-dt / 1.0));
            }
            else
                sl.seatHave = false;
        }
        if (handsWay(mode))
        {
            // The hands' holds place the view (tieStep, before the view was placed); here his body is sent after it.
            Slide &sl = g_slide;
            const Tie &t = g_tie;
            const bool tied = t.have, rest = mode == 0x018D9EB0u, edge = mode == 0x018D9FB8u;
            if (!tied)
            {
                // (no hand holds: the view goes back onto his body. In the air - let go to reach for the next hold, or
                // a jump off - slowly: back in a quarter second, the view moved up to a metre just as the next hold
                // was reached for, and the hand was no longer where it was aimed. His body is drawn under the view
                // meanwhile, CLIMB_BODY.)
                static const double airFor = std::getenv("SOTC_VR_OWED_AIR") ? std::atof(std::getenv("SOTC_VR_OWED_AIR")) : 0.45;
                const bool inAir = airMode(mode);
                sl.owed = sl.owed * std::exp(-dt / (inAir && airFor > 0.0 ? airFor : 0.08));
                if (length(sl.owed) < 0.002)
                    sl.owed = V3{};
            }
            V3 X, Y, Z, flat{};
            const bool axes = rootAxes(p.object, X, Y, Z);
            if (axes && tied)
                flat = X * dot(sl.steadyHave ? sl.steady : sl.owed, X) + Z * dot(sl.steadyHave ? sl.steady : sl.owed, Z);
            // The game's stick for a way in the world. The game reads its stick by its camera, flat on the ground, and on
            // a wall takes "toward the wall" for up: so a way's rise is sent as the way into the surface he is on.
            // (Until 2026-12-20 the rise was sent as "forward for the head": right with the head square to the wall,
            // and with the head turned 75 degrees along it "up" reached the game as "along the wall" - hanging from a
            // ledge he then never climbed over, runs ledge5, lg0. SOTC_VR_TEST_STICK_UP_OLD=1: so again.)
            const auto stickFor = [&](V3 way, float &x, float &f) { g_stickBody && axes ? wayToBodyStick(way, X, Z, x, f) : wayToStick(way, axes, Y, headYawOf(hq), x, f); };
            // On fur at rest the game slides him only while its stick is pushed: it is pushed while his body is short of
            // the view over the surface (and a moment after), toward the view. Its size is not his speed: the slide is
            // handed what he is short (slideHook). With the hands still on their holds the stick is at rest.
            // (judged on a tenth of a second's mean: his body's own sway about its hold comes through as 3 to 5 cm for a
            // frame at a time, run u6, and with the stick started at 4 cm it was pushed nearly all the time under
            // hands held still. A real pull is 5 cm within a frame or two.)
            static V3 slow;
            slow = tied && rest ? slow + (flat - slow) * (1.0 - std::exp(-dt / 0.10)) : V3{};
            if (g_shakeDue && tied && rest)
                slow = flat, sl.hold = std::max(sl.hold, 0.08), g_shakeDue = false; // (SHAKE_PULL: at once, the calm may be a few frames long)
            // (and wider still: on a walking colossus the game itself sways his grip point over the skin, 5 to 12 cm
            // either way within a quarter second with the stick at rest, run x6 - his s,t change with nothing sent.
            // The view does not wait for any of this: it hangs from the hands. Only his body, which the arms-only
            // view does not draw, comes after once it is 20 cm short.)
            const bool due = tied && rest && (length(slow) > (sl.hold > 0.0 ? 0.06 : 0.20) || length(flat) > 0.30);
            sl.hold = due ? 0.08 : std::max(0.0, sl.hold - dt);
            static bool wasDue = false;
            if (due && !wasDue)
                sl.owedSince = b.frames;
            if (!due)
                sl.owedSince = 0;
            wasDue = due;
            sl.on = hangs && tied && rest && sl.hold > 0.0;
            float sx = 0.0f, sf = 0.0f;
            if (sl.on)
            {
                ++sl.pushed;
                if (length(flat) > 0.005)
                    stickFor(flat, sl.stickX, sl.stickF);
                sx = sl.stickX, sf = sl.stickF;
            }
            // On a ledge's edge the game has no slide to hand a speed to: there his body follows by the game's own
            // moves. The view short of him along the edge by 10 cm: the stick goes that way until it is 3; the view
            // 30 cm above him (the hands pushed down on the edge): the stick goes up and he climbs over.
            Tie &tw = g_tie;
            if (tied && edge && axes)
            {
                const double ex = dot(sl.owed, X), up = sl.owed.y;
                if (std::fabs(ex) > 0.10)
                    tw.side = ex > 0 ? 1 : -1;
                else if (std::fabs(ex) < 0.03)
                    tw.side = 0;
                // (the game pulls him over an edge for Triangle, not for the stick: measured, runs lg-raw* - the stick
                // up did nothing in 20 s - and lg-jump* - Triangle had him on top 55 frames later with the stick any
                // way. Until 2026-12-20 only the stick was pushed: "sometimes i couldnt climb up and i would be stuck".
                // Pressed as the hands go down far enough, and every 0.75 s for as long as they stay there.)
                if (up > s.climbOver)
                {
                    if (!tw.over)
                        ++tw.overs, tw.overAt = b.frames;
                    tw.over = true;
                }
                else if (up < s.climbOver * 0.4f)
                    tw.over = false;
                // (only while he hangs at rest, and not within half a second of the last press: a second press while
                // he gathered himself - mode 9fa0 - jumped him off the top again as he arrived, run over2)
                static uint64_t pressedAt = 0;
                const bool hangsStill = mode == 0x018D9FB8u || mode == 0x018D9FD0u || mode == 0x018D9FE8u;
                if (tw.over && s.climbOverJump && hangsStill && (pressedAt == 0u || b.frames - pressedAt >= 30u))
                {
                    pressedAt = b.frames;
                    native_vr::pressButtons(native_vr::kTriangle, 0.12);
                    g_overUp = 0.6, g_overWant = true;
                    if (static uint64_t told = 0; ++told <= 100u)
                        std::fprintf(stderr, "[vr-tie] game frame %llu: the hands are pushed %.2f m down on the edge: the jump is pressed, he pulls over\n", static_cast<unsigned long long>(b.frames),
                                     up * native_vr::worldScale());
                }
                if (tw.over)
                    stickFor(kUp, sx, sf);
                else if (tw.side != 0)
                    stickFor(X * static_cast<double>(tw.side), sx, sf);
                if (tw.over || tw.side != 0)
                    ++tw.edgeFrames;
                // (tests, SOTC_VR_TEST_EDGE_STICK=<right>,<forward>: on an edge the stick is this and nothing else; with
                // SOTC_VR_TEST_STICK_RAW=1 it reaches the game as a pad's own would)
                if (static const char *raw = std::getenv("SOTC_VR_TEST_EDGE_STICK"); raw && *raw)
                {
                    char *end = nullptr;
                    sx = std::strtof(raw, &end), sf = *end == ',' ? std::strtof(end + 1, nullptr) : 0.0f;
                }
                if (static const bool log = std::getenv("SOTC_VR_TEST_EDGE_LOG") != nullptr; log && b.frames % 20u == 0u)
                {
                    float ox = 0, of = 0, px = 0, pf = 0;
                    native_vr::climbSticks(ox, of, px, pf);
                    std::fprintf(stderr, "[vr-edge] %llu: the view from his place: %.2f along the edge, %.2f up, %.2f out (units); side %d, over %d; stick sent %.2f right %.2f forward (by the head); "
                                         "head yaw %.0f; his root %.2f %.2f %.2f; X %.2f %.2f %.2f Y %.2f %.2f %.2f\n",
                                 static_cast<unsigned long long>(b.frames), ex, up, dot(sl.owed, Y), tw.side, tw.over ? 1 : 0, sx, sf, headYawOf(hq) * 180.0 / kPi, p.root.x, p.root.y, p.root.z,
                                 X.x, X.y, X.z, Y.x, Y.y, Y.z);
                }
            }
            else if (!(tied && hangs))
                tw.side = 0, tw.over = false;
            // (tests, SOTC_VR_TEST_SEEK=<bone>: on foot and in the air the stick goes at that bone of the colossus; -1: the nearest)
            if (static const char *seek = std::getenv("SOTC_VR_TEST_SEEK"); seek && !hangs && inRam(g_bossNow(), 0xA00u))
            {
                const uint32_t matrices = raw32(g_bossNow() + kPlayerMatrices);
                const auto place = [&](int i) { return loadMat(matrices + static_cast<uint32_t>(i) * 0x40u).t; };
                int bone = std::max(0, std::atoi(seek));
                for (int i = 0; std::atoi(seek) < 0 && i < 40; ++i)
                    if (length(place(i) - p.root) < length(place(bone) - p.root))
                        bone = i;
                wayToStick(level(place(bone) - p.root), false, V3{}, headYawOf(hq), sx, sf);
                if (b.frames % 30u == 0u)
                    std::fprintf(stderr, "[vr-seek] game frame %llu: bone %d is %.1f away, %.1f up; mode %04x\n", static_cast<unsigned long long>(b.frames), bone,
                                 length(place(bone) - p.root), place(bone).y - p.root.y, mode & 0xFFFFu);
            }
            native_vr::climbStick(sx, sf);
            c.pull = V3{};
            if (hangs && !sl.startHave)
                sl.startY = p.root.y, sl.startHave = true;
            if (tied)
            {
                ++sl.frames;
                if (!rest && !edge)
                    ++sl.shaken;
                if (rest)
                    tw.flatRest += length(flat);
                if (sl.frames % 300u == 0u && sl.told < 400u && ++sl.told)
                    std::fprintf(stderr, "[vr-tie] hands held for %llu frames (%llu of them he was swung, slipped or struck; %llu on a ledge's stick, %llu climbs over begun); %llu holds taken (%llu on a "
                                         "moving surface), %llu moved onto the game's grab (%.2f m on average); the view from his body: %.3f m on average at rest (%.3f over the surface), %.3f at "
                                         "worst; %.3f on average while swung, %.3f at worst; the holds slipped %llu times, %.2f m in all; the slide was sent %.2f m over %llu frames, of each metre he "
                                         "went %.2f (its own count; %llu frames sent but not moved); the stick pushed for %llu frames; a pull's start to the slide's first run with it %.1f frames on "
                                         "average, %llu at worst; his root is %.2f m above where he first hung; grip gauge %.1f\n",
                                 static_cast<unsigned long long>(sl.frames), static_cast<unsigned long long>(sl.shaken), static_cast<unsigned long long>(t.edgeFrames),
                                 static_cast<unsigned long long>(t.overs), static_cast<unsigned long long>(t.ties), static_cast<unsigned long long>(t.gpTies), static_cast<unsigned long long>(t.snaps),
                                 t.snaps ? t.snapM / static_cast<double>(t.snaps) : 0.0, t.nRest ? t.errRest / static_cast<double>(t.nRest) : 0.0,
                                 t.nRest ? t.flatRest / static_cast<double>(t.nRest) : 0.0, t.errRestWorst, t.nSwing ? t.errSwing / static_cast<double>(t.nSwing) : 0.0, t.errSwingWorst,
                                 static_cast<unsigned long long>(t.slips), t.slipM, sl.asked, static_cast<unsigned long long>(sl.driven), sl.slideDown > 0 ? sl.slideUp / sl.slideDown : 0.0,
                                 static_cast<unsigned long long>(sl.blocked), static_cast<unsigned long long>(sl.pushed),
                                 sl.starts ? static_cast<double>(sl.startFrames) / static_cast<double>(sl.starts) : 0.0, static_cast<unsigned long long>(sl.startWorst), p.root.y - sl.startY,
                                 real(0x011E3EE0u));
            }
            if (hangs)
                ++c.frames;
            c.lastMode = mode, c.lastRoot = p.root, c.haveLast = true;
            return;
        }
        g_slide.on = false, g_slide.owed = swimMode(mode) ? g_slide.owed * std::exp(-dt / 0.08) : V3{};
        // (the game climbs him while he hangs at rest - its mode stays 018d9eb0 as he goes - and not while the colossus
        // shakes him or the sword is back)
        const bool moving = hangs && mode != 0x018D9F40u && mode != 0x018D9F58u && mode != 0x018D9EF8u && mode != 0x018D9F10u;
        V3 e{};
        int n = 0;
        if (hangs && !swimMode(mode))
            for (int h = 0; h < 2; ++h)
                if (c.grab[h] && tracked[h])
                {
                    e = e + (c.anchor[h] - at[h]), ++n;
                    // (the pull is used up while the game moves him, not while he is at rest or shaken: the place of
                    // hold comes after the hand only then, so a pull the colossus shook away is still owed)
                    if (moving)
                        c.anchor[h] = c.anchor[h] + (at[h] - c.anchor[h]) * (1.0 - std::exp(-dt / s.climbEase));
                }
        if (n > 1)
            e = e * 0.5;
        if (length(e) > 0.6)
            e = e * (0.6 / length(e));
        // the view: with the pull at once while a hand holds, back to his body in a quarter second when none does
        const V3 want = e * static_cast<double>(s.climbView);
        c.pull = n > 0 ? want : c.pull * std::exp(-dt / 0.08);
        if (length(c.pull) < 0.002 && n == 0)
            c.pull = V3{};
        // the stick, as a controller's: to the right of the head, and forward where the head looks (the pad's own
        // first-person turn takes it to the game camera from there). A pull down on the hand, or toward the body,
        // is forward: up a wall, onward on a top.
        // (LEDGE_LOCK: on a ledge only a pull along it moves him - the play space's sideways, which is his - and not
        // up, down, in or out: read whole, a pull up or down moved him 2 to 3 units along it in runs hc-1-*. A
        // bigger dead zone there, 6 cm, for hands that drift. Swung or pulling over: no pull at all.)
        const bool lockedLedge = ledgeLocked(mode);
        if (lockedLedge)
            e = (mode == 0x018D9FB8u || mode == 0x018D9FD0u || mode == 0x018D9FE8u) && std::fabs(e.x) > 0.06 ? V3{e.x - (e.x > 0 ? 0.02 : -0.02), 0, 0} : V3{};
        if (shakeLocked(mode))
            e = V3{};
        const double size = length(e), dead = 0.04;
        if (n > 0 && size > dead)
        {
            const double yaw = headYawOf(hq), cy = std::cos(yaw), sy = std::sin(yaw);
            const double k = std::min(1.0, (size - dead) / std::max(0.01, static_cast<double>(s.climbPull) - dead)) / size;
            double x = (e.x * cy - e.z * sy) * k, f = (-e.x * sy - e.z * cy + e.y) * k;
            if (V3 X, Y, Z; g_stickBody && rootAxes(p.object, X, Y, Z))
            {
                // (by his own axes, the pull's size kept; a pull toward the body goes up him, as before)
                const float pv[3] = {static_cast<float>(e.x), static_cast<float>(e.y), static_cast<float>(e.z)};
                const V3 w = playToWorld(pv);
                const double n1 = length(w);
                if (n1 > 1e-6)
                    x = dot(w, X) / n1 * size * k, f = lockedLedge ? 0.0 : (dot(w, Z) - dot(w, Y)) / n1 * size * k;
            }
            native_vr::climbStick(static_cast<float>(std::clamp(x, -1.0, 1.0)), static_cast<float>(std::clamp(f, -1.0, 1.0)));
            ++c.pulling, c.pulled += size * dt;
            // (the count of results: where he went while the stick was pushed, against where it was pushed)
            c.stickX += x, c.stickF += f;
            if (c.haveLast)
            {
                const V3 d = p.root - c.lastRoot;
                if (length(d) < 2.0)
                    c.wentR += dot(d, right(b.fwd)), c.wentU += d.y, c.wentF += dot(V3{d.x, 0, d.z}, b.fwd);
            }
            if (moving)
                ++c.moved;
        }
        else
            native_vr::climbStick(0, 0);
        c.lastRoot = p.root, c.haveLast = true;
        // (the count that tells: the game's own climbing move begun - control mode 018d9ec8 - and what pushed the stick)
        if (mode == 0x018D9EC8u && c.lastMode != 0x018D9EC8u)
        {
            float ox = 0, of = 0, px = 0, pf = 0;
            native_vr::climbSticks(ox, of, px, pf);
            const bool byPull = std::fabs(px) + std::fabs(pf) > 0.2f, byStick = std::fabs(ox) + std::fabs(of) > 0.2f;
            ++c.moves, c.movesPull += byPull ? 1u : 0u, c.movesStick += byStick ? 1u : 0u;
            if (c.moves <= 200u)
                std::fprintf(stderr, "[vr-climb] game frame %llu: the game began a climbing move (its %llu): the pull pushed the stick %.2f right, %.2f forward; the player's own stick %.2f right, %.2f forward\n",
                             static_cast<unsigned long long>(b.frames), static_cast<unsigned long long>(c.moves), px, pf, ox, of);
        }
        c.lastMode = mode;
        if (hangs)
            ++c.frames;
        if (hangs && c.frames % 600u == 0u)
            std::fprintf(stderr, "[vr-climb] so far: he hung for %llu frames, took hold %llu times (%llu of them reached down to the floor, %llu before the chest, %llu standing on a colossus; %llu squeezes at rest refused, %llu let go on landing), caught %llu, came off %llu; a pull pushed the stick for %llu frames "
                                 "(%llu of them not shaken): pushed in all %.0f right, %.0f up or forward; meanwhile he went %.2f right, %.2f up, %.2f forward (the colossus's own moving included); "
                                 "the game began %llu climbing moves, %llu with a pull on the stick, %llu with the player's own stick\n",
                         static_cast<unsigned long long>(c.frames), static_cast<unsigned long long>(c.grabs), static_cast<unsigned long long>(c.lowGrabs), static_cast<unsigned long long>(c.frontGrabs), static_cast<unsigned long long>(c.bossGrabs),
                         static_cast<unsigned long long>(c.refused), static_cast<unsigned long long>(c.airDropped), static_cast<unsigned long long>(c.caught),
                         static_cast<unsigned long long>(c.lost), static_cast<unsigned long long>(c.pulling), static_cast<unsigned long long>(c.moved), c.stickX, c.stickF, c.wentR, c.wentU, c.wentF,
                         static_cast<unsigned long long>(c.moves), static_cast<unsigned long long>(c.movesPull), static_cast<unsigned long long>(c.movesStick));
    }
    void swordFrame(double dt, const Player &p)
    {
        Sword &w = g_sword;
        Body &b = g_body;
        if (w.stepFrames > 0 && --w.stepFrames == 0 && p.ok && w.told < 400u)
        {
            // (the count of results: where the game's attack carried him, against the way his drawn body faced)
            const V3 d = p.root - w.stepFrom;
            std::fprintf(stderr, "[vr-sword] game frame %llu: the swing's attack moved him %.3f along his drawn body's front and %.3f to its right in 30 frames (he was turned %.1f "
                                 "deg to face it at frame %llu, in %d places besides his own; the pose's turn is now %.1f deg)\n",
                         static_cast<unsigned long long>(b.frames), dot(d, w.stepFwd), dot(d, right(w.stepFwd)), w.facedAt + 31u >= b.frames ? w.facedBy * 180.0 / kPi : 0.0,
                         static_cast<unsigned long long>(w.facedAt), w.facedCopies, b.bodyDelta * 180.0 / kPi);
        }
        const native_vr::Settings &s = native_vr::settings();
        const ArmState &st = g_arm[1];
        float hp[3], hq[4];
        if (!(s.swing || s.raise) || !st.tracked || !native_vr::headPose(hp, hq))
            return swordRest();
        const double now = wallSeconds();
        // the blade in the play space: from the grip along the handle (as handAsk has it), its middle 35 cm out
        V3 X, Y, Z;
        axesOf(Quat{st.hand.quat[0], st.hand.quat[1], st.hand.quat[2], st.hand.quat[3]}, X, Y, Z);
        const double tilt = s.weaponTiltDeg * kPi / 180.0;
        const V3 H = unit(Z * -std::cos(tilt) - Y * std::sin(tilt));
        const V3 hand{st.hand.pos[0] - hp[0], st.hand.pos[1] - hp[1], st.hand.pos[2] - hp[2]};
        const V3 tip = hand + H * 0.35;
        for (int i = std::min(w.count, 11); i > 0; --i)
            w.ring[i] = w.ring[i - 1];
        w.ring[0] = {now, tip, hand};
        w.count = std::min(w.count + 1, 12);
        // their speeds over the last 60 ms or so
        V3 v{}, vh{};
        for (int i = 1; i < w.count; ++i)
            if (now - w.ring[i].t >= 0.055 || i == w.count - 1)
            {
                const double span = now - w.ring[i].t;
                if (span >= 0.03 && span < 0.25)
                    v = (tip - w.ring[i].tip) * (1.0 / span), vh = (hand - w.ring[i].hand) * (1.0 / span);
                break;
            }
        const double speed = length(v), handSpeed = length(vh);
        // in the body's own level frame (as the holsters): right, up, back
        const double c = std::cos(b.bodyYaw), sn = std::sin(b.bodyYaw);
        const auto back = [&](V3 a) { return a.x * sn + a.z * c; };
        const uint64_t tick = ps2_stats::vblanks.load(std::memory_order_relaxed);
        const bool swordOut = raw32(kSelectWeapon) == 1u && g_weapons.want == 0u;
        // TORCH_WAVE: the eleventh colossus's stick in his hand is swung as the sword is, by as fast a move (a swing holds him
        // up for about a second: not to be had by accident). Never raised or stabbed with: Circle and the stab's Square stay the sword's.
        const bool stick = s.torchWave && raw32(kSelectWeapon) == 9u && g_weapons.want == 0u;
        // (and 0.6 s after a recentre: the hands' poses jump with the play space, which read as a swing - a sword
        // swing 0.1 s after each of the headset's recentres in the session of 2026-12-19)
        static unsigned recentresSeen = 0;
        static uint64_t recentredAt = 0;
        if (const unsigned n = native_vr::recentres(); n != recentresSeen)
            recentresSeen = n, recentredAt = tick;
        const bool drawn = tick - g_weapons.drawnAt < 48u || (recentredAt != 0u && tick - recentredAt < 36u); // 0.8 s after a squeeze at a holster
        const bool gripL = native_vr::gripHeld(0), gripR = native_vr::gripHeld(1), zone = native_vr::inHolster(1);
        const auto say = [&](const char *what)
        {
            if (w.told < 400u && ++w.told)
                std::fprintf(stderr, "[vr-sword] game frame %llu: %s (hand %.2f %.2f %.2f from the head, blade's middle %.1f m/s, hand %.1f m/s)\n",
                             static_cast<unsigned long long>(b.frames), what, hand.x, hand.y, hand.z, speed, handSpeed);
        };

        // ---- the raise ----
        if (s.raise)
        {
            // (not in the 0.7 s after a swing: a cut that ends high with the hand at rest is not a raise)
            // (nor crouched: a hand held up there is the stab's)
            const uint32_t him = raw32(kPlayerPointer);
            const bool kneels = inRam(him, 0xA00u) && ((s.stabCrouch && kneelMode(raw32(him + 0x7E0u))) || (s.stabFlat && flatMode(raw32(him + 0x7E0u))));
            const bool can = swordOut && !gripL && !gripR && !drawn && !kneels && (w.raised || now >= w.lockUntil + 0.3);
            if (!w.raised)
            {
                // (over the eyes' height: a sword held before the face to look at it is not a raise)
                const bool up = can && !zone && hand.y > 0.05 && back(hand) < 0.0 && handSpeed < 0.8;
                w.raiseRest = up ? w.raiseRest + dt : 0.0;
                // (standing on a colossus a hand held up is mostly a hand about to grab: it is a raise only after 0.8 s.
                // In a player's log of 2026-12-21 four grabs there were begun just after "the sword is raised", and the
                // game took none of them: with the sword up it takes no R1, and for 0.4 s after [proven, run rc5])
                const double rest = onColossus(b.frames) ? 0.8 : 0.25;
                if (w.raiseRest >= rest)
                {
                    w.raised = true, w.raiseOff = 0, ++w.raises;
                    native_vr::pulse(1, 0.3f, 0.04);
                    say("the sword is raised: Circle held");
                }
            }
            else
            {
                const bool keep = can && hand.y > -0.12 && back(hand) < 0.08;
                w.raiseOff = keep ? 0.0 : w.raiseOff + dt;
                if (w.raiseOff >= 0.15 || gripL || gripR) // (a squeeze is a grab: the sword comes down at once for it)
                {
                    w.raised = false, w.raiseRest = 0, w.raiseEnded = now;
                    say("the sword is lowered: Circle let go");
                }
            }
            g_holdSword = w.raised ? static_cast<uint32_t>(native_vr::kCircle) : 0u;
            applyHold();
            const float f[3] = {static_cast<float>(H.x), static_cast<float>(H.y), static_cast<float>(H.z)};
            w.aim = unit(playToWorld(f));
            w.aimOn = w.raised;
        }

        // ---- the stab, while he holds on ----
        // The game's stab is two presses of Square, and only when he holds on at rest: the first draws the sword back
        // (control mode 018d9ef8, where the charge grows), the second strikes (018d9f10). While the colossus shakes
        // him (018d9f40, 018d9f58) a press is lost and a sword drawn back is dropped. So the hand's moves are matched
        // to the game's own state, not counted: with the hand up, Square is pressed whenever he is at rest and the
        // sword is not back yet (again after each shake); the hand brought down is Square only if the sword is back.
        // (Runs sb1: 5 stabs of 5 this way; the build before it counted presses, and after the first shake a raise
        // struck and a plunge drew back.)
        {
            static const bool eager = !(std::getenv("SOTC_VR_STAB_EAGER") && std::getenv("SOTC_VR_STAB_EAGER")[0] == '0'); // (0: the plunge and the stab owed as before 2026-12-24)
            const uint32_t object = raw32(kPlayerPointer), mode = inRam(object, 0xA00u) ? raw32(object + 0x7E0u) : 0u;
            // (STAB_CROUCH: crouched, on the ground or on a colossus's back, the game's stab is the same two presses: 9d90
            // crouched at rest, 9da8 the sword back, 9dc0 the strike, and he stays down [proven, runs cr1, cr2])
            const bool kneels = s.stabCrouch && kneelMode(mode);
            // (STAB_FLAT, from a player's log of the eighth colossus, 2026-12-24: on its belly he held on for 5411 frames in "clinging 1",
            // where no move of the hand was looked at, and for 1966 in "clinging 2", where the stabs were made: "you have to be in a
            // specific, perfect, location or orientation". The level hold has a stab of its own, the same two presses.)
            const bool flat = s.stabFlat && flatMode(mode);
            const bool hangs = holdMode(mode) || kneels || flat, back = mode == 0x018D9EF8u || (kneels && mode == 0x018D9DA8u) || (flat && mode == 0x018D9DF0u),
                       rest = mode == 0x018D9EB0u || (kneels && mode == 0x018D9D90u) || (flat && mode == 0x018D9DD8u);
            // (the game lets a strike land only once its own drawing back is done: struck 11 frames after, 2 hits of
            // 15; 14 frames after, 9 of 9; 18, 8 of 8 - runs hs6. So a strike is sent from 16 frames on.)
            w.backFrames = back ? w.backFrames + 1 : 0;
            const bool ready = back && w.backFrames >= 16;
            // (STAB_TRIGGER: the raise counts only with the right trigger held. In the session of 2026-12-19 the hand
            // "went up" 24 times in 160 s of holding on, every one a reach for the next hold or for the holster - none
            // over the eyes - and 7 of them stabbed. The trigger is kept from the game while it means this.)
            // (crouched it is always the trigger's: a hand held up there is mostly a reach for fur, and a sword drawn back
            // would keep him down on a colossus's back)
            // (STAB_FORWARD, asked for by a player at the third colossus's belly, 2026-12-23: "we need a way to stab horizontal".
            // The same stab of the game's, with a second way in and a second way out: the trigger held, the hand pulled back 20 cm
            // - or lying by the body as the trigger is squeezed - is the raise, and thrust forward 22 cm is the plunge. Measured in
            // the play space, not from the head: leaning in and out must not do it. Always with the trigger.)
            const bool forward = s.stabForward && swordOut && s.swing && !gripR && (holdMode(mode) || flat);
            const V3 at{st.hand.pos[0], st.hand.pos[1], st.hand.pos[2]};
            const bool wasOn = w.fwdOn; // (the frame it is let go in still counts: a trigger let go at the end of a thrust)
            if (!forward || drawn || st.hand.trigger < 0.35f)
                w.fwdOn = w.fwdNear = false;
            else if (!w.fwdOn && st.hand.trigger > 0.55f)
            {
                V3 hx, hy, hz;
                axesOf(Quat{hq[0], hq[1], hq[2], hq[3]}, hx, hy, hz);
                const V3 flat{-hz.x, 0.0, -hz.z};
                if (length(flat) > 0.2)
                    w.fwdWay = unit(flat);
                w.fwdOn = true, w.fwdFrom = at, w.fwdFront = w.fwdBack = 0.0;
                w.fwdNear = dot(hand, w.fwdWay) < 0.12 && hand.y < 0.0;
            }
            const double along = w.fwdOn || wasOn ? dot(at - w.fwdFrom, w.fwdWay) : 0.0;
            w.fwdFront = std::max(w.fwdFront, along);
            const bool pulled = w.fwdOn && hand.y < 0.05 && (w.fwdFront - along >= 0.20 || w.fwdNear);
            const bool needTrigger = s.stabTrigger || kneels || (w.stab == 1 && w.fwdOnly);
            // STAB_EASY, a player's wish, 2026-12-25: "make it so we don't have to hold our arm all the way up or out". The
            // trigger alone says a stab is meant, so with it held the moves are small: a fresh squeeze with the hand a bit up
            // (30 cm under the eyes or higher) or out (35 cm from the head's line, over the waist) wants the sword back at once,
            // or 15 cm up from anywhere; a quick jab of 15 cm down or forward strikes, as does letting the trigger go. Not
            // crouched (there it would keep him down). One squeeze starts one stab without a rise, never the next one too.
            // Never with the grip squeezed as well (the controller's own grip: gripR is false while the trigger is the stab's): that
            // is a whole hand closing to take hold. (The player's 157 raises in four logs were all with the grip open.)
            const bool easy = s.stabEasy && !kneels && hangs && !swimMode(mode) && st.hand.trigger > 0.55f && st.hand.grip < 0.35f;
            if (st.hand.trigger < 0.35f)
                w.easyFresh = true;
            // (0.12 s without the grip: a whole hand closed to take hold squeezes both, the trigger often first)
            w.easyFor = easy ? w.easyFor + dt : 0.0, w.easyLow = easy ? std::min(w.easyLow, hand.y) : hand.y;
            const bool easyHeld = easy && w.easyFresh && w.easyFor >= 0.12 && (hand.y > -0.30 || (std::hypot(hand.x, hand.z) > 0.35 && hand.y > -0.55));
            const bool trig = !needTrigger || st.hand.trigger > (w.stab == 1 ? 0.35f : 0.55f);
            g_takenStab = (needTrigger || forward) && swordOut && hangs && st.hand.trigger > 0.2f;
            applyTaken();
            // (the trigger let go with the sword back: the stab is made from where the hand is; let go before the
            // game drew it back: the raise is given up)
            const bool letGo = needTrigger && w.stab == 1 && back && !trig;
            const bool can = swordOut && s.swing && !gripR && (hangs || (s.stabAnywhere && gripL)) && (w.stab == 0 || trig || back);
            if (!can)
            {
                if (w.stab == 1 && hangs && w.told < 400u && ++w.told)
                    std::fprintf(stderr, "[vr-sword] game frame %llu: holding on, the raise is given up (%s)\n", static_cast<unsigned long long>(b.frames),
                                 gripR ? "the sword hand took hold" : !trig ? "the trigger let go before the sword was back" : "the sword is away");
                if (w.stab == 1 && w.told < 400u && hand.y - w.low >= 0.25 && !hangs && gripL)
                    ++w.refused[5];
                // (the gesture's own raise, or a quick stab still owed, is dropped here: STAB_UNDO, below)
                if ((w.stab == 1 || now < w.quickUntil) && w.stabAt >= 0)
                    w.undoUntil = now + 1.0;
                w.stab = 0, w.low = hand.y, w.fwdOnly = w.fwdArmed = false;
            }
            else if (w.stab == 0)
            {
                w.low = std::min(w.low, hand.y);
                if (pulled && now >= w.quickUntil)
                {
                    w.stab = 1, w.peak = hand.y, w.stabAt = -1.0, w.upAt = now, ++w.charges;
                    w.fwdOnly = w.fwdArmed = true, w.fwdNear = false, w.fwdBack = along, w.fwdRear = at;
                    say("holding on, the hand is pulled back with the trigger: the sword is wanted back");
                }
                else if (((hand.y - w.low >= 0.25 && hand.y > -0.25) || (easy && w.easyFor >= 0.12 && hand.y - w.easyLow >= 0.15) || easyHeld) && !zone)
                {
                    if (!trig)
                    {
                        // (counted, not acted on: a reach)
                        if (!w.reachTold && (w.reachTold = true) && ++w.reaches && w.told < 400u && ++w.told)
                            say("holding on, the hand went up without the trigger: a reach, no stab");
                    }
                    else
                    {
                    w.stab = 1, w.peak = hand.y, w.stabAt = -1.0, w.upAt = now, ++w.charges;
                    w.fwdOnly = w.fwdArmed = false, w.fwdFront = along, w.hasty = eager && now < w.quickUntil;
                    w.easyFresh = false, w.easyFrom = easyHeld ? hand.y : std::min(w.low, hand.y);
                    if (easy) // (a jab forward from here counts too)
                        w.fwdArmed = true, w.fwdBack = along, w.fwdRear = at;
                    say(easyHeld ? "holding on, the trigger is squeezed with the hand up or out: the sword is wanted back" : "holding on, the hand went up: the sword is wanted back");
                    }
                }
                else if (hand.y - w.low < 0.10)
                    w.reachTold = false;
            }
            else
            {
                w.peak = std::max(w.peak, hand.y), w.low = std::min(w.low, hand.y);
                // (pulled back and then raised: from there it is brought down like any other)
                if (w.fwdOnly && hand.y - w.low >= 0.25 && hand.y > -0.15)
                    w.fwdOnly = false, w.peak = hand.y;
                // (raised first and then pulled back, below the eyes: from there it is thrust)
                if (!w.fwdArmed && pulled)
                    w.fwdArmed = true, w.fwdBack = along, w.fwdRear = at;
                if (w.fwdArmed && along <= w.fwdBack)
                    w.fwdBack = along, w.fwdRear = at;
                // (forward more than up: a hand on its way up over the head goes forward as well)
                const double out = w.fwdArmed && (w.fwdOn || wasOn) ? along - w.fwdBack : 0.0;
                // (STAB_EASY: a short one, if it is quick: a hand that drifts while the charge grows is none. And only of a small raise: a hand
                // that went up 20 cm or more sinks back a little by itself, and is brought down all the way as before)
                const bool jab = s.stabEasy && !kneels && ready && !w.fwdOnly && w.peak - w.easyFrom < 0.20;
                const bool thrust = at.y - w.fwdRear.y < out * 0.8 && ((out >= 0.22 && hand.y < 0.10) || (jab && out >= 0.15 && dot(vh, w.fwdWay) > 0.9));
                // (without the trigger rule a hand going up is as a rule a reach for the next hold: the sword is drawn
                // back only once the hand has stayed up open for 0.4 s. In the player's log above it had taken hold
                // 8 to 23 frames after nearly every rise. A quick raise and plunge is still a quick stab, below.)
                // (the trigger held says the same at once, also with the trigger rule off; so does a stab just lost to a shake)
                const bool stayed = needTrigger || w.hasty || st.hand.trigger > 0.55f || now - w.upAt >= s.stabWait;
                if (!back && (rest || !hangs) && stayed && now - w.stabAt >= 0.25)
                {
                    native_vr::pressButtons(native_vr::kSquare, 0.10);
                    w.stabAt = now, ++w.asks;
                    if (w.asks <= 60u)
                        say("the hand is up and he holds on at rest: Square (the sword back)");
                }
                if (back && !w.wasBack)
                    w.backAt = now, native_vr::pulse(1, 0.5f, 0.05);
                // (the charge: a tick four times a second, stronger as it grows over two seconds)
                if (back && static_cast<int>((now - w.backAt) * 4.0) != w.tick)
                    w.tick = static_cast<int>((now - w.backAt) * 4.0), native_vr::pulse(1, static_cast<float>(std::clamp(0.15 + (now - w.backAt) * 0.35, 0.15, 0.85)), 0.03);
                // STAB_EAGER, from a player's log of the fourth colossus, 2026-12-23: it shakes him every second or so, the calm
                // between lasts 19 to 63 frames, 16 of them go for the sword to be back, and 6 of his 16 lost plunges passed the
                // 30 cm only 4 to 11 frames after the shake had begun. So with the sword back a hand on its way down fast strikes
                // from 12 cm on. (Not without: that may be a reach down for a hold.)
                const bool plunge = !w.fwdOnly && (w.peak - hand.y >= 0.30 || (eager && ready && w.peak - hand.y >= 0.12 && vh.y < -1.2) || (jab && w.peak - hand.y >= 0.15 && vh.y < -0.9));
                // (let go with the hand still back, no thrust begun: given up, and the game's sword is lowered: STAB_UNDO)
                if (letGo && w.fwdOnly && out < 0.08)
                {
                    w.undoUntil = now + 1.0, w.stab = 0, w.low = hand.y, w.fwdOnly = w.fwdArmed = false;
                    say("holding on, the trigger was let go with the hand still back: no stab");
                }
                else if (plunge || thrust || letGo)
                {
                    if (thrust && ++w.thrusts && w.told < 400u)
                        say("holding on, the hand was thrust forward");
                    if (ready)
                    {
                        native_vr::pressButtons(native_vr::kSquare, 0.10);
                        g_strikeUntil = b.frames + 3u;
                        ++w.stabs, w.lockUntil = now + 0.5, w.quickUntil = 0; // (and none is owed any more)
                        native_vr::pulse(1, 0.9f, 0.08);
                        if (w.told < 400u && ++w.told)
                            std::fprintf(stderr, "[vr-sword] game frame %llu: holding on, the hand came down with the sword back for %.2f s: Square (the stab)\n",
                                         static_cast<unsigned long long>(b.frames), now - w.backAt);
                    }
                    else
                    {
                        // (the colossus shook the sword loose, or the hand was too quick for the game: the stab is
                        // owed for 1.6 s, and made as a quick one as soon as he is at rest: in the log above the shakes were 61
                        // to 67 frames long, and the sword needs 17 more)
                        ++w.empty, w.quickUntil = now + (eager ? 1.6 : 1.2);
                        if (w.told < 400u && ++w.told)
                            std::fprintf(stderr, "[vr-sword] game frame %llu: holding on, the hand came down but the game's sword was not back (control mode %08x): a quick stab is owed\n",
                                         static_cast<unsigned long long>(b.frames), mode);
                    }
                    w.stab = 0, w.low = hand.y, w.fwdOnly = w.fwdArmed = false, w.fwdFront = along; // (the next pull back is counted from here)
                }
            }
            // (A hand raised again takes the owed stab's place, and the sword is drawn back for it at once: w.hasty. Kept and made
            // with the hand up it took the next stab's charge, and so every stab's after it: 5 pairs of runs sf, trigger held:
            // charge 25 on average before, 0 with it, for 2 blows more in 13.)
            if (can && w.stab == 0 && now < w.quickUntil)
            {
                if (back && !w.wasBack)
                    w.backAt = now;
                // (a press the game can tell from the one before: that one is let go at 0.10 s)
                if (ready && now - w.stabAt >= 0.17)
                {
                    native_vr::pressButtons(native_vr::kSquare, 0.10);
                    g_strikeUntil = b.frames + 3u;
                    ++w.stabs, ++w.quick, w.quickUntil = 0, w.lockUntil = now + 0.5, w.stabAt = now;
                    native_vr::pulse(1, 0.9f, 0.08);
                    if (w.told < 400u && ++w.told)
                        std::fprintf(stderr, "[vr-sword] game frame %llu: the quick stab owed: Square (the stab)\n", static_cast<unsigned long long>(b.frames));
                }
                else if (!back && rest && now - w.stabAt >= 0.25)
                    native_vr::pressButtons(native_vr::kSquare, 0.10), w.stabAt = now, ++w.asks;
            }
            else if (w.stab == 1 || !can)
                w.quickUntil = 0;
            // STAB_UNDO: the raise given up (the sword hand took hold, the trigger was let go) with the game's sword
            // already back. The game holds it there, and he climbs no more until the next shake: in a player's log of
            // 2026-12-21 for up to 512 frames, 7,798 in all against 7,664 hanging free ("you won't climb up at all no
            // matter where you are grabbing"). Cross is the game's own way out, in one frame, with no strike and no
            // leap [proven, runs un and stk]. Only a raise the gesture itself had begun is undone, within a second of its
            // being given up: a sword drawn back with the button (X) is the player's own and stays back.
            {
                static int left = 0;
                static uint64_t undone = 0;
                static bool ours = false;
                // (a Square sent just before the raise was dropped draws the sword back a few frames later: hence the second)
                ours = back ? ours || now < w.undoUntil : false;
                if (w.stab == 1)
                    ours = false, w.undoUntil = 0;
                // (an owed quick stab whose time ran out with the sword back)
                if (back && w.stab == 0 && w.quickUntil > 0 && now >= w.quickUntil && now - w.quickUntil < 0.2 && now >= w.lockUntil)
                    ours = true;
                // (not while he crouches: the sword goes down with the crouch's end, and Cross is his jump there)
                left = back && ours && !kneels && w.stab == 0 && now >= w.quickUntil && now >= w.lockUntil ? left + 1 : 0;
                // (tests, SOTC_VR_TEST_STAB_DROP=<n>: the raise counts as given up once the sword has been back for n frames)
                static const int dropAt = std::getenv("SOTC_VR_TEST_STAB_DROP") ? std::atoi(std::getenv("SOTC_VR_TEST_STAB_DROP")) : 0;
                if (dropAt > 0 && back && static_cast<int>(w.backFrames) >= dropAt)
                    left = static_cast<int>(w.backFrames) - dropAt + 1;
                if (s.stabUndo && left > 0 && left % 20 == 3)
                {
                    native_vr::pressButtons(native_vr::kCross, 0.05);
                    if (++undone <= 200u)
                        std::fprintf(stderr, "[vr-sword] game frame %llu: the raise was given up with the sword back: Cross, it is lowered again (%llu so far)\n",
                                     static_cast<unsigned long long>(b.frames), static_cast<unsigned long long>(undone));
                }
            }
            w.wasBack = back;
            // (every strike, how long it was and how he lay to the fur: one that ends after a frame or two never lands, and why is
            // not known: 25 in the logs of one player, in streaks, the sword back 36 to 52 frames)
            {
                static uint32_t was = 0;
                static uint64_t from = 0;
                static uint32_t told = 0;
                static int backFor = 0, waited = 0;
                static double lay[4] = {};
                const bool strikes = mode == 0x018D9F10u || mode == 0x018D9E08u;
                if (strikes && was != mode)
                {
                    from = b.frames, waited = backFor;
                    g_find.strikeMissed = g_find.strikeRefused = g_find.strikeTakes = g_find.strikeAsked = g_find.strikeFound = g_find.strikeWeak = 0u;
                    Gp own;
                    V3 pn, gx, gy, gz;
                    if (const Player q = player(); q.ok && gpTake(own, q.object + 0x90u + 0xC0u) && gpPlace(own, pn, gx, gy, gz))
                    {
                        const V3 n = unit(gy);
                        const auto from0 = [&](V3 at) { return dot(at - pn, n) * native_vr::worldScale(); };
                        lay[0] = from0(bonePos(q.matrices, 23u)), lay[1] = n.y, lay[2] = from0(q.root), lay[3] = from0(bonePos(q.matrices, 15u));
                    }
                    else
                        lay[0] = lay[1] = lay[2] = lay[3] = -9.0;
                }
                else if (!strikes && (was == 0x018D9F10u || was == 0x018D9E08u) && ++told <= 300u)
                    std::fprintf(stderr, "[vr-strike] game frame %llu: a strike of %d frames (%s fur), the sword back %d before; the fur's way out %.2f up; from the fur: his sword hand %.2f m, his hips %.2f, his left hand %.2f; the game's own line missed the fur in %u of %u frames, touched what takes no stab in %u, found for it in %u (fur in %u, a weak point in %u)\n",
                                 static_cast<unsigned long long>(b.frames), static_cast<int>(b.frames - from), was == 0x018D9F10u ? "standing" : "level", waited, lay[1], lay[0], lay[2], lay[3], g_find.strikeMissed, g_find.strikeAsked,
                                 g_find.strikeRefused, g_find.strikeFound, g_find.strikeTakes, g_find.strikeWeak);
                backFor = back ? static_cast<int>(w.backFrames) : backFor;
                was = mode;
            }
            if (static const bool tell = std::getenv("SOTC_VR_TEST_POWER") != nullptr; tell && (back || mode == 0x018D9F10u) && w.backFrames % 6 == 0)
                std::fprintf(stderr, "[vr-power] %d frames back (mode %04x): charge %.2f\n", static_cast<int>(w.backFrames), mode & 0xFFFFu, static_cast<double>(real(0x011E3EE8u)));
        }

        // ---- the swing ----
        // A swing is one fast move of the blade: from the moment its middle passes SWING_SPEED until it has been slow
        // for 60 ms. Within it the first frame that may count fires the attack, so the wind-up of a big swing (back
        // and up, behind the head) does not use the move up: the stroke that follows it counts. (In the player's first
        // session 33 of 72 fast moves were refused as "going back or up", their hands at 1 to 2.6 m/s: the wind-ups
        // of real arm swings, whose strokes were then never looked at.) A move that ends without having counted is
        // logged once, with the reason it had longest.
        if (speed < 1.0)
        {
            w.slowFor += dt;
            if (w.slowFor >= 0.06)
            {
                if (w.moving && !w.fired && w.why >= 0)
                {
                    static const char *const reason[5] = {"a fast move refused: the sword was just drawn or put away", "a fast move refused: the hand stayed at a holster or behind the head",
                                                          "a fast move refused: it only went back or up, not at anything", "a fast move refused: a grip is held or the sword is raised",
                                                          "a fast move refused: too soon after the last swing"};
                    ++w.refused[w.why];
                    if (w.told < 400u && ++w.told)
                        std::fprintf(stderr, "[vr-sword] game frame %llu: %s (at its fastest: hand %.2f %.2f %.2f from the head, blade's middle %.1f m/s, hand %.1f m/s; it lasted %.2f s)\n",
                                     static_cast<unsigned long long>(b.frames), reason[w.why], w.topHand.x, w.topHand.y, w.topHand.z, w.topSpeed, w.topHandSpeed, now - w.moveBegan);
                }
                w.moving = w.fired = false;
            }
        }
        else
            w.slowFor = 0;
        // (while he holds on a fast move of the blade is the stab's, never a swing)
        const uint32_t modeHere = raw32(raw32(kPlayerPointer) + 0x7E0u);
        const bool holding = holdMode(modeHere) || (s.stabCrouch && kneelMode(modeHere)) || (s.stabFlat && flatMode(modeHere)) || (gripL && !gripR);
        if (s.swing && (swordOut || stick) && !holding && (w.moving || speed >= s.swingSpeed))
        {
            // (waved to and fro without a rest it is one long move: it counts again once the game's swing, control mode 9a18, is over)
            if (stick && w.fired && modeHere != 0x018D9A18u && now >= w.lockUntil + 0.2)
                w.fired = false;
            if (!w.moving)
                w.moving = true, w.fired = false, w.why = -1, w.moveBegan = now, w.topSpeed = 0, std::fill(std::begin(w.whyFrames), std::end(w.whyFrames), 0);
            if (speed > w.topSpeed)
                w.topSpeed = speed, w.topHandSpeed = handSpeed, w.topHand = hand;
            // why not, if not: 0 just drawn, 1 the hand at a holster or behind the head, 2 on its way back (or straight
            // up without going forward), 3 a grip held or the sword raised, 4 too soon after the last
            const bool backward = back(v) > 0.35 * speed || (v.y > 0.8 * speed && back(v) > -0.15 * speed);
            const int why = drawn ? 0 : zone || back(hand) > 0.05 ? 1 : backward ? 2 : gripL || gripR || w.raised || now - w.raiseEnded < 0.3 ? 3 : now < w.lockUntil ? 4 : -1;
            if (why >= 0 && !w.fired)
            {
                if (++w.whyFrames[why] >= w.whyFrames[w.why < 0 ? why : w.why])
                    w.why = why;
            }
            else if (!w.fired && speed >= s.swingSpeed * 0.8 && !(stick && modeHere == 0x018D9A18u))
            {
                w.fired = true;
                faceBody();
                native_vr::pressButtons(native_vr::kSquare, 0.10);
                ++w.swings, w.lockUntil = now + 0.4;
                if (now - w.moveBegan > 0.05)
                    ++w.afterWindUp;
                w.stepFrom = p.root, w.stepFwd = b.drawnFwd, w.stepFrames = 30;
                native_vr::pulse(1, 0.5f, 0.05);
                char line[120];
                std::snprintf(line, sizeof line, "%s: Square (%.2f s into the move%s)", stick ? "the stick is waved" : "a swing", now - w.moveBegan, w.why >= 0 ? ", after its wind-up" : "");
                say(line);
            }
        }
        else if (!(swordOut || stick) || holding)
            w.moving = w.fired = false;
    }
    // The game's aim of a raised sword or a drawn bow (doit_nico_sight_on, each frame; f13 and f14 are the stick's
    // right and down). A TRIAL, off unless AIM_GAIN is set: the stick's inputs given in proportion to how far the
    // game's aim (sight + 640 + 584 the turn, + 644 the pitch) is from the hand's line. For the bow it does not work:
    // the game's turn goes to its own camera's target whatever f13 is (64.9 degrees after a half second draw with no
    // stick, run bow-3; 60.2 with the trial pushing full left, bow-2); only the pitch follows f14. So the bow's arrow
    // is sent along the hands at its launch instead (arrowHook), and the game's own sight, the orange mark, shows the
    // game's aim, not the arrow's. For the sword's light the trial has not been run.
    // Tests: SOTC_VR_TEST_SIGHT=x,y gives x for the first 60 frames of an aim and y for the next 60.
    void sightHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        g_ram = rdram;
        Sword &w = g_sword;
        Bow &bw = g_bow;
        const native_vr::Settings &s = native_vr::settings();
        const uint32_t sight = GPR_U32(ctx, 4);
        const uint32_t cfg = inRam(sight, 0x2A0u) && raw32(sight) != 0u ? raw32(sight + 8u) : 0u;
        const bool sword = cfg == kSightSword && w.aimOn && g_body.first, bow = cfg == kSightBow && bw.drawing && s.bowAim && g_body.first;
        static float test[2] = {0, 0};
        static const bool testing = std::getenv("SOTC_VR_TEST_SIGHT") && std::sscanf(std::getenv("SOTC_VR_TEST_SIGHT"), "%f,%f", &test[0], &test[1]) == 2;
        static uint64_t run = 0, lastFrame = 0;
        double yaw0 = 0, pitch0 = 0, ey = 0, ep = 0;
        if (sword || bow)
        {
            const V3 want = sword ? w.aim : bw.aim;
            run = g_body.frames - lastFrame > 2u ? 0u : run + 1u;
            lastFrame = g_body.frames;
            yaw0 = real(sight + 640u) + real(sight + 584u), pitch0 = real(sight + 644u);
            ey = wrapPi(std::atan2(want.x, want.z) - yaw0), ep = std::asin(std::clamp(want.y, -1.0, 1.0)) - pitch0;
            if (testing)
                ctx->f[13] = run < 60u ? test[0] : 0.0f, ctx->f[14] = run >= 60u && run < 120u ? test[1] : 0.0f;
            else if (s.aimGain > 0.0f)
            {
                ctx->f[13] = static_cast<float>(std::clamp(ey * s.aimGain, -1.0, 1.0));
                ctx->f[14] = static_cast<float>(std::clamp(-ep * s.aimGain, -1.0, 1.0));
            }
            ++(sword ? w.aimed : bw.aimed);
        }
        const float fx = ctx->f[13], fy = ctx->f[14];
        w.sightOriginal(rdram, ctx, runtime);
        if ((sword || bow) && (run % 30u == 29u || (testing && run % 10u == 9u)) && w.told < 400u && ++w.told)
            std::fprintf(stderr, "[vr-aim] %s, frame %llu of this aim: the hand's line is yaw %.1f pitch %.1f; the game's aim was yaw %.1f pitch %.1f (%.1f and %.1f short), is now yaw "
                                 "%.1f pitch %.1f after stick %.2f %.2f\n",
                         sword ? "the raised sword" : "the drawn bow", static_cast<unsigned long long>(run), (yaw0 + ey) * 180.0 / kPi, (pitch0 + ep) * 180.0 / kPi, yaw0 * 180.0 / kPi,
                         pitch0 * 180.0 / kPi, ey * 180.0 / kPi, ep * 180.0 / kPi, (real(sight + 640u) + real(sight + 584u)) * 180.0 / kPi, real(sight + 644u) * 180.0 / kPi, fx, fy);
    }
    // An arrow leaves the bow: its way and place are the hands'.
    void arrowHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        g_ram = rdram;
        Bow &w = g_bow;
        const uint32_t who = GPR_U32(ctx, 4), way = GPR_U32(ctx, 6), at = GPR_U32(ctx, 7);
        ++w.gameArrows;
        if (who == raw32(kPlayerPointer) && inRam(way, 16u) && inRam(at, 16u) && g_body.first)
        {
            const V3 game{real(way), real(way + 4u), real(way + 8u)}, place{real(at), real(at + 4u), real(at + 8u)};
            const bool byHand = (w.drawing || g_body.frames - w.releasedAt < 30u) && w.nocks > 0u && finite(w.aim) && length(w.aim) > 0.5;
            const bool mine = byHand && native_vr::settings().bowAim;
            if (byHand && g_shot.have && g_body.frames - g_shot.frame < 30u && native_vr::settings().bowArrow)
                w.aim = g_shot.way; // (as the arrow lay on the bow when the string was let go)
            const V3 from = byHand && g_shot.have && g_body.frames - g_shot.frame < 30u && native_vr::settings().bowArrow ? g_shot.rest : w.from + w.aim * 0.10;
            const bool placed = mine && finite(from) && length(from - place) < 1.5;
            const double apart = byHand ? std::acos(std::clamp(dot(unit(game), w.aim), -1.0, 1.0)) * 180.0 / kPi : 0.0;
            if (mine)
            {
                const float f[3] = {static_cast<float>(w.aim.x), static_cast<float>(w.aim.y), static_cast<float>(w.aim.z)};
                std::memcpy(g_ram + (way & 0x1FFFFFCu), f, 12);
                ++w.steered;
            }
            if (placed)
            {
                const float f[3] = {static_cast<float>(from.x), static_cast<float>(from.y), static_cast<float>(from.z)};
                std::memcpy(g_ram + (at & 0x1FFFFFCu), f, 12);
            }
            if (byHand)
                w.offSum += apart, w.offMax = std::max(w.offMax, apart), ++w.offN;
            if (w.told < 200u && ++w.told)
                std::fprintf(stderr, "[vr-bow] game frame %llu: an arrow leaves. The game's way %.3f %.3f %.3f from %.2f %.2f %.2f; the hands' line %.3f %.3f %.3f from %.2f %.2f %.2f "
                                     "(%.1f deg from the game's, %.2f away): %s (drawn %.2f m)\n",
                             static_cast<unsigned long long>(g_body.frames), game.x, game.y, game.z, place.x, place.y, place.z, w.aim.x, w.aim.y, w.aim.z, from.x, from.y, from.z, apart,
                             length(from - place), !byHand ? "the game's own (not let go by the hand)" : !mine ? "the game's own (BOW_AIM off)" : placed ? "sent along the hands' line, from the bow hand" : "sent along the hands' line, from the game's place",
                             w.pull);
        }
        bowProbe("an arrow leaves");
        w.arrowOriginal(rdram, ctx, runtime);
    }
    // ---- what the bow's mark and the sword's light aim at (AIM_MARK, SWORD_LIGHT) ----
    // One point of the game's serves both: sprWeaponSetMarker(point, his place, shown), given each frame of an aim. The
    // game takes it from where its own hidden camera looks, so the mark floated with the head on the flat picture's
    // plane while arrows went along the hands, and the raised sword's light was judged (how far the point is from the
    // way to the colossus) by a camera the player never sees. Here the point is where the arrow's line, or the blade's,
    // meets something, asked of the game's own ray (the one its sight is made with), else as far as the weapon reaches.
    constexpr uint32_t kSetMarker = 0x01407568u, kMarkerShown = 0x01466EA0u, kClipRay = 0x0112D590u, kWeaponRange = 0x014075B8u, kLightPower = 0x01466C44u, kPower = 0x011E3EE8u;
    struct Marker
    {
        PS2Runtime::RecompiledFunction original = nullptr;
        V3 at;
        uint64_t frame = 0, bow = 0, sword = 0, hits = 0, lost = 0;
    } g_marker;
    double lookOff(V3 from, V3 way); // (tests) degrees from a way to the colossus's focus point, below 0: not known
    void markerHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        g_ram = rdram;
        Marker &k = g_marker;
        const native_vr::Settings &s = native_vr::settings();
        const uint32_t point = GPR_U32(ctx, 4), shown = GPR_U32(ctx, 6), work = point - 48u, sight = work + 400u;
        const Player p = player();
        const bool can = shown && g_body.first && p.ok && inRam(work, 0x4B0u);
        const bool bow = can && g_bow.drawing && s.bowAim && s.aimMark != 0 && raw32(kSelectWeapon) == 4u && (lineNow() || g_bow.aimHave);
        // (however it was raised: by the arm, the left trigger or a button of the game's)
        const bool sword = can && !bow && s.swordLight != 0 && raw32(kSelectWeapon) == 1u && raw32(sight) != 0u && raw32(sight + 8u) == kSightSword && g_arm[1].tracked;
        if (!bow && !sword)
        {
            native_vr::setAimMark(nullptr);
            // (tests, with SWORD_LIGHT=0: the light as the game itself judges it)
            static const bool old = std::getenv("SOTC_VR_TEST_MARK") != nullptr;
            if (old && shown && inRam(point, 16u) && p.ok && g_body.frames % 10u == 0u && raw32(kSelectWeapon) == 1u)
            {
                const V3 hand = bonePos(p.matrices, 24u), at{real(point), real(point + 4u), real(point + 8u)};
                std::fprintf(stderr, "[vr-mark] game frame %llu: the game's own point; the light's strength %.2f, that point %.0f deg from the colossus, the blade %.0f\n", static_cast<unsigned long long>(g_body.frames),
                             real(kLightPower), lookOff(hand, unit(at - hand)), lookOff(hand, g_sword.aim));
            }
            // The bow out and the string not held: the game shows its own mark all the same, and it goes with the head ("you can
            // still see the old aiming reticle and it still moves around with your head", a player, 2026-12-24). It is left out,
            // but for a draw made with the button: there the arrow does go by the game's mark. (MARK_REST=1: drawn as before)
            const uint32_t weapon = raw32(kSelectWeapon), mode = p.ok ? raw32(p.object + 0x7E0u) : 0u;
            const bool byButton = bowDrawn(mode) && !g_bow.drawing && g_body.frames - g_bow.releasedAt > 30u;
            static const bool keepOld = std::getenv("SOTC_VR_MARK_REST") && std::atoi(std::getenv("SOTC_VR_MARK_REST")) == 1;
            const bool hide = can && weapon == 4u && s.bowAim && s.aimMark != 0 && !byButton && !keepOld;
            k.original(rdram, ctx, runtime);
            if (shown)
            {
                static uint64_t told = 0, n = 0;
                static uint32_t was = ~0u;
                const uint32_t now = (weapon << 1) | (hide ? 1u : 0u);
                if ((now != was || ++n % 300u == 0u) && told < 60u && ++told)
                    std::fprintf(stderr, "[vr-mark] game frame %llu: the game shows its own mark (weapon %u, control mode %08x, first person %d, string held %d): %s\n", static_cast<unsigned long long>(g_body.frames),
                                 weapon, mode, g_body.first ? 1 : 0, g_bow.drawing ? 1 : 0, hide ? "left out" : "drawn");
                was = now;
            }
            if (hide)
            {
                const uint32_t none = 0u;
                std::memcpy(g_ram + (kMarkerShown & 0x1FFFFFCu), &none, 4);
            }
            return;
        }
        V3 from, way;
        if (bow)
            from = lineNow() ? g_line.rest : g_bow.from, way = lineNow() ? g_line.way : g_bow.aim;
        else
        {
            from = bonePos(p.matrices, 24u), way = handAsk(g_arm[1].hand, kArm[1].side, V3{}).handle;
            float hp[3], hq[4];
            if (native_vr::headPose(hp, hq))
            {
                V3 X, Y, Z;
                axesOf(Quat{hq[0], hq[1], hq[2], hq[3]}, X, Y, Z);
                const float f[3] = {static_cast<float>(-Z.x), static_cast<float>(-Z.y), static_cast<float>(-Z.z)};
                const V3 looks = unit(playToWorld(f));
                if (s.swordLight == 2)
                    way = looks, from = playOrigin(p) + playToWorld(hp) * (1.0 / native_vr::worldScale());
                else if (constexpr double steep = 0.5; way.y > steep)
                {
                    // (a sword held up is held steeply, 60 degrees and more in a player's video, and a blade that points
                    // at the sky points at no colossus. Past 30 degrees up it counts by where it leans: its height goes
                    // on at a quarter of the pace, and close to upright, where it leans nowhere, the way he looks helps)
                    const double p0 = std::asin(steep), up = p0 + (std::asin(std::min(way.y, 1.0)) - p0) * 0.25;
                    const V3 lean = V3{way.x, 0, way.z} + level(looks) * (0.3 * std::clamp((way.y - 0.8) / 0.2, 0.0, 1.0));
                    if (length(lean) > 1e-3)
                        way = unit(lean) * std::cos(up) + kUp * std::sin(up);
                }
            }
        }
        const uint32_t sp = (GPR_U32(ctx, 29) - 0x200u) & ~15u, res = sp + 0x40u, a = sp + 0x100u, b = sp + 0x110u;
        if (!finite(from) || !finite(way) || length(way) < 0.5 || !inRam(sp - 0x1000u, 0x1200u) || !runtime->hasFunction(kClipRay) || !runtime->hasFunction(kWeaponRange))
        {
            native_vr::setAimMark(nullptr);
            return k.original(rdram, ctx, runtime);
        }
        double range = 100.0;
        {
            R5900Context own = *ctx;
            SET_GPR_U32(&own, 29, sp);
            if (guestCall(rdram, own, runtime, kWeaponRange) && std::isfinite(own.f[0]) && own.f[0] > 1.0f)
                range = own.f[0];
        }
        V3 to = from + way * range;
        const auto put = [](uint32_t at, V3 v)
        {
            const float f[4] = {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z), 1.0f};
            std::memcpy(g_ram + (at & 0x1FFFFFCu), f, 16);
        };
        uint32_t horse = 0u; // (the horse he rides, if any, as the game's own sight gives it: the ray passes him)
        if (constexpr uint32_t ridden = 0x013437B8u; runtime->hasFunction(ridden))
        {
            R5900Context ask = *ctx;
            SET_GPR_U32(&ask, 29, sp);
            SET_GPR_U32(&ask, 4, raw32(sight + 4u));
            if (guestCall(rdram, ask, runtime, ridden))
                horse = GPR_U32(&ask, 2);
        }
        bool hit = false;
        const auto ray = [&](V3 p0, V3 p1) // does anything lie between the two? (`to`: where)
        {
            put(a, p0), put(b, p1);
            std::memset(g_ram + (res & 0x1FFFFFCu), 0, 0xA0u);
            std::memcpy(g_ram + (sp & 0x1FFFFFCu), &horse, 4);
            R5900Context own = *ctx;
            SET_GPR_U32(&own, 29, sp);
            SET_GPR_U32(&own, 4, res);
            SET_GPR_U32(&own, 5, a);
            SET_GPR_U32(&own, 6, b);
            SET_GPR_U32(&own, 7, raw32(sight + 8u));
            SET_GPR_U32(&own, 8, 0x01128818u);
            SET_GPR_U32(&own, 9, 0u);
            SET_GPR_U32(&own, 10, 0u);
            SET_GPR_U32(&own, 11, 0x01123650u);
            if (!guestCall(rdram, own, runtime, kClipRay))
                return ++k.lost, false;
            const V3 at{real(res + 64u), real(res + 68u), real(res + 72u)};
            if (GPR_U32(&own, 2) != 1u || !finite(at) || length(at - p0) > length(p1 - p0) * 1.01 + 0.01)
                return false;
            to = at;
            return true;
        };
        // An arrow flies straight only as far as it was drawn: past the reach times the cube of the draw's strength (the
        // game's power, 0 to 1, full after about a second and a half) it falls, 14.7 m/s2 at some 54 m/s (the game's own
        // numbers, its arrow routine 0x0136B710, and its flights in runs f1, f2 and rb). The mark follows that way, so
        // it comes up from below as the bow is drawn and stands still when the draw is full.
        const double power = std::clamp(real(kPower) / 100.0, 0.0, 1.0), straight = bow ? range * power * power * power : range;
        const auto along = [&](double d)
        {
            const double t = std::max(0.0, d - straight) / 54.0;
            return from + way * d - kUp * (0.5 * 14.7 * t * t);
        };
        double d0 = 0.3;
        const double first = std::clamp(straight, 1.0, range);
        hit = ray(along(d0), along(first));
        for (int i = 1; !hit && first < range && i <= 6; ++i)
        {
            d0 = first + (range - first) * (i - 1) / 6.0;
            hit = ray(along(d0), along(first + (range - first) * i / 6.0));
        }
        if (!hit)
            to = along(range);
        const V3 game{real(point), real(point + 4u), real(point + 8u)};
        put(point, to);
        k.at = to, k.frame = g_body.frames, ++(bow ? k.bow : k.sword), k.hits += hit;
        k.original(rdram, ctx, runtime);
        // (the game's own mark is not drawn: it would float before the head on the flat picture's plane)
        const uint32_t off = 0u;
        static const bool keepFlag = std::getenv("SOTC_VR_TEST_MARK_KEEP") != nullptr; // (tests: it is)
        if (!keepFlag)
            std::memcpy(g_ram + (kMarkerShown & 0x1FFFFFCu), &off, 4);
        if (bow && s.aimMark == 1)
        {
            const V3 d = (to - playOrigin(p)) * native_vr::worldScale();
            const float m[3] = {static_cast<float>(dot(d, right(g_body.fwd))), static_cast<float>(dot(d, kUp)), static_cast<float>(-dot(d, g_body.fwd))};
            native_vr::setAimMark(m);
        }
        else
            native_vr::setAimMark(nullptr);
        static const bool each = std::getenv("SOTC_VR_TEST_MARK") != nullptr;
        static uint64_t told = 0;
        if ((each && g_body.frames % 10u == 0u) || ((k.bow + k.sword) % 90u == 1u && told < 200u && ++told))
            std::fprintf(stderr, "[vr-mark] game frame %llu: %s aims from %.2f %.2f %.2f along %.3f %.3f %.3f: %s %.1f away at %.2f %.2f %.2f (reach %.0f); the game's own point was %.2f %.2f %.2f, %.0f deg from it; "
                                 "the string hand's fingers are %.3f from the arrow's end; drawn %.0f %%; the light's strength %.2f, %.0f deg from the colossus (-1: not known)\n",
                         static_cast<unsigned long long>(g_body.frames), bow ? "the bow" : s.swordLight == 2 ? "the look" : "the blade", from.x, from.y, from.z, way.x, way.y, way.z, hit ? "something" : "nothing, so a point",
                         length(to - from), to.x, to.y, to.z, range, game.x, game.y, game.z, std::acos(std::clamp(dot(unit(game - from), way), -1.0, 1.0)) * 180.0 / kPi, bow ? g_line.side : 0.0, power * 100.0, real(kLightPower),
                         lookOff(from, way));
    }
    void bowStartCount(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        ++g_bow.gameDraws;
        g_bow.startOriginal(rdram, ctx, runtime);
    }
    void attackCount(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        ++g_sword.gameAttacks;
        g_sword.attackOriginal(rdram, ctx, runtime);
    }
    // What the game itself does with a stab, by its script's own calls (their names are the game's): counted and
    // logged, so that a session's log says whether a stab landed and how hard.
    struct Seen
    {
        uint32_t fn;
        const char *name;
        PS2Runtime::RecompiledFunction original = nullptr;
        uint64_t n = 0;
    } g_seen[] = {{0x013B6390u, "SendDamageStart"}, {0x013B63B0u, "SendDamageEnd"}, {0x013B63D0u, "SendDamage"}, {0x013B63F0u, "SendDamageLater"},
                  {0x013B6410u, "SendDeathDamageLater"}, {0x013B6470u, "SwordHitSound"}, {0x013B6490u, "SwordHitSoundMiddle"}, {0x013B64B0u, "SwordHitSoundLarge"},
                  {0x013B6450u, "SwordDeathHitSound"}, {0x013B64F0u, "FullPower"},
                  // (asked about only near a strike: see seenHook)
                  {0x014502E0u, "AttackCancelForTwoBoneRay"}, {0x01450470u, "AttackCancelForOneBoneRay"}, {0x013B5658u, "getPlayerWeaponHitAttr"}, {0x0134C258u, "GetCharacterAttackedFlag"},
                  {0x013D5430u, "AI_CheckDamage_Sword"}, {0x010CC8C0u, "SendCharaAttackMsg"}, {0x0134C110u, "SendAttackMailToVCol"}, {0x013B5678u, "player_SetGripDamage"},
                  {0x014563D8u, "SCRConditionAttacked"}, {0x013FA628u, "startAttackEffect"}, {0x0134C280u, "GetCharacterAttackedGPAttr"}, {0x013B53B0u, "getPlayerLastAttrStatus"}};
    // The blow itself, a little after SendDamageLater (the routine that call hands on, 0x013B3A08): it takes the game's
    // charge (0x011E3EE8, 0 to 100) as the blow's strength, after setting it to 0 if what the sword is in cannot be cut
    // (the surface's attribute without its bit 3). STAB_POWER: a stab made by hand strikes with at least that much.
    constexpr uint32_t kBlow = 0x013B3A08u, kAttackPower = 0x011E3EE8u, kResetPower = 0x01358788u;
    PS2Runtime::RecompiledFunction g_blowOriginal = nullptr, g_resetOriginal = nullptr;
    bool g_inBlow = false, g_blowUncut = false;
    void resetPowerHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        g_blowUncut = g_blowUncut || g_inBlow;
        g_resetOriginal(rdram, ctx, runtime);
    }
    void blowHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        g_ram = rdram;
        const float had = static_cast<float>(real(kAttackPower)), least = holdMode(raw32(raw32(kPlayerPointer) + 0x7E0u)) || (native_vr::settings().stabFlat && flatMode(raw32(raw32(kPlayerPointer) + 0x7E0u))) ? native_vr::settings().stabPower : 0.0f; // (only while he holds on)
        const float used = std::isfinite(had) ? std::max(had, least) : least;
        if (used != had)
            std::memcpy(g_ram + (kAttackPower & 0x1FFFFFCu), &used, 4);
        g_inBlow = true, g_blowUncut = false;
        g_blowOriginal(rdram, ctx, runtime);
        g_inBlow = false;
        static uint64_t n = 0;
        if (++n <= 400u)
            std::fprintf(stderr, "[vr-sword] game frame %llu: the blow (its %llu): charge %.1f of 100, struck with %.1f%s\n", static_cast<unsigned long long>(g_body.frames),
                         static_cast<unsigned long long>(n), had, used, g_blowUncut ? "; the sword is in something that cannot be cut: no strength left" : "");
    }
    template <int I>
    void seenHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        Seen &e = g_seen[I];
        if (I >= 10)
        {
            // (the questions the game asks round a strike: logged with their answers while the sword is back or strikes)
            const uint32_t mode = raw32(raw32(kPlayerPointer) + 0x7E0u);
            const uint32_t a0 = static_cast<uint32_t>(GPR_U32(ctx, 4));
            e.original(rdram, ctx, runtime);
            static const bool asked = std::getenv("SOTC_VR_TEST_SEEN") != nullptr; // (tests: off unless asked for)
            if (asked && (mode == 0x018D9F10u || mode == 0x018D9EF8u) && ++e.n <= 60u)
                std::fprintf(stderr, "[vr-sword] game frame %llu: the game's %s(%08x) gave %08x (its %llu; control mode %08x)\n", static_cast<unsigned long long>(g_body.frames), e.name, a0,
                             static_cast<uint32_t>(GPR_U32(ctx, 2)), static_cast<unsigned long long>(e.n), mode);
            return;
        }
        if (++e.n <= 400u)
            std::fprintf(stderr, "[vr-sword] game frame %llu: the game's %s (its %llu; control mode %08x)\n", static_cast<unsigned long long>(g_body.frames), e.name,
                         static_cast<unsigned long long>(e.n), raw32(raw32(kPlayerPointer) + 0x7E0u));
        e.original(rdram, ctx, runtime);
    }
    // The game's own save script: bootMemoryCardSaveScript (0x013A3FC8) sets this word to 1, starts the memory card
    // save script and waits a frame at a time until it is done, then sets it to 0 (read from the port's recompiled
    // routine). Its NoBlock twin, which the game's scripts start (mc_save_scr_begin), clears it at once: the count
    // below is what holds then. SOTC_VR_TEST_DIALOG=<from>:<to> (vblanks) makes it seem so (tests);
    // SOTC_VR_TEST_MCSAVE=<vblank> starts the game's own save (frameInitHook).
    constexpr uint32_t kSaveScriptRunning = 0x01466780u;
    // The game's "controller alert off" count (controllerAlertDisable, 0x0137E828, adds or takes one): the memory card
    // save script raises it as it begins and lowers it as it ends, so it is above 0 for as long as its questions are
    // up, whichever way the save was started. [proven headless, run mcwatch: 0 in play, 1 from the save's start (the
    // NoBlock one, as a shrine's script starts it) until its box closed on No, 0 after]
    constexpr uint32_t kAlertOff = 0x014664E8u;
    void gameDialogStep()
    {
        static const char *test = std::getenv("SOTC_VR_TEST_DIALOG");
        static long from = -1, to = -1;
        if (test && from < 0)
            std::sscanf(test, "%ld:%ld", &from, &to);
        const uint64_t vb = ps2_stats::vblanks.load(std::memory_order_relaxed);
        const bool running = (g_ram && (raw32(kSaveScriptRunning) != 0u || static_cast<int32_t>(raw32(kAlertOff)) > 0)) || (from >= 0 && vb >= static_cast<uint64_t>(from) && vb < static_cast<uint64_t>(to));
        const bool on = running && native_vr::settings().dialogPad;
        static bool was = false;
        static unsigned told = 0;
        if (running != was && told < 40u)
        {
            ++told;
            std::fprintf(stderr, "[vr-pad] game frame %llu: the game's save script %s%s\n", static_cast<unsigned long long>(g_body.frames),
                         running ? "runs: the pad is the game's own until it ends" : "has ended: the pad is the first-person one again",
                         running && !on ? " (no: DIALOG_PAD is off)" : "");
        }
        was = running;
        native_vr::setGameDialog(on);
    }
    void chargeCount(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        g_ram = rdram;
        if (++g_sword.gameCharges <= 40u)
            std::fprintf(stderr, "[vr-sword] the game began the charge of a stab (its %llu; asked for by the hand %llu times; control mode %08x)\n",
                         static_cast<unsigned long long>(g_sword.gameCharges), static_cast<unsigned long long>(g_sword.charges),
                         inRam(raw32(kPlayerPointer), 0xA00u) ? raw32(raw32(kPlayerPointer) + 0x7E0u) : 0u);
        g_sword.chargeOriginal(rdram, ctx, runtime);
    }
    // ---- STAB_FIND: a stab whose line misses the fur finds the fur he holds ----
    // While the sword is back and in the strike the game asks each frame whether the line from the sword (OptBone_sword) to the
    // point of the blow (OptBone_hit) touches a surface (0x013B08B0, by _SCRGetCollisionTwoBoneRay). Touched: "attack succeeded"
    // (key 11), and the blow goes to that very surface, a weak point or not. Nothing touched: no key, and the strike ends after
    // one frame with no blow. Touched, but a surface that takes no stab (bare hide, stone): "attack failed" (key 9), no blow.
    // One-frame strikes were 14 of a player's 35 at the tenth colossus (2026-12-24). So when the game's own line touches nothing
    // or a surface the game would refuse, the fur is looked for straight through the surface he holds: under his sword hand, his
    // chest, between the two, and around the hand; the first that is a weak point, else the first that takes a stab (else, for
    // a line that touched nothing, the first that is there). The answer is the game's own kind of answer.
    constexpr uint32_t kTwoBoneRay = 0x0137BB00u, kStabAsk = 0x013B092Cu, kWeakIndex = 0x01378D00u, kGeoAttr = 0x010C1F68u, kGeoObject = 0x011329C0u, kFirstObj = 0x0137C348u;
    constexpr uint64_t kWeakBits = 0x00C0000000000000ull; // (the two bits of a surface's code that say weak point, as at 0x013FBC60)
    // (which surfaces take a stab: the game's own rule, 0x013B0940 to 0x013B0978)
    bool takesStab(uint64_t attr) { return (attr & 8u) != 0u || (attr & 0x7C00u) == 0x2000u || (attr & 0x7C00u) == 0x3800u || (attr & (0xFE00ull << 38)) == (0x9000ull << 38); }
    bool stabMode(uint32_t m) { return m == 0x018D9EF8u || m == 0x018D9F10u || m == 0x018D9DF0u || m == 0x018D9E08u; }
    bool g_badTouch = false; // (tests, SOTC_VR_TEST_FIND_MISS=2: the game is to read the surface its line touched as bare hide)
    PS2Runtime::RecompiledFunction g_geoAttrOriginal = nullptr;
    void geoAttrHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const bool lie = g_badTouch && GPR_U32(ctx, 31) == 0x013B093Cu;
        g_geoAttrOriginal(rdram, ctx, runtime);
        if (lie && ctx->pc == 0x013B093Cu)
            SET_GPR_U64(ctx, 2, 0x403ull), g_badTouch = false;
    }
    void twoBoneRayHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        g_ram = rdram;
        StabFind &f = g_find;
        const uint32_t him = raw32(kPlayerPointer), ra = GPR_U32(ctx, 31);
        // (the blow itself lands up to four frames after the strike, when he is back in the mode of holding on: the line is asked
        // for there too, and a miss there loses the blow like one before it - ct3, frame 1062, 2026-12-24)
        bool his = ra == kStabAsk && GPR_U32(ctx, 8) == him && inRam(him, 0xA00u);
        if (his)
        {
            const uint32_t mode = raw32(him + 0x7E0u);
            if (mode == 0x018D9F10u || mode == 0x018D9E08u)
                f.struckAt = g_body.frames;
            his = stabMode(mode) || ((mode == 0x018D9EB0u || mode == 0x018D9DD8u) && f.struckAt != 0u && g_body.frames - f.struckAt <= 6u);
        }
        if (!his)
            return f.original(rdram, ctx, runtime);
        const R5900Context asked = *ctx;
        const uint32_t geo = GPR_U32(ctx, 4), filter = GPR_U32(ctx, 7), callback = GPR_U32(ctx, 9), arg = GPR_U32(ctx, 10), sp = GPR_U32(ctx, 29);
        f.original(rdram, ctx, runtime);
        if ((ctx->pc != ra || GPR_U32(ctx, 29) != sp) && !guestFinish(rdram, *ctx, runtime, ra, sp, 6000, g_cuts.steps)) // (cut short by the scheduler: run on to its end here)
            return;
        ++f.asked, ++f.strikeAsked;
        static const int force = std::getenv("SOTC_VR_TEST_FIND_MISS") ? std::atoi(std::getenv("SOTC_VR_TEST_FIND_MISS")) : 0; // (tests, 1: the game's own line never touches the fur; 2: what it touches takes no stab)
        if (force == 1)
            SET_GPR_U32(ctx, 2, 0u);
        g_badTouch = force == 2 && GPR_U32(ctx, 2) != 0u;
        const bool touched = GPR_U32(ctx, 2) != 0u;
        const uint32_t res = sp - 0x400u, a = sp - 0x420u, b = sp - 0x430u, low = sp - 0x600u;
        const auto ask = [&](uint32_t fn, uint64_t a0, uint32_t a1, uint64_t &out)
        {
            R5900Context c = asked;
            SET_GPR_U32(&c, 29, low);
            SET_GPR_U64(&c, 4, a0);
            SET_GPR_U32(&c, 5, a1);
            const bool ok = runtime->hasFunction(fn) && guestCall(rdram, c, runtime, fn);
            out = GPR_U64(&c, 2);
            return ok;
        };
        if (touched)
        {
            uint64_t attr = 0;
            if (!inRam(low - 0x800u, 0xE00u) || !ask(kGeoAttr, geo, 0u, attr) || (takesStab(attr) && !g_badTouch))
                return;
            ++f.refused, ++f.strikeRefused;
        }
        else
            ++f.missed, ++f.strikeMissed;
        R5900Context mine = asked; // (for the place of the surface he holds: outside the mod's own step there is no context for it)
        struct Lend
        {
            R5900Context *ctx = g_guestCtx;
            PS2Runtime *rt = g_guestRt;
            ~Lend() { g_guestCtx = ctx, g_guestRt = rt; }
        } lend;
        g_guestCtx = &mine, g_guestRt = runtime;
        const Player p = player();
        Gp own;
        V3 at, X, Y, Z;
        static const bool tell = std::getenv("SOTC_VR_TEST_FIND") != nullptr; // (tests: every line asked for)
        if (tell)
            std::fprintf(stderr, "[vr-find] game frame %llu: %s; first person %d, him %d, stack %d, geo %08x %d, clip %d, own %d\n", static_cast<unsigned long long>(g_body.frames), touched ? "touched what takes no stab" : "missed", g_body.first ? 1 : 0, p.ok ? 1 : 0,
                         inRam(sp - 0x1000u, 0x1200u) ? 1 : 0, geo, inRam(geo, 0x50u) ? 1 : 0, runtime->hasFunction(kClipRay) ? 1 : 0, gpTake(own, him + 0x90u + 0xC0u) ? (gpPlace(own, at, X, Y, Z) ? 2 : 1) : 0);
        if (!native_vr::settings().stabFind || !g_body.first || !p.ok || !inRam(sp - 0x1000u, 0x1200u) || !inRam(geo, 0x50u) || !runtime->hasFunction(kClipRay) || !gpTake(own, him + 0x90u + 0xC0u) || !gpPlace(own, at, X, Y, Z))
            return;
        const auto put = [](uint32_t to, V3 v)
        {
            const float q[4] = {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z), 1.0f};
            std::memcpy(g_ram + (to & 0x1FFFFFCu), q, 16);
        };
        const V3 n = unit(Y), hand = bonePos(p.matrices, kArm[1].wrist), chest = p.root;
        const V3 tx = unit(X - n * dot(X, n)), tz = unit(Z - n * dot(Z, n));
        const V3 tries[] = {hand, (hand + chest) * 0.5, chest, hand + tx * 0.25, hand - tx * 0.25, hand + tz * 0.25, hand - tz * 0.25};
        uint8_t best[0x40];
        int have = 0; // 1 something, 2 a surface that takes a stab, 3 a weak point
        uint64_t boss = 0;
        if (!ask(kFirstObj, 0x01465908u, 0u, boss)) // (the colossus, asked for as the game's own rule does)
            boss = 0;
        if (static bool once = false; tell && !once && boss != 0u)
        {
            uint64_t one = 0, two = 0;
            once = true;
            const bool ok = ask(kWeakIndex, 0x0040000000000000ull, static_cast<uint32_t>(boss), one) && ask(kWeakIndex, 0x0080000000000000ull, static_cast<uint32_t>(boss), two);
            std::fprintf(stderr, "[vr-find] the game's weak point for code 1: %d, for code 2: %d (asked %d)\n", static_cast<int32_t>(one), static_cast<int32_t>(two), ok ? 1 : 0);
        }
        for (const V3 &t : tries)
        {
            const V3 over = t - n * dot(t - at, n); // (on the plane of the surface he holds, by where he holds it)
            if (!finite(over))
                continue;
            put(a, over + n * 0.6), put(b, over - n * 0.8);
            std::memset(g_ram + (res & 0x1FFFFFCu), 0, 0x100u);
            std::memcpy(g_ram + (low & 0x1FFFFFCu), &arg, 4);
            R5900Context c = asked;
            SET_GPR_U32(&c, 29, low);
            SET_GPR_U32(&c, 4, res);
            SET_GPR_U32(&c, 5, a);
            SET_GPR_U32(&c, 6, b);
            SET_GPR_U32(&c, 7, filter);
            SET_GPR_U32(&c, 8, 0u);
            SET_GPR_U32(&c, 9, 0u);
            SET_GPR_U32(&c, 10, 0u);
            SET_GPR_U32(&c, 11, callback);
            const bool ran = guestCall(rdram, c, runtime, kClipRay);
            if (tell)
                std::fprintf(stderr, "[vr-find]   from the fur: hand %.2f, chest %.2f; asked %.2f %.2f %.2f along %.2f %.2f %.2f: ran %d, answer %u\n", dot(hand - at, n), dot(chest - at, n), over.x, over.y, over.z, n.x, n.y, n.z,
                             ran ? 1 : 0, GPR_U32(&c, 2));
            if (!ran || GPR_U32(&c, 2) == 0u)
                continue;
            uint64_t attr = 0, thing = 0, index = ~0ull;
            const bool read = ask(kGeoAttr, res, 0u, attr), takes = read && takesStab(attr);
            const bool spot = takes && (attr & kWeakBits) != 0u && boss != 0u && ask(kGeoObject, res, 0u, thing) && static_cast<uint32_t>(thing) == static_cast<uint32_t>(boss) &&
                              ask(kWeakIndex, attr & kWeakBits, static_cast<uint32_t>(thing), index) && static_cast<int32_t>(index) >= 0;
            const int worth = spot ? 3 : takes ? 2 : 1;
            if (tell)
                std::fprintf(stderr, "[vr-find]     it touched %08x (the colossus %08x), its surface %016llx, weak point %d, worth %d\n", static_cast<uint32_t>(thing), static_cast<uint32_t>(boss), static_cast<unsigned long long>(attr), static_cast<int32_t>(index), worth);
            if (worth > have)
                std::memcpy(best, g_ram + (res & 0x1FFFFFFu), sizeof best), have = worth;
            if (have == 3)
                break;
        }
        if (have < (touched ? 2 : 1)) // (nothing better than the game's own answer: that stands)
            return;
        std::memcpy(g_ram + (geo & 0x1FFFFFFu), best, sizeof best);
        SET_GPR_U32(ctx, 2, 1u);
        g_badTouch = false;
        ++f.found, ++f.strikeFound, f.weak += have == 3, f.strikeWeak += have == 3, f.strikeTakes += have >= 2;
    }
    // (tests, SOTC_VR_TEST_KEYS=1: the "keys" the game's own routines raise for him around a stab - CharaCtrlSetScriptCtrlStatus,
    // 0x010CC178: a bit in his class's word at +0x920, which the table of his control modes goes by - and by whom)
    constexpr uint32_t kSetKey = 0x010CC178u;
    PS2Runtime::RecompiledFunction g_setKeyOriginal = nullptr;
    void setKeyHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        g_ram = rdram;
        const uint32_t who = GPR_U32(ctx, 4), bit = GPR_U32(ctx, 5), ra = GPR_U32(ctx, 31), him = raw32(kPlayerPointer);
        if (who == him && inRam(him, 0xA00u))
        {
            const uint32_t mode = raw32(him + 0x7E0u);
            static uint32_t told = 0;
            if ((mode == 0x018D9F10u || mode == 0x018D9EF8u || mode == 0x018D9EB0u) && ++told <= 40000u)
                std::fprintf(stderr, "[vr-key] game frame %llu: mode %04x, key %u raised by %08x\n", static_cast<unsigned long long>(g_body.frames), mode & 0xFFFFu, bit, ra);
        }
        g_setKeyOriginal(rdram, ctx, runtime);
    }
    void hoistCount(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        ++g_sword.gameHoists;
        g_sword.hoistOriginal(rdram, ctx, runtime);
    }
    void swordHooks(PS2Runtime *runtime)
    {
        struct Hook
        {
            uint32_t fn;
            PS2Runtime::RecompiledFunction *keep, mine;
            const char *lost;
        } hooks[] = {{kSightDoit, &g_sword.sightOriginal, sightHook, "the raised sword's light and the bow's aim follow the stick, not the hand"},
                     {kArrowSetup, &g_bow.arrowOriginal, arrowHook, "an arrow flies the game's way, not along the hands"},
                     {kSetMarker, &g_marker.original, markerHook, "the bow's mark and the sword's light follow the game's hidden camera"},
                     {kArrowStart, &g_bow.startOriginal, bowStartCount, "the game's bow draws are not counted"},
                     {kScrWeaponSword, &g_sword.attackOriginal, attackCount, "the game's sword attacks are not counted"},
                     {kScrAccumulate, &g_sword.chargeOriginal, chargeCount, "the game's stab charges are not counted"},
                     {kBeginHoist, &g_sword.hoistOriginal, hoistCount, "the game's sword raises are not counted"}};
        {
            static const PS2Runtime::RecompiledFunction mine[] = {seenHook<0>, seenHook<1>, seenHook<2>, seenHook<3>, seenHook<4>, seenHook<5>, seenHook<6>, seenHook<7>, seenHook<8>, seenHook<9>, seenHook<10>, seenHook<11>, seenHook<12>, seenHook<13>, seenHook<14>,
                                                                     seenHook<15>, seenHook<16>, seenHook<17>, seenHook<18>, seenHook<19>, seenHook<20>, seenHook<21>};
            for (size_t i = 0; i < std::size(g_seen); ++i)
                if (runtime->hasFunction(g_seen[i].fn))
                    g_seen[i].original = runtime->lookupFunction(g_seen[i].fn), runtime->registerFunction(g_seen[i].fn, mine[i]);
        }
        if (runtime->hasFunction(kBlow) && runtime->hasFunction(kResetPower))
        {
            g_blowOriginal = runtime->lookupFunction(kBlow), runtime->registerFunction(kBlow, blowHook);
            g_resetOriginal = runtime->lookupFunction(kResetPower), runtime->registerFunction(kResetPower, resetPowerHook);
        }
        else
            std::fprintf(stderr, "[vr-sword] MISSING the blow's routine at 0x%08x: STAB_POWER does nothing\n", kBlow);
        if (runtime->hasFunction(kTwoBoneRay))
            g_find.original = runtime->lookupFunction(kTwoBoneRay), runtime->registerFunction(kTwoBoneRay, twoBoneRayHook);
        else
            std::fprintf(stderr, "[vr-sword] MISSING the game's routine at 0x%08x: a stab whose line misses the fur is lost\n", kTwoBoneRay);
        if (std::getenv("SOTC_VR_TEST_FIND_MISS") && runtime->hasFunction(kGeoAttr))
            g_geoAttrOriginal = runtime->lookupFunction(kGeoAttr), runtime->registerFunction(kGeoAttr, geoAttrHook);
        if (std::getenv("SOTC_VR_TEST_KEYS") && runtime->hasFunction(kSetKey))
            g_setKeyOriginal = runtime->lookupFunction(kSetKey), runtime->registerFunction(kSetKey, setKeyHook);
        for (const Hook &h : hooks)
            if (runtime->hasFunction(h.fn))
            {
                *h.keep = runtime->lookupFunction(h.fn); // (after the port's own hooks: theirs are called through ours)
                runtime->registerFunction(h.fn, h.mine);
            }
            else
                std::fprintf(stderr, "[vr-sword] MISSING the game's routine at 0x%08x: %s\n", h.fn, h.lost);
    }
    void swordReport()
    {
        Sword &w = g_sword;
        w.told = w.told > 40u ? w.told - 40u : 0u; // (the lines' budget: 400 at once, 40 more every 5 s)
        std::fprintf(stderr, "[vr-sword] so far: swings %llu (%llu of them the stroke after a wind-up), raises %llu, charges %llu, stabs %llu; fast moves refused: %llu just drawn, %llu at a holster or behind the head, "
                             "%llu going back or up, %llu a grip held or the sword raised, %llu too soon, %llu stabs on foot; reaches without the trigger while holding on %llu; the game began %llu sword attacks, %llu charges, %llu raises\n",
                     static_cast<unsigned long long>(w.swings), static_cast<unsigned long long>(w.afterWindUp), static_cast<unsigned long long>(w.raises), static_cast<unsigned long long>(w.charges),
                     static_cast<unsigned long long>(w.stabs), static_cast<unsigned long long>(w.refused[0]), static_cast<unsigned long long>(w.refused[1]),
                     static_cast<unsigned long long>(w.refused[2]), static_cast<unsigned long long>(w.refused[3]), static_cast<unsigned long long>(w.refused[4]),
                     static_cast<unsigned long long>(w.refused[5]), static_cast<unsigned long long>(w.reaches), static_cast<unsigned long long>(w.gameAttacks), static_cast<unsigned long long>(w.gameCharges), static_cast<unsigned long long>(w.gameHoists));
    }

    // The colossus's life, by the game's own count (SCRGetBossWork: +64 the most, +68 now, the two numbers its scripts
    // ask about; +16 the table of its weak points, +84 how many, +232 what each has taken): a line whenever it changes, so that a log says whether a
    // blow hurt it and by how much, not only that it landed. Reads only.
    constexpr uint32_t kGetBossWork = 0x01378AF0u;
    // ---- where the colossus is, for the lock while riding (RIDE_LOCK) ----
    // The point the game's own lock-on camera looks at: the place of the colossus's focus node. Asked of the game's own
    // routines on a copy of the registers. The game's lock-on itself (L1) is not used: on Agro the stick goes by the
    // game's camera, and with that camera on the colossus "forward" would no more be forward.
    struct BossLook { V3 at; uint64_t frame = 0, asked = 0; bool have = false, dead = false; } g_look;
    double lookOff(V3 from, V3 way) { return g_look.have ? std::acos(std::clamp(dot(unit(g_look.at - from), way), -1.0, 1.0)) * 180.0 / kPi : -1.0; }
    void bossLook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        static const bool test = std::getenv("SOTC_VR_TEST_BOSS") != nullptr;
        constexpr uint32_t getBoss = 0x013439B0u, focusNode = 0x01100BD8u, nodePlace = 0x0107F720u;
        if ((!g_body.rideWas && !test) || !native_vr::settings().rideLock || g_body.frames % 2u != 0u || !runtime->hasFunction(getBoss) || !runtime->hasFunction(focusNode) || !runtime->hasFunction(nodePlace))
            return;
        const uint32_t player = raw32(kPlayerPointer);
        if (!inRam(player, 0xA00u) || !inRam(raw32(player + kPlayerMatrices), 0x40u))
            return;
        ++g_look.asked;
        R5900Context own = *ctx;
        if (!guestCall(rdram, own, runtime, getBoss))
            return;
        const uint32_t boss = GPR_U32(&own, 2);
        if (!inRam(boss, 0xA00u) || !inRam(raw32(boss + kPlayerMatrices), 0x40u))
            return void(g_look.have = false);
        const uint32_t skeleton = raw32(boss + 0x90u + 1872u);
        if (!inRam(skeleton, 0x20u))
            return void(g_look.have = false);
        R5900Context ask = *ctx;
        SET_GPR_U32(&ask, 4, skeleton + 16u);
        if (!guestCall(rdram, ask, runtime, focusNode))
            return;
        const uint32_t node = GPR_U32(&ask, 2);
        R5900Context place = *ctx;
        const uint32_t sp = (GPR_U32(ctx, 29) - 0x60u) & ~15u, out = sp + 0x20u; // (room of its own under the stack's end)
        if (!inRam(sp - 0x400u, 0x480u))
            return;
        SET_GPR_U32(&place, 29, sp);
        SET_GPR_U32(&place, 4, out);
        SET_GPR_U32(&place, 5, boss);
        SET_GPR_U32(&place, 6, node);
        if (!guestCall(rdram, place, runtime, nodePlace) || GPR_U32(&place, 2) != 1u)
            return;
        const V3 at{real(out), real(out + 4u), real(out + 8u)};
        if (finite(at) && length(at) < 1e5)
            g_look.at = at, g_look.frame = g_body.frames, g_look.have = true;
        if (test && g_look.asked % 60u == 1u)
            std::fprintf(stderr, "[vr-boss] game frame %llu: the focus node %u is at %.2f %.2f %.2f\n", static_cast<unsigned long long>(g_body.frames), node, at.x, at.y, at.z);
    }
    // ---- the burning stick of the eleventh colossus (the game's weapon 9) ----
    // His script work (GetSCRCharaAIWorkPtr) has the weapon in hand at +112 and, for the stick: +132 how long it burns, +136 how long it has
    // burnt, +148 alight, +149 going out. What the colossus's script asks (SCRConditionPlayerTorch) is weapon 9 and alight.
    struct Torch { uint32_t work = 0; bool have = false, lit = false; double burnt = 0, burns = 0; } g_torch;
    void torchFrame(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        constexpr uint32_t firstObj = 0x0137C348u, players = 0x01465900u, workOf = 0x013CFAE8u, getWeapon = 0x013B4B28u, attach = 0x013B6538u;
        // tests: SOTC_VR_TEST_TORCH=<tick>[,<tick>[,<seconds>]]: the stick is put in his hand by the game's own routine, then lit by it
        static const char *arg = std::getenv("SOTC_VR_TEST_TORCH");
        static int step = 0;
        const bool holds = raw32(kSelectWeapon) == 9u;
        if (!holds && (!arg || step > 0))
            return void(g_torch = Torch{});
        if (!runtime->hasFunction(firstObj) || !runtime->hasFunction(workOf))
            return;
        R5900Context own = *ctx;
        SET_GPR_U32(&own, 4, players);
        if (!guestCall(rdram, own, runtime, firstObj))
            return;
        const uint32_t him = GPR_U32(&own, 2);
        if (!inRam(him, 0x40u))
            return;
        R5900Context ask = *ctx;
        SET_GPR_U32(&ask, 4, him);
        if (!guestCall(rdram, ask, runtime, workOf))
            return;
        const uint32_t work = GPR_U32(&ask, 2);
        if (!inRam(work, 0xE00u))
            return;
        if (arg)
        {
            static const uint64_t at = std::strtoull(arg, nullptr, 10);
            static const char *c1 = std::strchr(arg, ','), *c2 = c1 ? std::strchr(c1 + 1, ',') : nullptr;
            static const uint64_t lightAt = c1 ? std::strtoull(c1 + 1, nullptr, 10) : ~0ull;
            const uint64_t tick = ps2_stats::vblanks.load(std::memory_order_relaxed);
            if (step == 0 && tick >= at && runtime->hasFunction(getWeapon))
            {
                step = 1;
                // (as SCRPlayerPickUp does it: the two flags that say he has the stick, then the weapon)
                for (const uint32_t flag : {0x0134F998u, 0x0134E530u})
                {
                    R5900Context set = *ctx;
                    SET_GPR_U32(&set, 4, 16u);
                    if (!runtime->hasFunction(flag) || !guestCall(rdram, set, runtime, flag))
                        std::fprintf(stderr, "[vr-test] the stick: its flag routine %08x was not run\n", flag);
                }
                R5900Context give = *ctx;
                SET_GPR_U32(&give, 4, 9u);
                const bool ok = guestCall(rdram, give, runtime, getWeapon);
                std::fprintf(stderr, "[vr-test] game frame %llu: the stick is given (%d): weapon word %u, in the work %u, its object %08x\n", static_cast<unsigned long long>(g_body.frames), ok ? 1 : 0,
                             raw32(kSelectWeapon), raw32(work + 112u), raw32(work + 120u));
            }
            else if (step == 1 && tick >= lightAt && holds && runtime->hasFunction(attach))
            {
                step = 2;
                R5900Context light = *ctx;
                SET_GPR_U32(&light, 4, him);
                light.f[12] = c2 ? static_cast<float>(std::atof(c2 + 1)) : 60.0f;
                const bool ok = guestCall(rdram, light, runtime, attach);
                std::fprintf(stderr, "[vr-test] game frame %llu: the stick is lit (%d)\n", static_cast<unsigned long long>(g_body.frames), ok ? 1 : 0);
            }
        }
        const bool lit = raw32(kSelectWeapon) == 9u && (raw32(work + 148u) & 0xFFu) != 0u;
        if (lit && !g_torch.lit && g_body.first)
            native_vr::pulse(1, 0.6f, 0.15); // (it has caught fire)
        // (tests: where the game's own routine, the one the fires ask, has his right hand, against the controller's)
        constexpr uint32_t nodeAt = 0x010B63F8u;
        if (arg && holds && g_body.frames % 30u == 0u && runtime->hasFunction(nodeAt) && g_arm[1].weight > 0.5)
        {
            R5900Context q = *ctx;
            const uint32_t sp = (GPR_U32(ctx, 29) - 0x60u) & ~15u;
            SET_GPR_U32(&q, 29, sp), SET_GPR_U32(&q, 4, sp + 0x20u), SET_GPR_U32(&q, 5, sp + 0x30u), SET_GPR_U32(&q, 6, him), SET_GPR_U32(&q, 7, 0x10000u), SET_GPR_U32(&q, 8, 1u);
            if (inRam(sp - 0x400u, 0x480u) && guestCall(rdram, q, runtime, nodeAt))
            {
                const V3 a{real(sp + 0x20u), real(sp + 0x24u), real(sp + 0x28u)}, c{real(sp + 0x30u), real(sp + 0x34u), real(sp + 0x38u)}, g = g_arm[1].target;
                std::fprintf(stderr, "[vr-torch] game frame %llu: the game's hand node: %.3f %.3f %.3f / %.3f %.3f %.3f; the controller %.3f %.3f %.3f (%.2f or %.2f apart)\n",
                             static_cast<unsigned long long>(g_body.frames), a.x, a.y, a.z, c.x, c.y, c.z, g.x, g.y, g.z, length(a - g), length(c - g));
            }
        }
        if (holds && (!g_torch.have || lit != g_torch.lit))
            std::fprintf(stderr, "[vr-torch] game frame %llu: he holds the stick, %s (burnt %.1f of %.1f)\n", static_cast<unsigned long long>(g_body.frames), lit ? "alight" : "not alight",
                         real(work + 136u), real(work + 132u));
        g_torch.work = work, g_torch.have = holds, g_torch.lit = lit, g_torch.burnt = real(work + 136u), g_torch.burns = real(work + 132u);
    }
    void bossLife(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        static const uint32_t getBoss = 0x013439B0u;
        static uint32_t was = 0;
        static float lifeWas = -1.0f;
        static uint64_t told = 0;
        if (g_body.frames % 10u != 0u || !runtime->hasFunction(getBoss) || !runtime->hasFunction(kGetBossWork))
            return;
        const uint32_t player = raw32(kPlayerPointer);
        if (!inRam(player, 0xA00u) || !inRam(raw32(player + kPlayerMatrices), 0x40u))
            return;
        R5900Context own = *ctx;
        if (!guestCall(rdram, own, runtime, getBoss))
            return;
        const uint32_t boss = GPR_U32(&own, 2);
        if (!inRam(boss, 0xA00u))
        {
            was = 0;
            return;
        }
        R5900Context ask = *ctx;
        SET_GPR_U32(&ask, 4, boss);
        if (!guestCall(rdram, ask, runtime, kGetBossWork))
            return;
        const uint32_t work = GPR_U32(&ask, 2);
        if (!inRam(work, 0x100u))
            return;
        const float most = static_cast<float>(real(work + 64u)), life = static_cast<float>(real(work + 68u));
        g_look.dead = std::isfinite(life) && std::isfinite(most) && most > 0.0f && life <= 0.0f;
        if (!std::isfinite(most) || !std::isfinite(life) || (work == was && life == lifeWas))
            return;
        if (++told <= 600u)
        {
            std::fprintf(stderr, "[vr-boss] game frame %llu: the colossus's life is %.2f of %.2f", static_cast<unsigned long long>(g_body.frames), life, most);
            if (work == was)
                std::fprintf(stderr, " (%+.2f)", life - lifeWas);
            const uint32_t n = std::min(raw32(work + 84u), 32u), taken = raw32(work + 232u);
            std::fprintf(stderr, "; %u places that can be hurt", n);
            if (inRam(taken, 0x200u))
                for (uint32_t i = 0; i < n; ++i)
                    std::fprintf(stderr, " %.1f", real(taken + 8u * i + 40u));
            std::fprintf(stderr, "\n");
        }
        was = work, lifeWas = life;
    }

    // ---- tests: SOTC_VR_TEST_WALK=<x>,<z>@<tick>[;<x>,<z>...] walks him (the stick, as the player's) to each place in turn ----
    double headYaw();
    bool holdMode(uint32_t mode);
    // (the colossus: the game's own lookup, GAMEUTIL_get_boss_obj, called at a frame's start when a test asks)
    constexpr uint32_t kGetBoss = 0x013439B0u;
    uint32_t g_boss = 0;
    bool g_wantBoss = false;
    // How far he is from the nearest bone of the colossus (EARLY_CATCH); 1e9 with none about
    uint32_t g_bossNow() { return g_boss; }
    double colossusFar(const Player &p)
    {
        g_wantBoss = true;
        double best = 1e9;
        if (!p.ok || !inRam(g_boss, 0xA00u))
            return best;
        const uint32_t matrices = raw32(g_boss + kPlayerMatrices);
        for (uint32_t i = 0; i < 80u && inRam(matrices + i * 0x40u, 0x40u); ++i)
        {
            const Mat m = loadMat(matrices + i * 0x40u);
            const double lx = length(m.x), ly = length(m.y), lz = length(m.z);
            if (!finite(m.t) || !(lx > 0.5 && lx < 2.0 && ly > 0.5 && ly < 2.0 && lz > 0.5 && lz < 2.0))
                break;
            best = std::min(best, length(m.t - p.root));
        }
        return best;
    }
    void testWalk(const Player &p)
    {
        static const char *walk = std::getenv("SOTC_VR_TEST_WALK");
        static bool on = false;
        static unsigned long long at = 0;
        static uint64_t n = 0;
        if (!walk || !*walk || !p.ok)
            return;
        char *end = nullptr;
        // ("boss": to the colossus, wherever it goes; then Triangle and, in the air, R1, until he holds on)
        const bool boss = std::strncmp(walk, "boss", 4) == 0;
        g_wantBoss = g_wantBoss || boss;
        double x = 0, z = 0;
        if (boss)
        {
            end = const_cast<char *>(walk) + 4;
            if (inRam(g_boss, 0xA00u))
                x = real(g_boss + kPlayerPos), z = real(g_boss + kPlayerPos + 8u);
        }
        else
            x = std::strtod(walk, &end), z = *end == ',' ? std::strtod(end + 1, &end) : 0.0;
        if (*end == '@')
            at = std::strtoull(end + 1, &end, 10);
        if (ps2_stats::vblanks.load(std::memory_order_relaxed) < at)
            return;
        if (boss)
        {
            const uint32_t mode = raw32(p.object + 0x7E0u);
            static uint64_t jumpAt = 0;
            static int held = 0;
            static const char *slot = std::getenv("SOTC_VR_TEST_GRAB_SAVE");
            const V3 to{x - p.root.x, 0, z - p.root.z};
            const double d = length(to);
            if (n++ % 60u == 0u)
                std::fprintf(stderr, "[vr-test] game frame %llu: to the colossus (object %08x at %.1f %.1f %.1f), %.1f away; he is at %.1f %.1f %.1f, control mode %08x\n",
                             static_cast<unsigned long long>(g_body.frames), g_boss, x, inRam(g_boss, 0xA00u) ? real(g_boss + kPlayerPos + 4u) : 0.0, z, d, p.root.x, p.root.y, p.root.z, mode);
            held = holdMode(mode) ? held + 1 : 0;
            if (held == 90 && slot && *slot)
            {
                _putenv_s("PS2X_INPUT_SCRIPT", "");
                const bool ok = savestates::tryRequest(savestates::Action::Save, std::atoi(slot));
                std::fprintf(stderr, "[vr-test] game frame %llu: he holds on (control mode %08x) at %.1f %.1f %.1f: a state to slot %s %s\n", static_cast<unsigned long long>(g_body.frames),
                             mode, p.root.x, p.root.y, p.root.z, slot, ok ? "asked for" : "refused");
                slot = "";
            }
            if (holdMode(mode))
            {
                native_vr::holdStick(false, 0, 0);
                native_vr::holdButtons(native_vr::kR1);
                return;
            }
            const uint64_t k = g_body.frames - jumpAt;
            if (d < 9.0 && k >= 110u)
                jumpAt = g_body.frames, native_vr::pressButtons(native_vr::kTriangle, 0.12);
            native_vr::holdButtons(g_body.frames - jumpAt >= 10u && g_body.frames - jumpAt < 100u ? native_vr::kR1 : 0u);
            if (d > 0.5)
            {
                const V3 dir = to * (1.0 / d), view = turnLeft(g_body.fwd, headYaw());
                native_vr::holdStick(true, static_cast<float>(dot(dir, right(view))), static_cast<float>(dot(dir, view)));
            }
            return;
        }
        const V3 go{x - p.root.x, 0, z - p.root.z};
        const double far = length(go);
        if (n++ % 90u == 0u)
            std::fprintf(stderr, "[vr-test] game frame %llu: walking to %.0f %.0f, %.1f away; he is at %.1f %.1f %.1f, control mode %08x\n", static_cast<unsigned long long>(g_body.frames),
                         x, z, far, p.root.x, p.root.y, p.root.z, raw32(p.object + 0x7E0u));
        if (far < 2.0)
        {
            walk = *end == ';' ? end + 1 : "";
            if (!*walk)
            {
                native_vr::holdStick(false, 0, 0);
                std::fprintf(stderr, "[vr-test] game frame %llu: the walk is over at %.1f %.1f %.1f\n", static_cast<unsigned long long>(g_body.frames), p.root.x, p.root.y, p.root.z);
            }
            return;
        }
        on = true;
        // SOTC_VR_TEST_GRAB=<tick>: from then on R1 is held and Triangle pressed every second until he holds on
        static const char *grab = std::getenv("SOTC_VR_TEST_GRAB");
        if (grab && ps2_stats::vblanks.load(std::memory_order_relaxed) >= std::strtoull(grab, nullptr, 10))
        {
            const uint32_t mode = raw32(p.object + 0x7E0u);
            native_vr::pressButtons(native_vr::kR1, 0.25);
            if (!holdMode(mode) && n % 60u == 0u)
                native_vr::pressButtons(native_vr::kR1 | native_vr::kTriangle, 0.25);
            // (SOTC_VR_TEST_GRAB_SAVE=<slot>: a state once he has held on for a second)
            static int held = 0;
            static const char *slot = std::getenv("SOTC_VR_TEST_GRAB_SAVE");
            held = holdMode(mode) ? held + 1 : 0;
            if (held == 60 && slot && *slot)
            {
                _putenv_s("PS2X_INPUT_SCRIPT", "");
                const bool ok = savestates::tryRequest(savestates::Action::Save, std::atoi(slot));
                std::fprintf(stderr, "[vr-test] game frame %llu: he holds on (control mode %08x) at %.1f %.1f %.1f: a state to slot %s %s\n", static_cast<unsigned long long>(g_body.frames),
                             mode, p.root.x, p.root.y, p.root.z, slot, ok ? "asked for" : "refused");
                slot = "";
            }
        }
        const V3 dir = go * (1.0 / far), view = turnLeft(g_body.fwd, headYaw());
        native_vr::holdStick(true, static_cast<float>(dot(dir, right(view))), static_cast<float>(dot(dir, view)));
    }
    // ---- tests: SOTC_VR_TEST_STICK=<tick>:<x>,<f>+<frames>[;<x>,<f>+<frames>...] the left stick, as the player holds it
    // (right, and forward), one stretch after the other; a [vr-stick] line every 6th frame says where the head looks,
    // where the stick points, where the game's camera looks, where he himself faces and which way he goes (degrees) ----
    void testStick(const Player &p)
    {
        static const char *at = std::getenv("SOTC_VR_TEST_STICK");
        static unsigned long long from = 0, left = 0;
        static float x = 0, f = 0;
        static bool begun = false;
        static V3 last;
        if (!at || !p.ok)
            return;
        if (!begun)
        {
            char *end = nullptr;
            from = std::strtoull(at, &end, 10);
            at = *end == ':' ? end + 1 : "", begun = true;
        }
        if (ps2_stats::vblanks.load(std::memory_order_relaxed) < from)
            return;
        if (left == 0 && *at)
        {
            char *end = nullptr;
            x = std::strtof(at, &end), f = *end == ',' ? std::strtof(end + 1, &end) : 0.0f;
            left = *end == '+' ? std::strtoull(end + 1, &end, 10) : 60ull;
            at = *end == ';' ? end + 1 : "";
        }
        else if (left == 0)
            x = f = 0.0f;
        else
            --left;
        native_vr::holdStick(true, x, f);
        if (g_body.frames % 6u != 0u)
            return;
        const auto world = [](V3 d) { return length(level(d)) > 1e-4 ? leftOf(V3{0, 0, -1}, unit(level(d))) * 180.0 / kPi : 999.0; };
        const uint32_t own = raw32(p.object + kPlayerRootQuat);
        V3 ax, ay, az;
        if (inRam(own, 16u))
            axesOf(Quat{-real(own), -real(own + 4u), -real(own + 8u), real(own + 12u)}, ax, ay, az);
        const V3 view = turnLeft(g_body.fwd, headYaw()), push = view * f + right(view) * x, went = p.root - last;
        last = p.root;
        std::fprintf(stderr, "[vr-stick] %llu mode %04x stick %.1f %.1f: looks %.0f, stick to %.0f, camera %.0f, faces %.0f, goes %.0f at %.3f, y %.2f, place %.1f %.1f\n", static_cast<unsigned long long>(g_body.frames),
                     raw32(p.object + 0x7E0u) & 0xFFFFu, x, f, world(view), world(push), world(g_body.camF), world(az), world(went), length(level(went)) / 6.0, p.root.y, p.root.x, p.root.z);
    }
    // ---- tests: SOTC_VR_TEST_STAB=<frames>[,hold] presses Square as a stab needs it, by the game's own state: once when he
    // holds on at rest (the sword goes back), again after <frames> with the sword back. "hold": Square is kept down
    // for those frames and let go, instead of pressed twice. ----
    void testStab(const Player &p)
    {
        static const char *arg = std::getenv("SOTC_VR_TEST_STAB");
        if (!arg || !*arg || !p.ok)
            return;
        static const int wait = std::atoi(arg);
        static const bool hold = std::strstr(arg, "hold") != nullptr;
        static int idle = 0, back = 0;
        static uint64_t pressedAt = 0;
        const uint32_t mode = raw32(p.object + 0x7E0u);
        idle = mode == 0x018D9EB0u || mode == 0x018D9DD8u ? idle + 1 : 0;
        back = mode == 0x018D9EF8u || mode == 0x018D9DF0u ? back + 1 : 0;
        if (hold)
        {
            static int down = 0;
            if (idle >= 8 && down == 0 && g_body.frames - pressedAt >= 30u)
                down = 1;
            if (down > 0)
            {
                g_holdTest = native_vr::kSquare;
                if (++down > wait)
                    down = 0, g_holdTest = 0, pressedAt = g_body.frames, std::fprintf(stderr, "[vr-test] game frame %llu: Square let go after %d frames (control mode %08x)\n", static_cast<unsigned long long>(g_body.frames), wait, mode);
            }
            applyHold();
            return;
        }
        if (idle == 8 && g_body.frames - pressedAt >= 20u)
        {
            pressedAt = g_body.frames, native_vr::pressButtons(native_vr::kSquare, 0.10);
            std::fprintf(stderr, "[vr-test] game frame %llu: Square (he holds on at rest)\n", static_cast<unsigned long long>(g_body.frames));
        }
        if (back == wait)
        {
            pressedAt = g_body.frames, native_vr::pressButtons(native_vr::kSquare, 0.10);
            g_strikeUntil = g_body.frames + 3u;
            std::fprintf(stderr, "[vr-test] game frame %llu: Square (the sword has been back for %d frames)\n", static_cast<unsigned long long>(g_body.frames), wait);
        }
    }
    // ---- tests: SOTC_VR_TEST_MEASURE=1[,<stick x>,<stick forward>] how far his root, head, chest and hands move a frame
    // while he holds on, by the game's state (the colossus's own place taken off); with a stick given, it is pushed ----
    void testMeasure(const Player &p)
    {
        static const char *arg = std::getenv("SOTC_VR_TEST_MEASURE");
        if (!arg || !*arg || !p.ok)
            return;
        g_wantBoss = true;
        static bool parsed = false;
        static float sx = 0, sf = 0;
        if (!parsed)
        {
            parsed = true;
            char *end = nullptr;
            std::strtol(arg, &end, 10);
            if (*end == ',')
                sx = std::strtof(end + 1, &end);
            if (*end == ',')
                sf = std::strtof(end + 1, &end);
        }
        // (SOTC_VR_TEST_MEASURE_FLAT=1: only until he clings to level fur, 9dd8)
        static const bool untilFlat = std::getenv("SOTC_VR_TEST_MEASURE_FLAT") != nullptr;
        static bool wasFlat = false;
        wasFlat = wasFlat || flatMode(raw32(p.object + 0x7E0u));
        if (sx != 0.0f || sf != 0.0f)
            native_vr::holdStick(!(untilFlat && wasFlat), sx, sf);
        struct Row
        {
            uint32_t mode = 0;
            uint64_t n = 0;
            double sum[5] = {}, top[5] = {};
            V3 drift[5];
        };
        static Row rows[12];
        static V3 last[5], lastBoss;
        static bool have = false;
        static uint32_t lastMode = 0;
        const uint32_t mode = raw32(p.object + 0x7E0u);
        const V3 boss = inRam(g_boss, 0xA00u) ? V3{real(g_boss + kPlayerPos), real(g_boss + kPlayerPos + 4u), real(g_boss + kPlayerPos + 8u)} : V3{};
        const V3 now[5] = {p.root, p.head, bonePos(p.matrices, 10), bonePos(p.matrices, 16), bonePos(p.matrices, 24)};
        if (have && mode == lastMode)
        {
            Row *r = nullptr;
            for (Row &e : rows)
                if (e.mode == mode || e.mode == 0u)
                {
                    r = &e;
                    break;
                }
            if (r)
            {
                r->mode = mode;
                if (length(now[0] - last[0]) < 5.0)
                    ++r->n;
                for (int i = 0; i < 5 && length(now[0] - last[0]) < 5.0; ++i)
                {
                    const V3 d = (now[i] - last[i]) - (boss - lastBoss);
                    r->sum[i] += length(d), r->top[i] = std::max(r->top[i], length(d)), r->drift[i] = r->drift[i] + d;
                }
            }
        }
        for (int i = 0; i < 5; ++i)
            last[i] = now[i];
        lastBoss = boss, lastMode = mode, have = true;
        static uint64_t n = 0;
        if (++n % 600u == 0u)
            for (const Row &e : rows)
                if (e.n >= 30u)
                {
                    const double k = 1.0 / static_cast<double>(e.n);
                    std::fprintf(stderr, "[vr-test] control mode %08x, %llu frames, moved a frame on average (most) / drifted in all: root %.3f (%.2f) / %.1f %.1f %.1f; head %.3f (%.2f) / %.1f %.1f %.1f; "
                                         "chest %.3f (%.2f); left hand %.3f (%.2f) / %.1f %.1f %.1f; right hand %.3f (%.2f) / %.1f %.1f %.1f\n",
                                 e.mode, static_cast<unsigned long long>(e.n), e.sum[0] * k, e.top[0], e.drift[0].x, e.drift[0].y, e.drift[0].z, e.sum[1] * k, e.top[1], e.drift[1].x, e.drift[1].y, e.drift[1].z,
                                 e.sum[2] * k, e.top[2], e.sum[3] * k, e.top[3], e.drift[3].x, e.drift[3].y, e.drift[3].z, e.sum[4] * k, e.top[4], e.drift[4].x, e.drift[4].y, e.drift[4].z);
                }
    }
    // ---- his place on the colossus, in the colossus's own frame ----
    // The bone of the colossus nearest his root when he takes hold (kept while he holds on), and his root in that
    // bone's own axes (made units, so the figures are the world's lengths). The colossus's walking and shaking are
    // out of these figures: they are what "he climbed" means. SOTC_VR_TEST_ON_BOSS=1 logs it every half second.
    void rootScanReport();
    void onBossStep(const Player &p, bool hangs)
    {
        OnBoss &o = g_onBoss;
        g_wantBoss = true;
        o.ok = false;
        if (!hangs || !p.ok || !inRam(g_boss, 0xA00u))
        {
            o.bone = -1;
            return;
        }
        const uint32_t matrices = raw32(g_boss + kPlayerMatrices);
        if (!inRam(matrices, 0x40u))
        {
            o.bone = -1;
            return;
        }
        const bool fresh = o.bone < 0;
        if (fresh)
        {
            double best = 1e9;
            for (int i = 0; i < 80 && inRam(matrices + static_cast<uint32_t>(i) * 0x40u, 0x40u); ++i)
            {
                const Mat m = loadMat(matrices + static_cast<uint32_t>(i) * 0x40u);
                const double lx = length(m.x), ly = length(m.y), lz = length(m.z);
                if (!finite(m.t) || !(lx > 0.5 && lx < 2.0 && ly > 0.5 && ly < 2.0 && lz > 0.5 && lz < 2.0))
                    break; // (past the skeleton's last bone)
                const double d = length(m.t - p.root);
                if (d < best)
                    best = d, o.bone = i;
            }
            if (o.bone < 0)
                return;
        }
        const Mat m = loadMat(matrices + static_cast<uint32_t>(o.bone) * 0x40u);
        const V3 d = p.root - m.t;
        o.ax = unit(m.x), o.ay = unit(m.y), o.az = unit(m.z), o.at = m.t;
        o.local = V3{dot(d, o.ax), dot(d, o.ay), dot(d, o.az)};
        o.ok = finite(o.local);
        if (fresh)
            o.first = o.local;
        static const bool told = std::getenv("SOTC_VR_TEST_ON_BOSS") != nullptr;
        // (tests: which bone is he fixed to? For every bone, how much his root's place in its frame wanders over the
        // frames at rest - the steadiest ones are told every 10 s)
        if (told)
        {
            struct Stat { double n = 0; V3 sum, sq; };
            static Stat stats[80];
            static uint64_t seen = 0;
            if (raw32(p.object + 0x7E0u) == 0x018D9EB0u)
            {
                for (int i = 0; i < 80 && inRam(matrices + static_cast<uint32_t>(i) * 0x40u, 0x40u); ++i)
                {
                    const Mat bm = loadMat(matrices + static_cast<uint32_t>(i) * 0x40u);
                    const double lx = length(bm.x);
                    if (!finite(bm.t) || !(lx > 0.5 && lx < 2.0))
                        break;
                    const V3 bd = p.root - bm.t, l{dot(bd, unit(bm.x)), dot(bd, unit(bm.y)), dot(bd, unit(bm.z))};
                    stats[i].n += 1, stats[i].sum = stats[i].sum + l, stats[i].sq = stats[i].sq + V3{l.x * l.x, l.y * l.y, l.z * l.z};
                }
                if (++seen % 300u == 0u)
                {
                    std::fprintf(stderr, "[vr-onboss] over %llu frames at rest, the wander of his root in each bone's frame (bone: m, its distance):", static_cast<unsigned long long>(seen));
                    for (int i = 0; i < 80; ++i)
                        if (stats[i].n > 10)
                        {
                            const V3 mean = stats[i].sum * (1.0 / stats[i].n);
                            const double var = stats[i].sq.x / stats[i].n - mean.x * mean.x + stats[i].sq.y / stats[i].n - mean.y * mean.y + stats[i].sq.z / stats[i].n - mean.z * mean.z;
                            std::fprintf(stderr, " %d: %.3f, %.1f;", i, std::sqrt(std::max(0.0, var)), length(mean));
                        }
                    std::fprintf(stderr, "\n");
                }
            }
        }
        // SOTC_VR_TEST_OFFSET_PUSH=<dx>,<dy>,<dz>@<tick>+<ticks>: while he holds on at rest, his offset from the point
        // he is parented to is moved by that much a frame (in the point's frame), at the frame's start.
        static const char *push = std::getenv("SOTC_VR_TEST_OFFSET_PUSH");
        if (push && raw32(p.object + 0x7E0u) == 0x018D9EB0u)
        {
            static float d[3];
            static unsigned long long at = 0, span = 0;
            static bool parsed = false;
            if (!parsed)
            {
                parsed = true;
                char *end = nullptr;
                d[0] = std::strtof(push, &end);
                d[1] = *end == ',' ? std::strtof(end + 1, &end) : 0.0f;
                d[2] = *end == ',' ? std::strtof(end + 1, &end) : 0.0f;
                at = *end == '@' ? std::strtoull(end + 1, &end, 10) : 0ull;
                span = *end == '+' ? std::strtoull(end + 1, &end, 10) : 1ull;
            }
            const uint64_t vb = ps2_stats::vblanks.load(std::memory_order_relaxed);
            if (vb >= at && vb < at + span)
            {
                float v[3];
                const uint32_t a = (p.object + 0x90u + 0x6D0u) & 0x1FFFFFCu;
                std::memcpy(v, g_ram + a, 12);
                v[0] += d[0], v[1] += d[1], v[2] += d[2];
                std::memcpy(g_ram + a, v, 12);
            }
        }
        if (told && g_body.frames % 15u == 0u)
        {
            // (tests: the game's surface points followed - his own of now; one kept from his first rest, A; one kept
            // 600 frames on, B. If the kept ones ride the limb rigidly, B from A in A's own axes stays the same.)
            static Gp a, bb;
            static uint64_t aAt = 0;
            const uint32_t root = p.object + 0x90u;
            const bool rest = raw32(p.object + 0x7E0u) == 0x018D9EB0u;
            Gp now;
            gpTake(now, root + 0xC0u);
            if (rest && !a.have)
                gpTake(a, root + 0xC0u), aAt = g_body.frames;
            if (rest && a.have && !bb.have && g_body.frames > aAt + 600u)
                gpTake(bb, root + 0xC0u);
            V3 pn, xn, yn, zn, pa, xa, ya, za, pb, xb, yb, zb, RX, RY, RZ;
            const bool okN = gpPlace(now, pn, xn, yn, zn), okA = gpPlace(a, pa, xa, ya, za), okB = gpPlace(bb, pb, xb, yb, zb);
            rootAxes(p.object, RX, RY, RZ);
            const V3 d = pb - pa, r = p.root - pn;
            std::fprintf(stderr, "[vr-gpw] game frame %llu: mode %04x kind %u; now %s %.2f %.2f %.2f, his root from it %.3f (along his own axes %.3f %.3f %.3f; its Y against his %.3f); A %s %.2f %.2f %.2f; "
                                 "B %s from A %.3f m, in A's axes %.3f %.3f %.3f (in the other reading %.3f %.3f %.3f)\n",
                         static_cast<unsigned long long>(g_body.frames), raw32(p.object + 0x7E0u) & 0xFFFFu, raw32(root + 0xF0u), okN ? "ok" : "NO", pn.x, pn.y, pn.z, length(r), dot(r, RX), dot(r, RY), dot(r, RZ),
                         dot(yn, RY), okA ? "ok" : "NO", pa.x, pa.y, pa.z, okB ? "ok" : "NO", length(d), dot(d, xa), dot(d, ya), dot(d, za), d.x * xa.x + d.y * ya.x + d.z * za.x,
                         d.x * xa.y + d.y * ya.y + d.z * za.y, d.x * xa.z + d.y * ya.z + d.z * za.z);
        }
        if (told && (fresh || g_body.frames % 15u == 0u))
        {
            const uint32_t root = p.object + 0x90u;
            std::fprintf(stderr, "[vr-gp] game frame %llu: mode %04x; point %08x %08x st %.3f %.3f at %.2f %.2f %.2f; offset %.3f %.3f %.3f; +0x134 %08x +0x138 %08x +0x13c %08x\n", static_cast<unsigned long long>(g_body.frames),
                         raw32(p.object + 0x7E0u) & 0xFFFFu, raw32(root + 0xC0u), raw32(root + 0xC4u), real(root + 0xC8u), real(root + 0xCCu), real(root + 0xD0u), real(root + 0xD4u), real(root + 0xD8u),
                         real(root + 0x6D0u), real(root + 0x6D4u), real(root + 0x6D8u), raw32(root + 0x134u), raw32(root + 0x138u), raw32(root + 0x13Cu));
        }
        if (g_body.frames % 300u == 0u)
            rootScanReport();
        if (told && (fresh || g_body.frames % 30u == 0u))
            std::fprintf(stderr, "[vr-onboss] game frame %llu: control mode %08x, bone %d, his root in its frame %.3f %.3f %.3f (%.3f from where he took hold; the bone's up in the world %.2f %.2f %.2f)\n",
                         static_cast<unsigned long long>(g_body.frames), raw32(p.object + 0x7E0u), o.bone, o.local.x, o.local.y, o.local.z, length(o.local - o.first), unit(m.y).x, unit(m.y).y, unit(m.y).z);
    }
    // ---- tests: a save state asked for at a game clock tick, and the game's own "reload the stage with the player
    // at this place" ----
    // SOTC_VR_TEST_STATE=save:<slot>@<tick>,load:<slot>@<tick>,...   (the port's save states: slot 0 to 5)
    // SOTC_VR_TEST_WARP=<x>,<y>,<z>@<tick>[;...]   the request reloadStageWithPlayerPos (0x013566E8) makes: the
    //   stage and its second word as they stand, the place, and no turn.
    constexpr uint32_t kReloadStage = 0x01465E04u, kReloadWord = 0x01465E08u, kStageNow = 0x0146595Cu, kReloadPos = 0x011E3EB0u, kReloadQuat = 0x011E3EC0u;
    void testStateAndWarp(const Player &p)
    {
        const uint64_t vb = ps2_stats::vblanks.load(std::memory_order_relaxed);
        // (the VR menu's quick save and its load: the port's own quick save state, kept in the run folder's savestates)
        static int owed = 0;
        if (const int ask = native_vr::takeStateAsk())
            owed = ask;
        if (owed && savestates::ready() && !savestates::busy())
        {
            static const int quickSlot = std::getenv("SOTC_VR_QUICK_SLOT") ? std::atoi(std::getenv("SOTC_VR_QUICK_SLOT")) : 0; // (0: the port's own quick slot, F5 and F8 on the keyboard)
            const bool ok = savestates::tryRequest(owed == 1 ? savestates::Action::Save : savestates::Action::Load, quickSlot);
            std::fprintf(stderr, "[vr-menu] tick %llu: quick %s, its slot: %s (he is at %.1f %.1f %.1f)\n", static_cast<unsigned long long>(vb), owed == 1 ? "save" : "load",
                         ok ? "taken by the game" : "refused by the game", p.root.x, p.root.y, p.root.z);
            native_vr::pulse(0, ok ? 0.5f : 1.0f, ok ? 0.05 : 0.3);
            owed = 0;
        }
        static const char *states = std::getenv("SOTC_VR_TEST_STATE");
        if (states && *states)
        {
            const bool save = std::strncmp(states, "save:", 5) == 0;
            char *end = nullptr;
            const long slot = std::strtol(states + 5, &end, 10);
            const unsigned long long at = *end == '@' ? std::strtoull(end + 1, &end, 10) : 0ull;
            if (vb >= at && savestates::ready() && !savestates::busy())
            {
                // (the port refuses a state while its pad script's setting is there; the script was read at the start
                // and plays on without it)
                _putenv_s("PS2X_INPUT_SCRIPT", "");
                const bool ok = savestates::tryRequest(save ? savestates::Action::Save : savestates::Action::Load, static_cast<int>(slot));
                std::fprintf(stderr, "[vr-test] tick %llu: save state %s asked for, slot %ld: %s (he is at %.1f %.1f %.1f)\n", static_cast<unsigned long long>(vb),
                             save ? "save" : "load", slot, ok ? "taken" : "refused", p.root.x, p.root.y, p.root.z);
                states = *end == ',' ? end + 1 : "";
            }
        }
        // SOTC_VR_TEST_NUDGE=<dx>,<dy>,<dz>@<tick>+<ticks>[,only]: his place moved by that much a frame (world), in
        // his object and - unless "only" - in every other copy of it that still holds the same numbers. The question:
        // while he holds on, does the game keep a place written into it (and fit him to the surface again)?
        static const char *nudge = std::getenv("SOTC_VR_TEST_NUDGE");
        if (nudge && *nudge && g_ram && inRam(raw32(kPlayerPointer), 0x800u))
        {
            static float d[3];
            static unsigned long long at = 0, length = 0;
            static bool parsed = false, only = false;
            if (!parsed)
            {
                parsed = true;
                char *end = nullptr;
                d[0] = std::strtof(nudge, &end);
                d[1] = *end == ',' ? std::strtof(end + 1, &end) : 0.0f;
                d[2] = *end == ',' ? std::strtof(end + 1, &end) : 0.0f;
                at = *end == '@' ? std::strtoull(end + 1, &end, 10) : 0ull;
                length = *end == '+' ? std::strtoull(end + 1, &end, 10) : 1ull;
                only = std::strstr(end, "only") != nullptr;
            }
            const uint32_t object = raw32(kPlayerPointer);
            if (vb >= at && vb < at + length)
            {
                float was[3];
                std::memcpy(was, g_ram + ((object + kPlayerPos) & 0x1FFFFFCu), 12);
                static std::vector<uint32_t> copies;
                static bool scanned = false;
                if (!scanned && !only)
                {
                    scanned = true;
                    for (uint32_t a = 0x00100000u; a + 12u <= 0x02000000u && copies.size() < 200u; a += 4u)
                    {
                        float v[3];
                        std::memcpy(v, g_ram + a, 12);
                        if (std::fabs(v[0] - was[0]) < 0.02f && std::fabs(v[1] - was[1]) < 0.02f && std::fabs(v[2] - was[2]) < 0.02f && a != ((object + kPlayerPos) & 0x1FFFFFCu))
                            copies.push_back(a);
                    }
                    std::fprintf(stderr, "[vr-test] nudge: %zu other copies of his place (%.2f %.2f %.2f; his object is %08x):", copies.size(), was[0], was[1], was[2], object);
                    for (const uint32_t a : copies)
                        std::fprintf(stderr, " %08x", a);
                    std::fprintf(stderr, "\n");
                }
                const float to[3] = {was[0] + d[0], was[1] + d[1], was[2] + d[2]};
                int moved = 0;
                for (const uint32_t a : copies)
                {
                    float v[3];
                    std::memcpy(v, g_ram + a, 12);
                    if (std::fabs(v[0] - was[0]) < 0.05f && std::fabs(v[1] - was[1]) < 0.05f && std::fabs(v[2] - was[2]) < 0.05f)
                    {
                        v[0] += d[0], v[1] += d[1], v[2] += d[2];
                        std::memcpy(g_ram + a, v, 12), ++moved;
                    }
                }
                std::memcpy(g_ram + ((object + kPlayerPos) & 0x1FFFFFCu), to, 12);
                static uint64_t told = 0;
                if (told++ % 60u == 0u)
                    std::fprintf(stderr, "[vr-test] tick %llu: nudged from %.2f %.2f %.2f by %.3f %.3f %.3f (and %d copies), control mode %08x\n", static_cast<unsigned long long>(vb), was[0], was[1], was[2], d[0], d[1],
                                 d[2], moved, raw32(object + 0x7E0u));
            }
        }
        // SOTC_VR_TEST_TRACE=<frames>: his place, control mode and the colossus's highest bone every so many frames
        if (static const int every = std::atoi(std::getenv("SOTC_VR_TEST_TRACE") ? std::getenv("SOTC_VR_TEST_TRACE") : "0"); every > 0 && g_ram && inRam(raw32(kPlayerPointer), 0x800u) && vb % static_cast<uint64_t>(every) == 0u)
        {
            const uint32_t object = raw32(kPlayerPointer);
            double high = -1e9;
            V3 hb{};
            const uint32_t matrices = inRam(g_boss, 0xA00u) ? raw32(g_boss + kPlayerMatrices) : 0u;
            for (int i = 0; matrices && i < 80 && inRam(matrices + static_cast<uint32_t>(i) * 0x40u, 0x40u); ++i)
            {
                const Mat m = loadMat(matrices + static_cast<uint32_t>(i) * 0x40u);
                const double lx = length(m.x), ly = length(m.y), lz = length(m.z);
                if (!finite(m.t) || !(lx > 0.5 && lx < 2.0 && ly > 0.5 && ly < 2.0 && lz > 0.5 && lz < 2.0))
                    break;
                if (m.t.y > high)
                    high = m.t.y, hb = m.t;
            }
            std::fprintf(stderr, "[vr-trace] tick %llu: he is at %.2f %.2f %.2f, control mode %08x; the colossus's highest bone at %.2f %.2f %.2f\n", static_cast<unsigned long long>(vb),
                         real(object + kPlayerPos), real(object + kPlayerPos + 4u), real(object + kPlayerPos + 8u), raw32(object + 0x7E0u), hb.x, hb.y, hb.z);
        }
        // SOTC_VR_TEST_PLACE=<x>,<y>,<z>@<tick>+<ticks>[;...]: his place written every frame for that long (the
        // world has the time to load round him), then left to the game.
        static const char *places = std::getenv("SOTC_VR_TEST_PLACE");
        if (places && *places && g_ram && inRam(raw32(kPlayerPointer), 0x800u))
        {
            const uint32_t object = raw32(kPlayerPointer);
            char *end = nullptr;
            float f[3];
            // ("top@<tick>+<ticks>": over the colossus's highest bone, 0.6 units up, followed as it moves - a place
            // standing on its head or back, for the tests of a grab at the feet)
            const bool top = std::strncmp(places, "top", 3) == 0;
            if (top)
            {
                const float up = std::strtof(places + 3, &end); // ("top3@..." 3 units up; "top@..." 0.6)
                f[0] = f[1] = f[2] = 0.0f;
                double high = -1e9;
                const uint32_t matrices = inRam(g_boss, 0xA00u) ? raw32(g_boss + kPlayerMatrices) : 0u;
                for (int i = 0; matrices && i < 80 && inRam(matrices + static_cast<uint32_t>(i) * 0x40u, 0x40u); ++i)
                {
                    const Mat m = loadMat(matrices + static_cast<uint32_t>(i) * 0x40u);
                    const double lx = length(m.x), ly = length(m.y), lz = length(m.z);
                    if (!finite(m.t) || !(lx > 0.5 && lx < 2.0 && ly > 0.5 && ly < 2.0 && lz > 0.5 && lz < 2.0))
                        break;
                    if (m.t.y > high)
                        high = m.t.y, f[0] = static_cast<float>(m.t.x), f[1] = static_cast<float>(m.t.y + (up > 0.0f ? up : 0.6f)), f[2] = static_cast<float>(m.t.z);
                }
                if (high < -1e8)
                    f[1] = real(object + kPlayerPos + 4u), f[0] = real(object + kPlayerPos), f[2] = real(object + kPlayerPos + 8u);
            }
            else
            {
                f[0] = std::strtof(places, &end);
                f[1] = *end == ',' ? std::strtof(end + 1, &end) : 0.0f;
                f[2] = *end == ',' ? std::strtof(end + 1, &end) : 0.0f;
            }
            const unsigned long long at = *end == '@' ? std::strtoull(end + 1, &end, 10) : 0ull;
            const unsigned long long length = *end == '+' ? std::strtoull(end + 1, &end, 10) : 1ull;
            if (vb >= at)
            {
                static uint64_t told = 0;
                if (told++ % 120u == 0u)
                    std::fprintf(stderr, "[vr-test] tick %llu: he is at %.1f %.1f %.1f, put at %.1f %.1f %.1f\n", static_cast<unsigned long long>(vb), real(object + kPlayerPos), real(object + kPlayerPos + 4u), real(object + kPlayerPos + 8u), f[0], f[1], f[2]);
                // (every other copy of his place in the game's memory, found once: the same three numbers)
                static std::vector<uint32_t> copies;
                static bool scanned = false;
                if (!scanned)
                {
                    scanned = true;
                    const float want[3] = {real(object + kPlayerPos), real(object + kPlayerPos + 4u), real(object + kPlayerPos + 8u)};
                    for (uint32_t a = 0x00100000u; a + 12u <= 0x02000000u && copies.size() < 200u; a += 4u)
                    {
                        float v[3];
                        std::memcpy(v, g_ram + a, 12);
                        if (std::fabs(v[0] - want[0]) < 0.02f && std::fabs(v[1] - want[1]) < 0.02f && std::fabs(v[2] - want[2]) < 0.02f && a != object + kPlayerPos)
                            copies.push_back(a);
                    }
                    std::fprintf(stderr, "[vr-test] %zu other copies of his place (%.2f %.2f %.2f; his object is %08x):", copies.size(), want[0], want[1], want[2], object);
                    for (const uint32_t a : copies)
                        std::fprintf(stderr, " %08x", a);
                    std::fprintf(stderr, "\n");
                }
                for (const uint32_t a : copies)
                    std::memcpy(g_ram + a, f, 12);
                std::memcpy(g_ram + ((object + kPlayerPos) & 0x1FFFFFCu), f, 12);
                if (vb >= at + length)
                    places = *end == ';' ? end + 1 : "", told = 0;
            }
        }
        static const char *warps = std::getenv("SOTC_VR_TEST_WARP");
        if (warps && *warps && g_ram)
        {
            char *end = nullptr;
            float f[4] = {0, 0, 0, 1.0f};
            f[0] = std::strtof(warps, &end);
            f[1] = *end == ',' ? std::strtof(end + 1, &end) : 0.0f;
            f[2] = *end == ',' ? std::strtof(end + 1, &end) : 0.0f;
            const unsigned long long at = *end == '@' ? std::strtoull(end + 1, &end, 10) : 0ull;
            long word = -2;
            if (*end == ':')
                word = std::strtol(end + 1, &end, 10);
            if (vb >= at)
            {
                const uint32_t stage = raw32(kStageNow), asked = raw32(kReloadStage), second = raw32(kReloadWord);
                std::fprintf(stderr, "[vr-test] tick %llu: the stage now %08x, the reload request %08x / %08x, its place %.1f %.1f %.1f; he is at %.1f %.1f %.1f\n",
                             static_cast<unsigned long long>(vb), stage, asked, second, real(kReloadPos), real(kReloadPos + 4u), real(kReloadPos + 8u), p.root.x, p.root.y, p.root.z);
                const float q[4] = {0, 0, 0, 1.0f};
                const uint32_t w2 = word == -2 ? second : static_cast<uint32_t>(word);
                std::memcpy(g_ram + (kReloadPos & 0x1FFFFFCu), f, 16);
                std::memcpy(g_ram + (kReloadQuat & 0x1FFFFFCu), q, 16);
                std::memcpy(g_ram + (kReloadWord & 0x1FFFFFCu), &w2, 4);
                std::memcpy(g_ram + (kReloadStage & 0x1FFFFFCu), &stage, 4);
                std::fprintf(stderr, "[vr-test] asked the game to reload stage %08x (second word %08x) with him at %.1f %.1f %.1f\n", stage, w2, f[0], f[1], f[2]);
                warps = *end == ';' ? end + 1 : "";
            }
        }
    }
    // ---- tests: SOTC_VR_TEST_MOUNT=<game clock tick> walks him to Agro from that tick on and gets on ----
    // (Agro's object comes from the game's own lookup, GAMEUTIL_get_horse_obj, called at a frame's start.)
    constexpr uint32_t kGetHorse = 0x01343718u;
    uint32_t g_horse = 0;
    long g_testMount = -1;
    bool riding(const Player &p)
    {
        const uint32_t horse = p.ok ? raw32(p.object + kPlayerHorse) : 0u;
        return horse != 0u && horse != p.object && inRam(horse, 0xA00u);
    }
    void testMount(const Player &p)
    {
        static bool told = false;
        static uint64_t since = 0, mountedAt = 0;
        const uint64_t vb = ps2_stats::vblanks.load(std::memory_order_relaxed);
        if (g_testMount < 0 || vb < static_cast<uint64_t>(g_testMount) || !p.ok)
            return;
        Body &b = g_body;
        if (riding(p))
        {
            // On the horse, by the frames since: 180 the stick forward with Cross tapped (a gallop), 480 to 600 the
            // stick to the right as well, 780 the stick let go, 960 Triangle (off again).
            if (!mountedAt)
            {
                mountedAt = b.frames;
                std::fprintf(stderr, "[vr-test] game frame %llu (tick %llu): he is on the horse (object %08x)\n", static_cast<unsigned long long>(b.frames),
                             static_cast<unsigned long long>(vb), raw32(p.object + kPlayerHorse));
            }
            const uint64_t k = b.frames - mountedAt;
            // (SOTC_VR_TEST_MOUNT_PLAIN=<stick>[,<spur every n frames>[,<until frame>]]: the stick ahead by that much and no more; no spur unless asked for)
            static const char *plain = std::getenv("SOTC_VR_TEST_MOUNT_PLAIN");
            if (plain)
            {
                char *end = nullptr;
                const float ahead = std::strtof(plain, &end);
                const uint64_t every = *end == ',' ? std::strtoull(end + 1, &end, 10) : 0u, until = *end == ',' ? std::strtoull(end + 1, nullptr, 10) : ~0ull;
                native_vr::holdStick(k >= 60u && ahead != 0.0f, 0.0f, ahead);
                if (every && k >= 60u && k < until && k % every == 0u)
                    native_vr::pressButtons(native_vr::kCross, 0.12);
                return;
            }
            // (SOTC_VR_TEST_MOUNT_SAVE=<slot>: a state from the saddle, for the riding tests)
            static const char *slot = std::getenv("SOTC_VR_TEST_MOUNT_SAVE");
            if (k == 150u && slot && *slot)
            {
                _putenv_s("PS2X_INPUT_SCRIPT", "");
                const bool ok = savestates::tryRequest(savestates::Action::Save, std::atoi(slot));
                std::fprintf(stderr, "[vr-test] game frame %llu: in the saddle: a state to slot %s %s\n", static_cast<unsigned long long>(b.frames), slot, ok ? "asked for" : "refused");
                slot = "";
            }
            // (SOTC_VR_TEST_MOUNT_TO=<x>,<z>: he rides that way over the ground, spurring all the time, and stays up)
            if (static const char *to = std::getenv("SOTC_VR_TEST_MOUNT_TO"); to)
            {
                V3 at, f;
                char *end = nullptr;
                const double tx = std::strtod(to, &end), tz = *end == ',' ? std::strtod(end + 1, &end) : 0.0;
                const uint64_t from = *end == ',' ? std::strtoull(end + 1, nullptr, 10) : 60u; // (a third number: from that frame on)
                if (!horseNow(at, f) || (k < from && from <= 60u))
                    return;
                if (k < from)
                {
                    const bool go = k >= 180u;
                    native_vr::holdStick(go, go && k >= 480u && k < 600u ? 0.7f : 0.0f, go ? 1.0f : 0.0f);
                    if (go && k % 30u == 0u)
                        native_vr::pressButtons(native_vr::kCross, 0.12);
                    if (k % 60u == 0u)
                        std::fprintf(stderr, "[vr-test] riding: he is at %.1f %.1f %.1f\n", at.x, at.y, at.z);
                    return;
                }
                const double off = leftOf(f, unit(V3{tx, 0, tz})), a = std::clamp(off, -0.9, 0.9);
                native_vr::holdStick(true, static_cast<float>(-std::sin(a)), static_cast<float>(std::cos(a)));
                if (k % 24u == 0u)
                    native_vr::pressButtons(native_vr::kCross, 0.12);
                if (k % 60u == 0u)
                    std::fprintf(stderr, "[vr-test] riding: he is at %.1f %.1f %.1f, %.0f deg off the way asked for\n", at.x, at.y, at.z, off * 180.0 / kPi);
                return;
            }
            const bool go = k >= 180u && k < 780u;
            native_vr::holdStick(go, go && k >= 480u && k < 600u ? 0.7f : 0.0f, go ? 1.0f : 0.0f);
            if (go && k % 30u == 0u)
                native_vr::pressButtons(native_vr::kCross, 0.12);
            if (k == 960u)
                native_vr::pressButtons(native_vr::kTriangle, 0.15);
            return;
        }
        if (mountedAt)
            return native_vr::holdStick(false, 0, 0);
        if (!inRam(g_horse, 0xA00u))
        {
            if (!told && (told = true))
                std::fprintf(stderr, "[vr-test] no horse object yet (the game's lookup gave %08x)\n", g_horse);
            return;
        }
        if (!since)
            since = b.frames;
        const V3 hp{real(g_horse + kPlayerPos), real(g_horse + kPlayerPos + 4u), real(g_horse + kPlayerPos + 8u)};
        // his side: a point beside the horse's middle first (the game mounts from a flank), then at the horse
        V3 hx, hy, hz;
        const uint32_t hq = raw32(g_horse + kPlayerRootQuat);
        if (inRam(hq, 16u))
            axesOf(Quat{-real(hq), -real(hq + 4u), -real(hq + 8u), real(hq + 12u)}, hx, hy, hz);
        const V3 side = level(hx);
        const V3 flankA = hp + side * 1.1, flankB = hp - side * 1.1;
        const V3 flank = length(level(flankA - p.root)) < length(level(flankB - p.root)) ? flankA : flankB;
        // (at his head or tail the way to the flank goes through him: out to the side first)
        const V3 along = level(hz), off = p.root - hp;
        const double lat = dot(off, side), lon = dot(off, along);
        const bool round = std::fabs(lat) < 1.0 && std::fabs(lon) > 0.5 && std::fabs(lon) < 4.0;
        const V3 toHorse = hp - p.root, toFlank = round ? side * (lat < 0 ? -2.0 : 2.0) : flank - p.root;
        const double dh = length(V3{toHorse.x, 0, toHorse.z}), df = length(V3{toFlank.x, 0, toFlank.z});
        static bool atFlank = false;
        if (df < 0.35 && !round)
            atFlank = true;
        if (round)
            atFlank = false;
        if (dh > 3.0)
            atFlank = false;
        // (up on the horse's back by a jump, his root above the horse's: down again, away from it)
        const bool onTop = toHorse.y < 0.25 && dh < 0.9;
        if (onTop)
            atFlank = false;
        const V3 go = level(onTop ? toHorse * -1.0 : atFlank ? toHorse : toFlank);
        const V3 view = turnLeft(b.fwd, headYaw());
        // (the game takes Triangle as getting on when he stands still close by the horse's side: seen in runs ride-1
        // and ride-4, where its control mode went to standing a few frames before; walking, or a step away, it is a jump)
        static uint64_t pressed = 0;
        static int still = 0;
        static int beside = 0; // (next to him for three quarters of a second and still not at the flank's point: tried from there)
        beside = !onTop && dh < 1.25 ? beside + 1 : 0;
        const bool close = !onTop && ((atFlank && dh < 0.80) || (!round && dh < 1.25 && beside % 120 >= 45)); // (from further off Triangle is a jump: run ride-6)
        still = close && raw32(p.object + 0x7E0u) == 0x018D99D0u ? still + 1 : 0;
        const double push = close ? 0.0 : 1.0;
        native_vr::holdStick(true, static_cast<float>(dot(go, right(view)) * push), static_cast<float>(dot(go, view) * push));
        if (still >= 4 && b.frames - pressed >= 30u)
        {
            pressed = b.frames;
            native_vr::pressButtons(native_vr::kTriangle, 0.15);
        }
        if ((b.frames - since) % 60u == 0u)
            std::fprintf(stderr, "[vr-test] game frame %llu: walking to the horse: it is %.2f away (%.2f up), its flank %.2f; %s; control mode %08x\n",
                         static_cast<unsigned long long>(b.frames), dh, toHorse.y, df, atFlank ? "at the flank: toward it, Triangle" : "to the flank", raw32(p.object + 0x7E0u));
    }

    // What the mod itself takes of a hand's grip and trigger this frame: the bow's string, a whistle.
    bool g_takenBow = false, g_takenWhistle[2] = {false, false};
    void applyTaken()
    {
        native_vr::setHandTaken(0, g_takenWhistle[0]);
        native_vr::setHandTaken(1, g_takenBow || g_takenWhistle[1] || g_takenStab);
    }
    // ---- Agro ----
    // Calling him: a hand held at the mouth (within 12 cm of a point 8 cm under and 8 cm before the eyes: RDRVR's
    // numbers) and its trigger squeezed afresh is the game's Cross, which on foot calls the horse.
    struct Whistle
    {
        bool in[2] = {false, false}, was[2] = {false, false};
        double last = -10;
        uint64_t calls = 0;
    } g_whistle;
    bool riding(const Player &p);
    void whistleFrame(const Player &p)
    {
        Whistle &w = g_whistle;
        const native_vr::Settings &s = native_vr::settings();
        float hp[3], hq[4];
        const bool can = s.whistle && native_vr::headPose(hp, hq) && !riding(p);
        V3 X, Y, Z;
        if (can)
            axesOf(Quat{hq[0], hq[1], hq[2], hq[3]}, X, Y, Z);
        for (int h = 0; h < 2; ++h)
        {
            const ArmState &st = g_arm[h];
            const bool trig = w.was[h] ? st.hand.trigger > 0.35f : st.hand.trigger > 0.55f, fresh = trig && !w.was[h];
            w.was[h] = trig;
            if (!can || !st.tracked)
            {
                w.in[h] = false;
                continue;
            }
            const V3 mouth = V3{hp[0], hp[1], hp[2]} - Y * 0.08 - Z * 0.08;
            const double d = length(V3{st.hand.pos[0], st.hand.pos[1], st.hand.pos[2]} - mouth);
            w.in[h] = d < (w.in[h] ? 0.15 : 0.12);
            const double now = wallSeconds();
            static int near = 0;
            if (!w.in[h] && fresh && d < 0.30 && near < 40 && ++near)
                std::fprintf(stderr, "[vr-ride] game frame %llu: the %s trigger squeezed %.2f m from the mouth: not a call (within 0.12 m it is)\n",
                             static_cast<unsigned long long>(g_body.frames), h ? "right" : "left", d);
            if (w.in[h] && fresh && now - w.last > 1.0)
            {
                w.last = now, ++w.calls;
                native_vr::pressButtons(native_vr::kCross, 0.15);
                native_vr::pulse(h, 0.5f, 0.06);
                std::fprintf(stderr, "[vr-ride] game frame %llu: the %s hand at the mouth (%.2f m from it), its trigger squeezed: Cross, the horse is called (%llu times so far)\n",
                             static_cast<unsigned long long>(g_body.frames), h ? "right" : "left", d, static_cast<unsigned long long>(w.calls));
            }
        }
        g_takenWhistle[0] = w.in[0], g_takenWhistle[1] = w.in[1];
        // ACTION_TRIGGER: the left trigger, squeezed away from the mouth, is the game's Circle for as long as it is
        // held: the prayer at a save shrine (the game saves there), and the sword held up to the light. With the
        // new buttons no button gives Circle in play, and without it the game cannot be saved.
        {
            static bool on = false, wasL = false;
            static uint64_t times = 0;
            const bool trig = w.was[0], fresh = trig && !wasL;
            wasL = trig;
            if (!trig || !s.actionTrigger || !g_arm[0].tracked)
                on = false;
            else if (fresh && !w.in[0])
            {
                on = true;
                native_vr::pulse(0, 0.3f, 0.04);
                if (++times <= 60)
                    std::fprintf(stderr, "[vr-hands] game frame %llu: the left trigger squeezed: Circle held (the game's action: a prayer at a save shrine, the sword held up) (%llu times so far)\n",
                                 static_cast<unsigned long long>(g_body.frames), static_cast<unsigned long long>(times));
            }
            g_holdAction = on ? static_cast<uint32_t>(native_vr::kCircle) : 0u;
            applyHold();
        }
    }
    // Once a game frame: is he on the horse, and the view's glide between his head and the place over the horse.
    void rideStep(const Player &p, double dt, double userTurn)
    {
        Body &b = g_body;
        const native_vr::Settings &s = native_vr::settings();
        const bool ride = s.ride && riding(p);
        const double now = wallSeconds();
        if (ride != b.rideWas)
        {
            b.rideWas = ride, b.rideEver = true, b.rideSince = now, b.rideFaced = false, b.horseHave = false;
            if (ride)
                b.horse = raw32(p.object + kPlayerHorse), b.seatHave = false, ++b.rides;
            std::fprintf(stderr, "[vr-ride] game frame %llu: he %s (control mode %08x): the view glides %s\n", static_cast<unsigned long long>(b.frames),
                         ride ? "gets on the horse" : "gets off the horse", raw32(p.object + 0x7E0u), ride ? "to its place over the horse" : "back to his head");
        }
        const double since = now - b.rideSince;
        // RIDE_FADE (off): the picture is dark while he climbs on (control mode 018da168, about 1.9 s) or off (018d9d00,
        // about 1 s) and for a quarter second after, 3 s at most: the view glides between his head and the seat
        // then, through his own swinging body (pictures of run ride-7). Until 2026-12-23 it was dark always, and a leap from
        // Agro to a colossus was made blind: "when we get on and jump off, we are blinded" (a player at the fourth). Now his
        // body is left out of the picture for that time, all but the arms, and the view is brought to him sooner in a leap (9c40):
        // in half a second he was seen flying off ahead (run ag-leap).
        const uint32_t mode = raw32(p.object + 0x7E0u);
        static double darkUntil = 0;
        if (b.rideEver && since < 3.0 && (since < 0.3 || mode == 0x018DA168u || mode == 0x018D9D00u))
            darkUntil = now + 0.25;
        native_vr::setDim(b.rideEver && since < 3.25 && now < darkUntil ? s.rideFade : 0.0f);
        const bool leap = !ride && mode == 0x018D9C40u;
        g_rideSwing = b.rideEver && since < 3.25 && (since < (ride ? 1.0 : 0.6) || mode == 0x018DA168u || mode == 0x018D9D00u || mode == 0x018D9C40u);
        const double step = dt / (ride ? 0.9 : leap ? 0.2 : 0.5);
        b.rideW = std::clamp(b.rideW + (ride ? step : -step), 0.0, 1.0);
        V3 hp, f;
        if (!ride || !horseNow(hp, f))
            return native_vr::setStickYaw(false, 0.0f);
        // his head from the horse, in the horse's level frame, slowed over half a second: a gallop's bob is left out
        const V3 d = p.head - hp, local{dot(d, right(f)), d.y, dot(d, f)};
        if (!b.seatHave)
            b.seat = local, b.seatHave = true;
        else
            b.seat = b.seat + (local - b.seat) * (1.0 - std::exp(-dt / 0.5));
        // (tests: SOTC_VR_TEST_SEAT=1: where his head is, where the view is, and the horse's bones nearest to it, in the horse's frame)
        if (static const bool tell = std::getenv("SOTC_VR_TEST_SEAT") != nullptr; tell && b.frames % 3u == 0u)
        {
            const uint32_t hm = raw32(b.horse + kPlayerMatrices);
            int best = -1;
            double least = 1e9;
            V3 bl, top{0, -1e9, 0};
            int topAt = -1;
            for (uint32_t i = 0; i < 80u && inRam(hm + i * 0x40u, 0x40u); ++i)
            {
                const V3 q = bonePos(hm, i) - hp, l{dot(q, right(f)), q.y, dot(q, f)};
                if (!finite(q) || length(q) > 5.0)
                    continue;
                if (l.y > top.y)
                    top = l, topAt = static_cast<int>(i);
                const double n = length(l - b.seat);
                if (n < least)
                    least = n, best = static_cast<int>(i), bl = l;
            }
            static V3 was = hp;
            const double sp = length(V3{hp.x - was.x, 0, hp.z - was.z}) / 3.0;
            was = hp;
            std::fprintf(stderr, "[vr-seat] game frame %llu mode %04x speed %.3f; his head %.2f %.2f %.2f; the seat %.2f %.2f %.2f; the horse's bone %d nearest, %.2f from it, at %.2f %.2f %.2f; its highest %d at %.2f %.2f %.2f\n",
                         static_cast<unsigned long long>(b.frames), mode & 0xFFFFu, sp, local.x, local.y, local.z, b.seat.x, b.seat.y, b.seat.z, best, least, bl.x, bl.y, bl.z, topAt, top.x, top.y, top.z);
        }
        // The horse's heading, slowed. Half a second after he is up the view is turned so the head looks along the
        // horse; from then the play space turns as the horse turns (RIDE_TURN). On the horse the left stick reaches
        // the game as it is held, not turned by the head's way: he can look about freely while the stick steers (as
        // RDRVR does).
        if (!b.horseHave)
            b.horseFwd = f, b.horseHave = true;
        else
        {
            const V3 m = level(b.horseFwd + (f - b.horseFwd) * (1.0 - std::exp(-dt / 0.25)));
            b.horseFwd = length(m) > 0.2 ? unit(m) : f;
        }
        if (!b.rideFaced && since >= 0.45)
        {
            b.rideFaced = true;
            b.rideYaw0 = s.rideTurn ? headYaw() : leftOf(b.fwd, b.horseFwd); // (the head will look along the horse)
        }
        // RIDE_LOCK: the right stick pushed up turns the view to the colossus and keeps it there, whichever way Agro
        // goes; pushed up again (or the colossus gone, or dead) the view looks along Agro again. The left stick rides
        // as before. The first turn is made at once with snap turning, else at the smooth turn's speed.
        {
            static bool armed = false, on = false, swing = false;
            static double yaw = 0;
            static V3 way;
            static uint64_t times = 0, told = 0;
            static const char *test = std::getenv("SOTC_VR_TEST_LOCK");       // (tests: <tick>[,<tick>...]: the stick pushed up then)
            static const char *testAt = std::getenv("SOTC_VR_TEST_LOCK_AT"); // (tests: <x>,<z>: a point that far from the horse as it is at the first push)
            static V3 testPoint;
            static bool testHave = false;
            const double up = native_vr::upStick(), x = native_vr::turnStick();
            bool fresh = armed && up > 0.75 && std::fabs(x) < 0.4;
            if (up < 0.3)
                armed = true;
            if (fresh)
                armed = false;
            if (test && *test && ps2_stats::vblanks.load(std::memory_order_relaxed) >= std::strtoull(test, nullptr, 10))
                fresh = true, test = std::strchr(test, ',') ? std::strchr(test, ',') + 1 : "";
            if (testAt && fresh && !testHave)
            {
                char *end = nullptr;
                const double tx = std::strtod(testAt, &end), tz = *end == ',' ? std::strtod(end + 1, nullptr) : 0.0;
                testPoint = hp + V3{tx, 0, tz}, testHave = true;
            }
            const bool have = testHave || (g_look.have && !g_look.dead && b.frames - g_look.frame < 60u);
            const V3 whole = (testHave ? testPoint : g_look.at) - hp, to{whole.x, 0, whole.z}; // (level, its length kept)
            const auto say = [&](const char *what)
            {
                if (++told <= 200u)
                    std::fprintf(stderr, "[vr-ride] game frame %llu: %s (the colossus %.1f away, %.0f deg left of Agro's way; %llu locks so far)\n", static_cast<unsigned long long>(b.frames), what,
                                 have ? length(to) : 0.0, have ? leftOf(b.horseFwd, unit(to)) * 180.0 / kPi : 0.0, static_cast<unsigned long long>(times));
            };
            if (since < 0.1)
                on = swing = false;
            if (s.rideLock && b.rideFaced && fresh && !on)
            {
                if (have && length(to) > 2.0)
                    on = true, swing = true, yaw = headYaw(), way = unit(to), ++times, native_vr::pulse(1, 0.5f, 0.06), say("the view is locked on the colossus");
                else
                    say("the right stick up, but no colossus to lock on");
            }
            else if (on && (fresh || !have || !s.rideLock))
                on = false, swing = true, b.rideYaw0 = headYaw(), native_vr::pulse(1, 0.3f, 0.04), say(fresh ? "the lock is let go: the view looks along Agro" : "the colossus is gone: the lock ends");
            const double most = swing && s.turn == 1 ? 10.0 : (swing ? std::max(90.0, static_cast<double>(s.turnSpeed)) : 180.0) * kPi / 180.0 * dt;
            if (on)
            {
                if (length(to) > 2.0) // (nearer than that its bearing means nothing)
                {
                    const V3 m = way + (unit(to) - way) * (1.0 - std::exp(-dt / 0.12));
                    way = length(m) > 0.2 ? unit(m) : unit(to);
                }
                yaw -= userTurn; // (a turn by the right stick is kept, as on Agro without the lock)
                const double need = leftOf(b.fwd, turnLeft(way, -yaw));
                b.pendingTurn = std::clamp(need, -most, most);
                if (std::fabs(need) <= most)
                    swing = false;
            }
            else if (swing && b.rideFaced && s.rideTurn)
            {
                b.rideYaw0 -= userTurn;
                const double need = leftOf(b.fwd, turnLeft(b.horseFwd, -b.rideYaw0));
                b.pendingTurn = std::clamp(need, -most, most);
                if (std::fabs(need) <= most)
                    swing = false;
            }
            static const bool each = std::getenv("SOTC_VR_TEST_LOCK") != nullptr;
            if (each && b.frames % 20u == 0u)
                std::fprintf(stderr, "[vr-lock] game frame %llu: %s%s; he looks %.0f deg left of the point, %.0f left of Agro's way; %.1f away; view turned %.1f deg this frame\n", static_cast<unsigned long long>(b.frames),
                             on ? "on" : "off", swing ? ", swinging" : "", have ? leftOf(unit(to), turnLeft(b.fwd, headYaw())) * 180.0 / kPi : 0.0, leftOf(b.horseFwd, turnLeft(b.fwd, headYaw())) * 180.0 / kPi, length(to), b.pendingTurn * 180.0 / kPi);
            if (on || swing)
                return native_vr::setStickYaw(true, static_cast<float>(leftOf(b.fwd, b.horseFwd)));
        }
        if (b.rideFaced && s.rideTurn)
        {
            b.rideYaw0 -= userTurn; // (a snap turn, a smooth turn or a recentre made on the horse is kept)
            b.pendingTurn = leftOf(b.fwd, turnLeft(b.horseFwd, -b.rideYaw0)); // (made at the next frame's start)
        }
        native_vr::setStickYaw(true, static_cast<float>(leftOf(b.fwd, b.horseFwd)));
    }

    bool bowLine(V3 &aim)
    {
        const Bow &w = g_bow;
        if (!w.drawing || !w.lineOn)
            return false;
        aim = w.aim;
        return true;
    }
    // The bow drawn: on foot; in the saddle; in the saddle drawn all the way (after about 34 frames, held for as long as
    // Square is). Without the last one the string was let go by itself at every full draw on the horse (a player's
    // video, 2026-12-24: an arrow every 0.8 s; runs hc0, hc1).
    bool bowDrawn(uint32_t mode) { return mode == 0x018D9B80u || mode == 0x018DA270u || mode == 0x018DA258u; }
    void bowRest()
    {
        Bow &w = g_bow;
        if (w.drawing && w.told < 400u && ++w.told)
            std::fprintf(stderr, "[vr-bow] game frame %llu: the draw ends (the bow or a hand is gone): Square let go\n", static_cast<unsigned long long>(g_body.frames));
        if (w.drawing)
            w.releasedAt = g_body.frames;
        w.drawing = w.near = w.lineOn = false;
        g_holdBow = 0u;
        applyHold();
        g_takenBow = false;
    }
    void bowFrame(const Player &p, V3 origin)
    {
        Bow &w = g_bow;
        Body &b = g_body;
        const native_vr::Settings &s = native_vr::settings();
        const ArmState &L = g_arm[0], &R = g_arm[1];
        const bool out = raw32(kSelectWeapon) == 4u && g_weapons.want == 0u;
        const bool trig = w.trigWas ? R.hand.trigger > 0.35f : R.hand.trigger > 0.55f, grip = w.gripWas ? R.hand.grip > 0.35f : R.hand.grip > 0.60f;
        const bool trigFresh = trig && !w.trigWas, gripFresh = grip && !w.gripWas;
        w.trigWas = trig, w.gripWas = grip;
        // (while he hangs, or a hand has taken hold in the air, a squeeze is the climb's: the string is not taken)
        if (!s.bow || !out || !L.tracked || !R.tracked || !p.ok || g_climb.hanging || (g_climb.air && (g_climb.grab[0] || g_climb.grab[1])))
            return bowRest();
        const float d[3] = {L.hand.pos[0] - R.hand.pos[0], L.hand.pos[1] - R.hand.pos[1], L.hand.pos[2] - R.hand.pos[2]};
        const double sep = std::sqrt(static_cast<double>(d[0]) * d[0] + static_cast<double>(d[1]) * d[1] + static_cast<double>(d[2]) * d[2]);
        // The bow hand must be held out: a quarter metre or more from the head's upright line and not more than half
        // a metre under the eyes. Hanging at the side it is next to the left hip's holster, and a squeeze of the
        // other hand there is the holster's (the bow put away), not the string's.
        float hp[3], hq[4];
        const bool head = native_vr::headPose(hp, hq);
        const double out2 = head ? std::hypot(static_cast<double>(L.hand.pos[0]) - hp[0], static_cast<double>(L.hand.pos[2]) - hp[2]) : 1.0,
                     under = head ? static_cast<double>(hp[1]) - L.hand.pos[1] : 0.0;
        const bool held = out2 >= 0.25 && under <= 0.50;
        const bool close = sep < s.bowNock + (w.near ? 0.04 : 0.0);
        if (close && !held && !w.drawing && trigFresh && ++w.refusedLow && w.told < 400u && ++w.told)
            std::fprintf(stderr, "[vr-bow] game frame %llu: the trigger squeezed at the bow hand, refused: the bow hand is not held out (%.2f m from the head's line, %.2f under the "
                                 "eyes; 0.25 or more and 0.50 or less is held out)\n",
                         static_cast<unsigned long long>(b.frames), out2, under);
        w.near = close && (held || w.drawing);
        // (near the bow hand the right hand's squeeze is the string's: not the game's grab, not a holster's)
        g_takenBow = w.near || w.drawing;
        const auto say = [&](const char *what)
        {
            if (w.told < 400u && ++w.told)
                std::fprintf(stderr, "[vr-bow] game frame %llu: %s (the hands are %.2f m apart; within %.2f the string can be taken)\n", static_cast<unsigned long long>(b.frames), what,
                             sep, static_cast<double>(s.bowNock));
        };
        const double now = wallSeconds();
        if (!w.drawing && (trigFresh || gripFresh))
        {
            const bool justOut = ps2_stats::vblanks.load(std::memory_order_relaxed) - g_weapons.drawnAt < 30u; // 0.5 s after a squeeze at a holster
            // (the trigger takes the string wherever the string hand is, while the bow hand is held out: in the
            // player's first session all three of their squeezes were 0.24 to 0.61 m from the bow hand and refused,
            // and they shot with the button instead. The grip, which is also the game's grab, still has to be near.)
            const bool anywhere = trigFresh && s.bowTrigger && held;
            if (!w.near && !anywhere)
            {
                if (trigFresh)
                    ++w.refusedFar, say(held ? "the trigger squeezed with the bow out, refused: the string hand is not at the bow hand (BOW_TRIGGER is off)"
                                             : "the trigger squeezed with the bow out, refused: the bow hand is not held out and the string hand is not at it");
            }
            else if (justOut)
                ++w.refusedDrawn, say("a squeeze at the bow hand refused: the bow was just taken out");
            else
            {
                w.drawing = true, w.by = trigFresh ? 1 : 2, w.began = now, w.aimHave = false, ++w.nocks;
                if (!w.near)
                    ++w.nocksFar;
                faceBody(); // (on foot: he turns to where the body under the head faces, and the game's aim starts there)
                native_vr::pulse(1, 0.45f, 0.04);
                native_vr::pulse(0, 0.25f, 0.03);
                say(w.by == 1 ? "the string is taken with the trigger: Square held" : "the string is taken with the grip: Square held");
            }
        }
        if (w.drawing && g_probe && b.frames % 15u == 0u)
            bowProbe("drawing");
        if (w.drawing)
        {
            w.lineOn = s.bowArrow || sep >= (w.lineOn ? 0.12 : 0.16);
            if (s.bowArrow)
            {
                // (one way for the hands, the arrow and the shot from the moment the string is taken: the way the bow hand
                // points while the hands are together, the line between them from 24 cm on, and never a jump from one to
                // the other)
                const V3 points = handAsk(L.hand, kArm[0].side, origin).fingers, line = sep > 1e-4 ? unit(playToWorld(d)) : points;
                const double u = std::clamp((sep - 0.10) / 0.14, 0.0, 1.0), share = u * u * (3.0 - 2.0 * u) * std::clamp((now - w.began) / 0.15, 0.0, 1.0);
                const V3 mix = points * (1.0 - share) + line * share;
                w.aim = length(mix) > 0.1 ? unit(mix) : line, w.aimHave = true;
            }
            else if (sep >= 0.12)
                w.aim = unit(playToWorld(d)), w.aimHave = true;
            else if (!w.aimHave)
                w.aim = handAsk(L.hand, kArm[0].side, origin).fingers; // (not drawn apart yet: the way the bow hand points)
            w.from = origin + playToWorld(L.hand.pos) * (1.0 / native_vr::worldScale());
            w.pull = sep;
            if (!(w.by == 1 ? trig : grip))
            {
                g_shot = g_line; // (the line of the last frame drawn before the string was let go)
                w.drawing = w.lineOn = false, w.releasedAt = b.frames, ++w.shots;
                native_vr::pulse(1, 0.7f, 0.05);
                native_vr::pulse(0, 0.5f, 0.05);
                char line[160];
                std::snprintf(line, sizeof line, "the string is let go after %.2f s: Square let go, the arrow's way %.2f %.2f %.2f", now - w.began, w.aim.x, w.aim.y, w.aim.z);
                say(line);
            }
        }
        // The game begins its draw at the press of Square, and a press that falls on the very frame it leaves its
        // after-shot state is lost: Square stays held and nothing is drawn (run b1-bow: twice in 12 takes, each time
        // the press came on the frame of 018d9b98 -> 018d99d0). So while the string is held and the game is in
        // neither of its drawn states, Square is let go for two frames in every twelve and pressed again.
        bool press = w.drawing;
        if (w.drawing)
        {
            const uint32_t object = raw32(kPlayerPointer), mode = inRam(object, 0xA00u) ? raw32(object + 0x7E0u) : 0u;
            const bool drawn = bowDrawn(mode);
            w.heldFrames = drawn ? 0u : w.heldFrames + 1u;
            if (!drawn && w.heldFrames >= 10u && w.heldFrames % 12u >= 10u)
            {
                press = false;
                if (w.heldFrames % 12u == 10u && ++w.again && w.told < 400u && ++w.told)
                    std::fprintf(stderr, "[vr-bow] game frame %llu: the string is held and the game has not begun its draw after %u frames (control mode %08x): Square pressed again\n",
                                 static_cast<unsigned long long>(b.frames), w.heldFrames, mode);
            }
        }
        else
            w.heldFrames = 0u;
        g_holdBow = press ? static_cast<uint32_t>(native_vr::kSquare) : 0u;
        applyHold();
    }
    void bowReport()
    {
        if (g_pieces.lines || g_marker.sword)
            std::fprintf(stderr, "[vr-bow] so far: the arrow's line made %llu times; arrows laid on it %llu times, halves of the string %llu, a second arrow left alone %llu; aim points: bow %llu, sword %llu, of them on something %llu, rays cut short %llu\n",
                         static_cast<unsigned long long>(g_pieces.lines), static_cast<unsigned long long>(g_pieces.arrows), static_cast<unsigned long long>(g_pieces.strings), static_cast<unsigned long long>(g_pieces.second),
                         static_cast<unsigned long long>(g_marker.bow), static_cast<unsigned long long>(g_marker.sword), static_cast<unsigned long long>(g_marker.hits), static_cast<unsigned long long>(g_marker.lost));
        if (g_body.steadyN)
            std::fprintf(stderr, "[vr-steady] holding on: %llu frames steadied so far; his head moved %.3f a frame on average, the view %.3f (now %.2f from his head, the steadying %.0f %% on)\n",
                         static_cast<unsigned long long>(g_body.steadyN), g_body.steadyIn / static_cast<double>(g_body.steadyN), g_body.steadyOut / static_cast<double>(g_body.steadyN),
                         length(g_body.steadyPos - g_steadyLast), g_body.steadyW * 100.0);
        const Bow &w = g_bow;
        if (g_bowMoved)
            std::fprintf(stderr, "[vr-bow] the resting bow was put in his left hand %llu times so far (each time the game placed it on his right); left in the right hand %llu times\n", static_cast<unsigned long long>(g_bowMoved), static_cast<unsigned long long>(g_bowLeft));
        if (w.again)
            std::fprintf(stderr, "[vr-bow] Square was pressed again %llu times so far, the game not having begun its draw\n", static_cast<unsigned long long>(w.again));
        if (w.nocks || w.gameDraws || w.refusedFar || w.refusedLow)
            std::fprintf(stderr, "[vr-bow] so far: the string taken %llu times (%llu of them with the hands apart), let go %llu; refused %llu far from the bow hand, %llu with the bow hand not held out, %llu just taken out; the game began %llu draws and "
                                 "let %llu arrows go, %llu of them sent along the hands' line (the game's own way was %.1f deg off on average, %.1f at most)\n",
                         static_cast<unsigned long long>(w.nocks), static_cast<unsigned long long>(w.nocksFar), static_cast<unsigned long long>(w.shots), static_cast<unsigned long long>(w.refusedFar),
                         static_cast<unsigned long long>(w.refusedLow), static_cast<unsigned long long>(w.refusedDrawn), static_cast<unsigned long long>(w.gameDraws), static_cast<unsigned long long>(w.gameArrows),
                         static_cast<unsigned long long>(w.steered), w.offN ? w.offSum / static_cast<double>(w.offN) : 0.0, w.offMax);
    }

    void leaveFirst(const char *why)
    {
        Body &b = g_body;
        if (b.first)
        {
            std::fprintf(stderr, "[vr-body] game frame %llu: third person (%s)\n", static_cast<unsigned long long>(b.frames), why);
            b.cutFrames = 3;
        }
        b.first = false;
        b.have = false;
        b.bodyHave = false;
        b.bodyBlend = 0;
        b.anchor.valid = false;
        b.pendingTurn = 0;
        native_vr::setMotion(0.0f);
        native_vr::setFirstPerson(false, 0.0f);
    }

    // Tests: SOTC_VR_TEST_TOGGLE=vblank,vblank,... asks for the other view at those game clock ticks, as holding
    // both sticks in does (a script has no controllers to hold).
    bool testToggle()
    {
        static std::vector<uint64_t> at;
        static size_t next = 0;
        static bool read = false;
        if (!read)
        {
            read = true;
            if (const char *c = std::getenv("SOTC_VR_TEST_TOGGLE"))
                for (char *end = nullptr; *c; c = *end ? end + 1 : end)
                {
                    at.push_back(std::strtoull(c, &end, 10));
                    if (end == c)
                        break;
                }
        }
        if (next >= at.size() || ps2_stats::vblanks.load(std::memory_order_relaxed) < at[next])
            return false;
        ++next;
        return true;
    }

    // The game built this frame's camera (`cam`: its own clip and view). Game thread.
    void bodyStep(const Player &p, double dt, float carried);
    void keepReport();
    void cameraBuilt(const native_vr::FrameCamera &cam, float bars)
    {
        Body &b = g_body;
        const native_vr::Settings &s = native_vr::settings();
        b.managerRan = true;
        if (native_vr::takeViewToggle() || testToggle())
        {
            b.chosen = !b.chosen;
            std::fprintf(stderr, "[vr-body] the player asked for %s person\n", b.chosen ? "first" : "third");
        }
        const float carried = native_vr::takeRecentreYaw();
        const uint64_t vblank = ps2_stats::vblanks.load(std::memory_order_relaxed);
        const double dt = std::clamp(static_cast<double>(vblank - b.lastVblank), 1.0, 6.0) / 59.94;
        b.lastVblank = vblank;

        const native_vr::Intrinsics in = native_vr::intrinsics(cam);
        const Player p = player();
        // The game's own camera stands by him in play (a few metres off). Far from him it is showing something else
        // with no bars up (the title screen's flight over the land): not first person.
        bool near = false;
        if (in.ok && p.ok)
        {
            const V3 tr{cam.view[12], cam.view[13], cam.view[14]};
            const V3 eye{-(cam.view[0] * tr.x + cam.view[1] * tr.y + cam.view[2] * tr.z), -(cam.view[4] * tr.x + cam.view[5] * tr.y + cam.view[6] * tr.z),
                         -(cam.view[8] * tr.x + cam.view[9] * tr.y + cam.view[10] * tr.z)};
            near = length(eye - p.head) < 40.0;
        }
        const bool can = s.firstPerson && b.chosen && s.eyeMode == native_vr::EyeMode::Gameplay && in.ok && p.ok && !(bars > 0.0f) && near;
        b.calm = can ? b.calm + 1 : 0;
        if (!can || b.calm < 3)
        {
            leaveFirst(!s.firstPerson || !b.chosen ? "chosen" : bars > 0.0f ? "a cutscene" : !p.ok ? "no player" : !near ? "the camera is not with him" : "settling");
            armsFrame(p, dt, p.ok ? playOrigin(p) : V3{});
            weaponsFrame(dt, false);
            g_holdAction = 0u;
            swordRest();
            bowRest();
            g_takenWhistle[0] = g_takenWhistle[1] = false;
            g_attach.w = 0.0;
            applyTaken();
            native_vr::setDim(0.0f);
            native_vr::setSkinDark(0.0f), g_skinPush = V3{};
            native_vr::setStickYaw(false, 0.0f);
            b.rideW = 0, b.rideWas = false, g_rideSwing = false;
            return;
        }
        // the game camera's forward and right in the world (a camera-space direction c is view^T x (sign x c) there)
        const auto world = [&](double cx, double cy, double cz)
        {
            const double c[3] = {in.sign[0] * cx, in.sign[1] * cy, in.sign[2] * cz};
            return V3{cam.view[0] * c[0] + cam.view[1] * c[1] + cam.view[2] * c[2], cam.view[4] * c[0] + cam.view[5] * c[1] + cam.view[6] * c[2],
                      cam.view[8] * c[0] + cam.view[9] * c[1] + cam.view[10] * c[2]};
        };
        const V3 cf = level(world(0, 0, -1)), cr = level(world(1, 0, 0));
        if (length(cf) > 0.5 && length(cr) > 0.5)
        {
            b.camF = cf, b.camR = cr;
            b.hand = dot(cross(cf, kUp), cr) >= 0.0 ? 1.0 : -1.0;
        }
        const V3 rel = p.head - p.root;
        const bool jumped = b.have && length(p.root - b.lastRoot) > 4.0;
        if (!b.first || !b.have || jumped)
        {
            // into first person (or a jump: a respawn, a new place): the view looks where the game's camera looks
            b.off = rel;
            b.steadyPos = steadyTarget(p, b.off), b.steadyVel = V3{0, 0, 0}, b.steadyHave = true, b.steadyW = 0;
            b.bobY = (p.root + b.off).y, b.bobW = 0;
            b.fwd = turnLeft(b.camF, -headYaw());
            b.have = true;
            b.cutFrames = 3;
            b.snapArmed = false;
            b.bodyHave = false;
            bodyStep(p, dt, 0.0f);
            b.statRoot = p.root;
            b.statAlong = b.statAcross = 0;
            std::fprintf(stderr, "[vr-body] game frame %llu: first person%s; Wander at %.2f %.2f %.2f, his head %.3f over his hips (%.3f %.3f %.3f), world %s-handed\n",
                         static_cast<unsigned long long>(b.frames), jumped ? " (a jump)" : "", p.root.x, p.root.y, p.root.z, rel.y, rel.x, rel.y, rel.z,
                         b.hand > 0 ? "right" : "left");
        }
        else
        {
            b.off = nextOff(b.off, headRel(p), dt);
            b.stepDt = dt;
            {
                const native_vr::Settings &st = native_vr::settings();
                const V3 target = steadyTarget(p, b.off), before = b.steadyPos;
                const bool hold = st.climbSteady > 0.0f && (g_testSteady || holdMode(raw32(p.object + 0x7E0u)));
                static V3 lastTarget;
                if (hold || b.steadyW > 0.0)
                {
                    const Steady n = steadyNext(b.steadyPos, b.steadyVel, target, dt);
                    b.steadyPos = n.pos, b.steadyVel = n.vel;
                    b.steadyIn += length(target - lastTarget), b.steadyOut += length(b.steadyPos - before), ++b.steadyN;
                }
                else
                    b.steadyVel = dt > 0.0 ? (target - b.steadyPos) * (1.0 / dt) : V3{0, 0, 0}, b.steadyPos = target; // (on his head, going at its speed: ready)
                lastTarget = target;
                g_steadyLast = target;
                // (on in a quarter second, off in half a second)
                b.steadyW = std::clamp(b.steadyW + (hold ? dt / 0.25 : -dt / 0.5), 0.0, 1.0);
                // (HEAD_BOB off: on foot only; holding on and riding have their own steadying)
                const bool flat = !st.headBob && !hold && b.rideW <= 0.0;
                b.bobY = flat || b.bobW > 0.0 ? bobNext(b.bobY, (p.root + b.off).y, dt) : (p.root + b.off).y;
                {
                    static double lastT = 0, lastV = 0, sumT = 0, sumV = 0;
                    static uint64_t n = 0;
                    const double ty = (p.root + b.off).y;
                    if (flat && b.bobW >= 1.0)
                    {
                        sumT += std::fabs(ty - lastT), sumV += std::fabs(b.bobY - lastV);
                        if (++n % 300u == 0u)
                            std::fprintf(stderr, "[vr-bob] head bob off: over %llu frames on foot his head's height moved %.4f a frame on average, the view's %.4f\n",
                                         static_cast<unsigned long long>(n), sumT / static_cast<double>(n), sumV / static_cast<double>(n));
                    }
                    lastT = ty, lastV = b.bobY;
                }
                b.bobW = std::clamp(b.bobW + (flat ? dt / 0.3 : -dt / 0.3), 0.0, 1.0);
            }
            bodyStep(p, dt, carried);
            // Turns are made at the next frame's start (sotcVrBodyFrameEnd), so a frame's arms, posed before its
            // camera, and its view always share one forward.
            if (carried != 0.0f)
                b.pendingTurn += carried; // a recentre: the view keeps looking the same way in the world
            // turning: the right stick (it does not reach the game in first person)
            const double x = native_vr::turnStick();
            bool turning = false;
            if (s.turn == 1)
            {
                if (b.snapArmed && std::fabs(x) > 0.7)
                {
                    b.pendingTurn += (x > 0 ? -1.0 : 1.0) * s.snapDeg * kPi / 180.0;
                    b.snapArmed = false;
                }
                else if (std::fabs(x) < 0.3)
                    b.snapArmed = true;
            }
            else if (s.turn == 2 && std::fabs(x) > 0.15)
                b.pendingTurn += -x * s.turnSpeed * kPi / 180.0 * dt, turning = true;
            // (the comfort vignette: how fast he moves, a run or more is 1)
            native_vr::setMotion(turning ? 1.0f : static_cast<float>(std::clamp(length(p.root - b.lastRoot) / dt / 3.0, 0.0, 1.0)));
        }
        b.first = true;
        b.lastRoot = p.root;
        rideStep(p, dt, b.pendingTurn); // (the turns asked for this frame: the right stick's, a recentre's)
        tieStep(p, dt);
        if (static const char *je = std::getenv("SOTC_VR_TEST_JUMP_EVERY"); je && *je && p.ok)
        {
            // (tests, SOTC_VR_TEST_JUMP_EVERY=<frames>: B whenever he holds fur at rest, that many frames after the
            // last press - a climb up a colossus by leaps, to reach its ledges)
            static const uint64_t every = std::strtoull(je, nullptr, 10);
            static uint64_t last = 0;
            static const bool onEdge = std::getenv("SOTC_VR_TEST_JUMP_EDGE") != nullptr; // (B on a ledge's edge instead, 3 frames into a hang)
            static uint64_t edgeFor = 0;
            const uint32_t m = raw32(p.object + 0x7E0u);
            edgeFor = m == 0x018D9FB8u ? edgeFor + 1 : 0;
            if ((onEdge ? edgeFor == 3u : m == 0x018D9EB0u) && b.frames - last >= every)
            {
                last = b.frames;
                native_vr::pressButtons(native_vr::kTriangle, 0.15);
                std::fprintf(stderr, "[vr-test] game frame %llu: B pressed (a leap up the fur); his root %.2f %.2f %.2f\n", static_cast<unsigned long long>(b.frames), p.root.x, p.root.y, p.root.z);
            }
        }
        if (static const char *ja = std::getenv("SOTC_VR_TEST_JUMP_AT"); ja && *ja && p.ok)
        {
            // (tests, SOTC_VR_TEST_JUMP_AT=<game frame>[,<held for, s>]: Triangle then, and where his root goes after)
            static const uint64_t when = std::strtoull(ja, nullptr, 10);
            static const double held = std::strchr(ja, ',') ? std::atof(std::strchr(ja, ',') + 1) : 0.15;
            static V3 from;
            if (b.frames == when)
                native_vr::pressButtons(native_vr::kTriangle, held), from = p.root;
            if (b.frames >= when && b.frames <= when + 150u && (b.frames - when) % 10u == 0u)
            {
                V3 X, Y, Z;
                const bool ax = rootAxes(p.object, X, Y, Z);
                const V3 d = p.root - from;
                std::fprintf(stderr, "[vr-jump] %llu (+%llu) mode %04x: his root went %.2f %.2f %.2f from the press (units)%s\n", static_cast<unsigned long long>(b.frames),
                             static_cast<unsigned long long>(b.frames - when), raw32(p.object + 0x7E0u) & 0xFFFFu, d.x, d.y, d.z, ax ? "" : " (no surface axes)");
            }
        }
        for (int h = 0; h < 2 && p.ok; ++h)
        {
            // (the count of results for the hands: build ded030c5 left each hand as far from its wrist as his body was
            // drawn from the game's place - "my hands started tweaking out and coming out of my wrist", the player)
            const double d = length(bonePos(p.matrices, kArm[h].wrist + 1u) - bonePos(p.matrices, kArm[h].wrist));
            if (std::isfinite(d))
                g_attach.handMin[h] = std::min(g_attach.handMin[h], d), g_attach.handMax[h] = std::max(g_attach.handMax[h], d);
        }
        {
            // (his body under the view, CLIMB_BODY: on while a hand holds, off again at the pace the view glides back)
            Attach &a = g_attach;
            const uint32_t mode = raw32(p.object + 0x7E0u);
            const bool inAir = mode == 0x018D9BF8u || mode == 0x018D9C10u || mode == 0x018D9C58u || mode == 0x018D9C88u || mode == 0x018D9CB8u;
            a.w = g_tie.have ? std::min(1.0, a.w + dt / 0.2) : a.w * std::exp(-dt / (inAir ? 0.45 : 0.10));
            if (a.w < 0.01)
                a.w = 0.0;
        }
        const V3 at = viewPlace(p, b.off, b.steadyPos, b.bobY);
        {
            // The count of results for a let-go: how far the view is from its place on his body as the hands lose
            // their hold, and 0.1, 0.25 and 0.5 s after (the glide back onto him), with the control mode at each.
            static bool lastTied = false;
            static int since = -1;
            static double was[4];
            static uint32_t modes[4];
            static uint64_t told = 0;
            if (lastTied && !g_tie.have)
                since = 0;
            else if (g_tie.have)
                since = -1;
            if (since >= 0)
            {
                const int k = since == 0 ? 0 : since == 6 ? 1 : since == 15 ? 2 : since == 30 ? 3 : -1;
                if (k >= 0)
                    was[k] = length(g_slide.owed) * native_vr::worldScale(), modes[k] = raw32(p.object + 0x7E0u) & 0xFFFFu;
                if (since++ == 30)
                {
                    since = -1;
                    if (told < 200u && ++told)
                        std::fprintf(stderr, "[vr-climb] game frame %llu: after the hands let go the view was %.2f m from its place on his body (mode %04x), %.2f after 0.1 s (%04x), %.2f after "
                                             "0.25 s (%04x), %.2f after 0.5 s (%04x)\n",
                                     static_cast<unsigned long long>(b.frames), was[0], modes[0], was[1], modes[1], was[2], modes[2], was[3], modes[3]);
                }
            }
            lastTied = g_tie.have;
        }
        {
            // What the view was like just before each recentre, the headset's own button too: the player reaches for
            // it when "off-centre" (session of 2026-12-19 on 97ac775b: five times, and the log could not say what was
            // off). The frame before is kept and written when a recentre comes.
            struct Was
            {
                uint32_t mode = 0;
                float head[3] = {0, 0, 0};
                double headYaw = 0, bodyYaw = 0, owed = 0, viewFromHead = 0, viewSide = 0, viewUp = 0, viewFwd = 0;
                bool tied = false, first = false;
            };
            static Was was;
            static unsigned seen = native_vr::recentres();
            if (const unsigned n = native_vr::recentres(); n != seen)
            {
                seen = n;
                std::fprintf(stderr, "[vr-centre] game frame %llu: a recentre. The frame before it: control mode %08x%s, first person %d; the head %.2f right %.2f up %.2f back of the play space's "
                                     "middle, turned %.0f deg left of its forward, his body turned %.0f; the view %.2f m from his drawn head (%.2f right, %.2f up, %.2f ahead of it, by the play "
                                     "space's forward); held by the hands %d, the view ahead of his body by %.2f m for the climb\n",
                             static_cast<unsigned long long>(b.frames), was.mode, holdMode(was.mode) ? " (holding on)" : "", was.first ? 1 : 0, was.head[0], was.head[1], was.head[2],
                             was.headYaw * 180.0 / kPi, was.bodyYaw * 180.0 / kPi, was.viewFromHead, was.viewSide, was.viewUp, was.viewFwd, was.tied ? 1 : 0, was.owed);
            }
            float hq[4];
            was.mode = raw32(p.object + 0x7E0u), was.first = b.first, was.tied = g_tie.have, was.owed = length(g_slide.owed);
            native_vr::headPose(was.head, hq);
            was.headYaw = headYaw(), was.bodyYaw = b.bodyYaw;
            const V3 d = at - p.head;
            was.viewFromHead = length(d), was.viewSide = dot(d, right(b.fwd)), was.viewUp = d.y, was.viewFwd = dot(d, b.fwd);
        }
        if (float hp2[3], hq2[4]; p.ok && b.first && native_vr::settings().bodyShow != 0 && g_holdsFor > 0.0 && native_vr::headPose(hp2, hq2))
        {
            const V3 eye = at + playToWorld(hp2) * (1.0 / native_vr::worldScale());
            for (int h = 0; h < 2; ++h)
            {
                const double d = length(bonePos(p.matrices, kArm[h].shoulder) - eye) * native_vr::worldScale();
                if (std::isfinite(d))
                    g_attach.shMin[h] = std::min(g_attach.shMin[h], d), g_attach.shMax[h] = std::max(g_attach.shMax[h], d);
            }
            ++g_attach.shN;
        }
        // SOTC_VR_TEST_UNDER=1: where the eyes are over his drawn body, by his body's own lines (not by the head joint
        // the view is made from): from the middle between his shoulders, along his chest's front and to its right.
        if (static const bool under = std::getenv("SOTC_VR_TEST_UNDER") != nullptr; under && b.frames % 15u == 0u)
        {
            float hp[3], hq[4];
            native_vr::headPose(hp, hq);
            const V3 eye = at + playToWorld(hp) * (1.0 / native_vr::worldScale());
            const V3 sl = bonePos(p.matrices, 14u), sr = bonePos(p.matrices, 22u), mid = (sl + sr) * 0.5;
            const V3 chest = turnLeft(level(sr - sl), kPi * 0.5), gaze = turnLeft(b.fwd, headYaw());
            const V3 drawn = attachDrawn(), d = eye - mid - (g_attach.arms ? V3{} : drawn), dh = eye - p.head - drawn, dr = p.head - p.root;
            std::fprintf(stderr, "[vr-under] game frame %llu mode %04x: head turned %.0f, body %.0f, his chest %.0f deg left of the play space's forward; the eyes from between his "
                                 "shoulders: %.3f ahead of his chest, %.3f to its right, %.3f up; from his head joint by the gaze: %.3f ahead, %.3f right; his head joint from his "
                                 "root by his chest: %.3f ahead, %.3f right; the head in the play space %.2f %.2f %.2f; his body drawn %.3f from the game's place for it\n",
                         static_cast<unsigned long long>(b.frames), raw32(p.object + 0x7E0u) & 0xFFFFu, headYaw() * 180.0 / kPi, b.bodyYaw * 180.0 / kPi,
                         length(chest) > 0.5 ? leftOf(b.fwd, chest) * 180.0 / kPi : 999.0, dot(d, chest), dot(d, right(chest)), d.y, dot(dh, gaze), dot(dh, right(gaze)),
                         dot(dr, chest), dot(dr, right(chest)), hp[0], hp[1], hp[2], length(drawn));
        }
        skinStep(p, at, dt); // (for the next frame)
        b.anchor.valid = true;
        b.anchor.pos[0] = static_cast<float>(at.x), b.anchor.pos[1] = static_cast<float>(at.y), b.anchor.pos[2] = static_cast<float>(at.z);
        b.anchor.fwd[0] = static_cast<float>(b.fwd.x), b.anchor.fwd[1] = static_cast<float>(b.fwd.y), b.anchor.fwd[2] = static_cast<float>(b.fwd.z);
        b.anchor.up[0] = 0, b.anchor.up[1] = 1, b.anchor.up[2] = 0;
        // the pad: the play space's forward is this far to the left of the game camera's
        const double basis = std::atan2(-dot(b.fwd, b.camR), dot(b.fwd, b.camF));
        native_vr::setFirstPerson(true, static_cast<float>(basis));
        ++b.firstFrames;
        armsFrame(p, dt, at);
        weaponsFrame(dt, true);
        stickBodyStep(p, dt);
        climbFrame(dt, p);
        jumpAim(p, dt);
        jumpAfter(p, dt);
        // While he pulls himself over an edge (modes 9fa0 and 9a48, some 50 frames) the left stick goes to the game
        // at rest, the player's own too: pushed any way there the game makes a leap of it, and he is back on the edge
        // or off it 9 frames later (runs over5_*, over6*; at rest he stands on top, runs over4, over7*). Only after a
        // jump that was to pull him over: the gesture, or B while he looks at the edge.
        // SOTC_VR_OVER_STICK=1: the stick is passed on there, as before.
        {
            static const bool passOn = std::getenv("SOTC_VR_OVER_STICK") != nullptr && std::atoi(std::getenv("SOTC_VR_OVER_STICK")) != 0;
            static double want = 0;
            const uint32_t m = p.ok ? raw32(p.object + 0x7E0u) : 0u;
            const bool onEdge = m == 0x018D9FB8u || m == 0x018D9FD0u || m == 0x018D9FE8u, going = m == 0x018D9FA0u || m == 0x018D9A48u;
            want = g_overWant ? 1.0 : going && want > 0.0 ? want : std::max(0.0, want - dt);
            g_overWant = false;
            if (!onEdge && !going)
                want = 0.0;
            native_vr::muteStick(!passOn && want > 0.0 && (going || onEdge));
        }
        swordFrame(dt, p);
        bowFrame(p, at);
        whistleFrame(p);
        applyTaken();
        testMount(p);
        testWalk(p);
        testStick(p);
        testStab(p);
        testMeasure(p);
        onBossStep(p, p.ok && holdMode(raw32(p.object + 0x7E0u)));
        if (g_testMount >= 0 && riding(p) && b.frames % 6u == 0u)
        {
            const uint32_t horse = raw32(p.object + kPlayerHorse), hq = raw32(horse + kPlayerRootQuat);
            const V3 hp{real(horse + kPlayerPos), real(horse + kPlayerPos + 4u), real(horse + kPlayerPos + 8u)};
            V3 hx, hy, hz;
            if (inRam(hq, 16u))
                axesOf(Quat{-real(hq), -real(hq + 4u), -real(hq + 8u), real(hq + 12u)}, hx, hy, hz);
            const V3 f = level(hz), r = right(f), dh = p.head - hp, dr = p.root - hp;
            static int lines = 0;
            if (lines < 400 && ++lines)
                std::fprintf(stderr, "[vr-ride] frame %llu mode %08x: horse at %.2f %.2f %.2f heading %.1f; his head from it right %.3f up %.3f ahead %.3f; his root right "
                                     "%.3f up %.3f ahead %.3f; view anchor up %.3f; the play space's forward is %.1f deg left of the horse, the head %.1f\n",
                             static_cast<unsigned long long>(b.frames), raw32(p.object + 0x7E0u), hp.x, hp.y, hp.z, std::atan2(f.x, f.z) * 180.0 / kPi, dot(dh, r), dh.y, dot(dh, f),
                             dot(dr, r), dr.y, dot(dr, f), at.y - hp.y, leftOf(f, b.fwd) * 180.0 / kPi, leftOf(f, turnLeft(b.fwd, headYaw())) * 180.0 / kPi);
        }
        if (b.firstFrames % 300u == 0u)
            for (int h = 0; h < 2; ++h)
            {
                ArmState &st = g_arm[h];
                if (st.solves)
                    std::fprintf(stderr, "[vr-hands] %s arm: %llu frames to the controller, %llu out of reach; in reach the wrist was %.1f mm from the controller's "
                                         "on average, %.1f mm at most (controller at %.2f %.2f %.2f, squeeze %.2f)\n",
                                 h ? "right" : "left", static_cast<unsigned long long>(st.solves), static_cast<unsigned long long>(st.short_),
                                 st.errN ? st.errSum / static_cast<double>(st.errN) * 1000.0 : 0.0, st.errMax * 1000.0, st.hand.pos[0], st.hand.pos[1], st.hand.pos[2],
                                 st.hand.grip);
                st.solves = st.short_ = st.errN = 0;
                st.errSum = st.errMax = 0;
            }
        // every 5 s: where he went, along and across the way the head looks (the stick's test)
        {
            const V3 view = turnLeft(b.fwd, headYaw());
            const V3 moved = p.root - b.statRoot;
            b.statRoot = p.root;
            b.statAlong += dot(moved, view), b.statAcross += dot(moved, right(view));
            if (b.firstFrames % 300u == 0u)
            {
                std::fprintf(stderr, "[vr-body] game frame %llu: first person for %llu frames; view anchor %.2f %.2f %.2f, forward %.3f %.3f, the game camera's %.3f %.3f "
                                     "(the view is %.1f deg left of it), head over hips now %.3f %.3f %.3f, smoothed %.3f %.3f %.3f; in 5 s he moved %.2f along the "
                                     "head's forward, %.2f to its right\n",
                             static_cast<unsigned long long>(b.frames), static_cast<unsigned long long>(b.firstFrames), at.x, at.y, at.z, b.fwd.x, b.fwd.z, b.camF.x,
                             b.camF.z, basis * 180.0 / kPi, rel.x, rel.y, rel.z, b.off.x, b.off.y, b.off.z, b.statAlong, b.statAcross);
                b.statAlong = b.statAcross = 0;
                std::fprintf(stderr, "[vr-body] his body: posed %llu times in 5 s, %llu of them turned from the game's own (by %.1f deg at most, %.1f now); its turn in the "
                                     "play space %.1f deg, the head's %.1f; at rest (head not looking down) his hips faced %.1f deg left of the head on average, %.1f off at most (%llu frames)\n",
                             static_cast<unsigned long long>(b.bodyPoses), static_cast<unsigned long long>(b.bodyTurned), b.bodyDeltaMax * 180.0 / kPi, b.bodyDelta * 180.0 / kPi,
                             b.drawnYaw * 180.0 / kPi, headYaw() * 180.0 / kPi, b.shoulderOffN ? b.shoulderOffSum / static_cast<double>(b.shoulderOffN) * 180.0 / kPi : 0.0,
                             b.shoulderOffMax * 180.0 / kPi, static_cast<unsigned long long>(b.shoulderOffN));
                std::fprintf(stderr, "[vr-body] his shoulders (the line from the left to the right one, turned a quarter left) faced %.1f deg left of the head on average, %.1f off at "
                                     "most, on the same %llu frames\n",
                             b.chestOffN ? b.chestOffSum / static_cast<double>(b.chestOffN) * 180.0 / kPi : 0.0, b.chestOffMax * 180.0 / kPi, static_cast<unsigned long long>(b.chestOffN));
                b.chestOffSum = b.chestOffMax = 0, b.chestOffN = 0;
                std::fprintf(stderr, "[vr-body] hips squared under the chest: %.1f deg taken out of his legs now (the game's pose has his hips %.1f left of his facing); his upper body is turned %.1f deg now (the game makes it facing its own way), turned %llu times so far\n",
                             b.untwistUsed * 180.0 / kPi, b.hipAnim * 180.0 / kPi, b.upperTurn * 180.0 / kPi, static_cast<unsigned long long>(b.untwisted));
                if (g_attach.frames > 0 && g_attach.told < 400u && ++g_attach.told)
                    std::fprintf(stderr, "[vr-attach] his body was drawn under the view on %llu frames so far: moved %.3f m from the game's place for it on average, %.3f at most; hands swapped "
                                         "with a gap %llu times (%llu held on, %llu let go)\n",
                                 static_cast<unsigned long long>(g_attach.frames), g_attach.sum / static_cast<double>(g_attach.frames), g_attach.worst,
                                 static_cast<unsigned long long>(g_climb.swaps), static_cast<unsigned long long>(g_climb.swapsTaken), static_cast<unsigned long long>(g_climb.swapsLost));
                std::fprintf(stderr, "[vr-hands] each wrist to its hand's first bone in these 300 frames: left %.3f to %.3f, right %.3f to %.3f (a bone's length: it should not change)\n",
                             g_attach.handMin[0], g_attach.handMax[0], g_attach.handMin[1], g_attach.handMax[1]);
                g_attach.handMin[0] = g_attach.handMin[1] = 9, g_attach.handMax[0] = g_attach.handMax[1] = 0;
                if (g_attach.shN > 0)
                    std::fprintf(stderr, "[vr-hands] only his arms drawn in a climb on %llu of these frames: his shoulder joints were %.2f to %.2f m (left) and %.2f to %.2f m (right) from the eyes "
                                         "(glued to the head they are 0.32)\n",
                                 static_cast<unsigned long long>(g_attach.shN), g_attach.shMin[0], g_attach.shMax[0], g_attach.shMin[1], g_attach.shMax[1]);
                g_attach.shMin[0] = g_attach.shMin[1] = 9, g_attach.shMax[0] = g_attach.shMax[1] = 0, g_attach.shN = 0;
                if (g_attach.out[0] + g_attach.out[1] + g_attach.out[2] > 0)
                    std::fprintf(stderr, "[vr-body] left out of the picture whole so far: his face and hair %llu times, his cloak %llu, things worn at his back and hips %llu\n",
                                 static_cast<unsigned long long>(g_attach.out[0]), static_cast<unsigned long long>(g_attach.out[1]), static_cast<unsigned long long>(g_attach.out[2]));
                swordReport();
                bowReport();
                keepReport();
                b.bodyPoses = b.bodyTurned = b.shoulderOffN = 0;
                b.bodyDeltaMax = b.shoulderOffSum = b.shoulderOffMax = 0;
            }
        }
    }

    // ---- his head left out of the picture ----
    void hideHead(uint32_t chain, float *vu, uint32_t lo, uint32_t hi)
    {
        ProfScope prof(3);
        const Body &b = g_body;
        const int show = native_vr::settings().bodyShow;
        const bool armsOnly = b.first && (show >= 2 || (show == 1 && (g_holdsFor > 0.0 || g_rideSwing)));
        const V3 step = b.first ? attachDrawn() : V3{}; // (his body drawn under the view, CLIMB_BODY: see Attach)
        const bool moved = length(step) > 0.0;
        if (!b.first || !(native_vr::settings().hideHead || armsOnly || moved) || lo > kHead * 4u || hi < kHead * 4u + 4u)
            return; // (third person, or a palette without a matrix 12)
        const Player p = player();
        if (!p.ok || !inRam(p.instance, 0x10u))
            return;
        const uint32_t cam = raw32(kContextTable + (raw32(kContextIndex) << 2)) & 0x1FFFFFFFu;
        if (!inRam(cam, 0x6A0u))
            return;
        // the head joint in camera space: view x the bone's place. Every point of the head goes there.
        float V[16], hc[3];
        std::memcpy(V, g_ram + ((cam + kCameraView) & 0x1FFFFFCu), 64);
        const float t[3] = {static_cast<float>(p.head.x), static_cast<float>(p.head.y), static_cast<float>(p.head.z)};
        for (int r = 0; r < 3; ++r)
            hc[r] = V[r] * t[0] + V[4 + r] * t[1] + V[8 + r] * t[2] + V[12 + r];
        // Where the head's points are put: not on the head joint (the skin of his neck, shared between the neck and
        // the head, was then drawn out into spikes that stood up before the eyes: "a part of my head is still there",
        // the player's first session) but down inside him, halfway from the neck's root to the chest's, so what is
        // left of the neck closes downward, under the collar. HEAD_SINK=0: on the head joint, as before.
        static const bool onJoint = std::getenv("SOTC_VR_HEAD_SINK") && std::atoi(std::getenv("SOTC_VR_HEAD_SINK")) == 0;
        // (the step in camera space: these matrices are the view's times the bones', so a bone moved by `step` in the
        // world has its matrix's place moved by the view's turn of it)
        float sc[3] = {0.0f, 0.0f, 0.0f};
        if (moved)
            for (int r = 0; r < 3; ++r)
                sc[r] = static_cast<float>(V[r] * step.x + V[4 + r] * step.y + V[8 + r] * step.z);
        float pc[3] = {hc[0], hc[1], hc[2]};
        if (!onJoint)
        {
            const V3 into = bonePos(p.matrices, 11u) + (bonePos(p.matrices, 10u) - bonePos(p.matrices, 11u)) * 0.5;
            if (finite(into) && length(into - p.head) < 1.0)
                for (int r = 0; r < 3; ++r)
                    pc[r] = static_cast<float>(V[r] * into.x + V[4 + r] * into.y + V[8 + r] * into.z + V[12 + r]);
        }
        for (int r = 0; r < 3; ++r)
            pc[r] += sc[r];
        const auto collapse = [&](uint32_t k)
        {
            float *m = vu + k * 16u;
            for (int i = 0; i < 12; ++i)
                m[i] = 0.0f;
            m[12] = pc[0], m[13] = pc[1], m[14] = pc[2], m[15] = 1.0f;
        };
        static uint64_t bodyDraws = 0, faceDraws = 0;
        if (raw32(p.instance + 0xCu) == chain)
        {
            if (moved)
                for (uint32_t k = (lo + 3u) / 4u; k * 4u + 4u <= hi && k < kBones; ++k)
                {
                    // (his arms' bones were moved in the pose, before they were solved to the controllers)
                    if (g_attach.arms && ((k >= 14u && k <= 20u) || (k >= 22u && k <= 28u)))
                        continue;
                    float *m = vu + k * 16u;
                    m[12] += sc[0], m[13] += sc[1], m[14] += sc[2];
                }
            if (native_vr::settings().hideHead)
                collapse(kHead); // his body's own head bone (the neck's top)
            if (armsOnly)
            {
                // Only his arms (BODY_SHOW): everything skinned to another bone - his trunk, legs and head, and the
                // cloth that hangs on them - is drawn into a point: a collar bone's share into its own shoulder
                // joint, so the arm's upper end closes on itself, the rest into the point midway between the
                // shoulders. Bones 14 to 20 and 22 to 28 are the arms and hands (docs/MILESTONE-2.md).
                const auto toCam = [&](V3 w, float out[3])
                {
                    for (int r = 0; r < 3; ++r)
                        out[r] = static_cast<float>(V[r] * w.x + V[4 + r] * w.y + V[8 + r] * w.z + V[12 + r]);
                };
                const V3 sl = bonePos(p.matrices, 14u), sr = bonePos(p.matrices, 22u);
                float cl[3], cr[3], cm[3];
                // (the rest goes onto the line between the two shoulders, at its middle: any place off that line and what
                // skin joins the three points is a triangle a hand wide, dark, under the chin - pictures of run ao5)
                toCam(sl, cl), toCam(sr, cr), toCam((sl + sr) * 0.5, cm);
                // Only his hands (BODY_SHOW 3; a player's wish, 2026-12-24): the arms go too, each into its own wrist, so
                // the sleeve closes there, and the trunk with the nearer arm: nothing is left to span from hand to hand.
                const bool handsOnly = show == 3;
                float wl[3], wr[3];
                if (handsOnly)
                    toCam(bonePos(p.matrices, 16u), wl), toCam(bonePos(p.matrices, 24u), wr);
                if (finite(sl) && finite(sr))
                    for (uint32_t k = (lo + 3u) / 4u; k * 4u + 4u <= hi && k < kBones; ++k)
                    {
                        const bool upper = handsOnly && (k == 14u || k == 15u || k == 22u || k == 23u);
                        if (((k >= 14u && k <= 20u) || (k >= 22u && k <= 28u)) && !upper)
                            continue;
                        const float *to = handsOnly ? (k == 13u || k == 14u || k == 15u ? wl : k >= 21u && k <= 23u ? wr : cm) : k == 13u ? cl : k == 21u ? cr : cm;
                        float *m = vu + k * 16u;
                        for (int i = 0; i < 12; ++i)
                            m[i] = 0.0f;
                        m[12] = to[0], m[13] = to[1], m[14] = to[2], m[15] = 1.0f;
                        // (hands only: what is not the hand or its forearm, folded into the wrist, is not drawn at all. Folded into
                        // points it left thin bands from the wrists to where his chest was: a player's report, 2026-12-24)
                        static const bool drop = !std::getenv("SOTC_VR_HANDS_CLEAN") || std::atoi(std::getenv("SOTC_VR_HANDS_CLEAN")) != 0;
                        if (handsOnly && drop && k != 15u && k != 23u)
                            m[15] = -7.0f; // (kBoneLeftOut, sotc_native.cpp)
                    }
            }
            if (++bodyDraws % 5400u == 0u) // (about every 15 s: the body is drawn three times for the face's once)
                std::fprintf(stderr, "[vr-body] head hidden: his body drawn %llu times in first person, his face found and left out %llu times\n",
                             static_cast<unsigned long long>(bodyDraws), static_cast<unsigned long long>(faceDraws));
            return;
        }
        // His face and hair are a model of their own (36 matrices), made in the head's own space and carried by the
        // head joint: every one of its palette matrices sits on that joint (0.000 to 0.008 units off in the running
        // game, where every other model's are 0.6 units or more away). Known by that, since its address is the
        // game's to choose. Seen in the player's first session: with only the body's head bone hidden his own face
        // hung before the eyes whenever the view left his head (mounting, dismounting, a roll).
        const uint32_t first = (lo + 3u) / 4u, end = hi / 4u;
        if (end < first + 8u)
            return;
        // (its first matrix is the head joint itself; the others, the hair's and the face's own bones, stay within
        // a head's size of it however they move)
        for (uint32_t k = first; k < end; ++k)
        {
            const float *m = vu + k * 16u;
            const float dx = m[12] - hc[0], dy = m[13] - hc[1], dz = m[14] - hc[2], limit = k == first ? 0.02f : 0.30f;
            if (dx * dx + dy * dy + dz * dz > limit * limit)
                return;
        }
        if (!(native_vr::settings().hideHead || armsOnly))
        {
            // (his face is drawn: it goes with his body)
            for (uint32_t k = first; k < end; ++k)
            {
                float *m = vu + k * 16u;
                m[12] += sc[0], m[13] += sc[1], m[14] += sc[2];
            }
            return;
        }
        for (uint32_t k = first; k < end; ++k)
            collapse(k);
        ++faceDraws;
        static bool said = false;
        if (!said)
        {
            said = true;
            std::fprintf(stderr, "[vr-body] his face and hair (a model of %u matrices on the head joint, chain %08x) are left out of the eyes' view\n", end - first, chain);
        }
    }

    // ---- SOTC_VR_BODY_PROBE=1: the bone table (twice: standing, then running) ----
    void probePose(uint32_t skeleton, uint32_t matrices, uint32_t locals)
    {
        static int done = 0;
        const uint32_t object = raw32(kPlayerPointer);
        if (done >= 2 || !inRam(object, 0x800u) || raw32(object + kPlayerMatrices) != matrices || !inRam(skeleton, 16u) || !inRam(raw32(skeleton + 8u), kBones * 0x40u))
            return;
        if (ps2_stats::vblanks.load(std::memory_order_relaxed) < (done ? 7800u : 7450u))
            return;
        ++done;
        std::fprintf(stderr, "[vr-body-bone] table %d: skeleton 0x%08x (the player's +0x3E8 holds 0x%08x), matrices 0x%08x, root %.3f %.3f %.3f\n", done, skeleton,
                     raw32(object + kPlayerSkeleton), matrices, real(object + kPlayerPos), real(object + kPlayerPos + 4u), real(object + kPlayerPos + 8u));
        for (uint32_t i = 0; i < kBones; ++i)
        {
            const uint32_t bone = raw32(skeleton + 8u) + i * 0x40u, m = matrices + i * 0x40u;
            std::fprintf(stderr, "[vr-body-bone] %2u child %2d next %2d rest %8.4f %8.4f %8.4f  world %9.3f %9.3f %9.3f  x %6.3f %6.3f %6.3f  y %6.3f %6.3f %6.3f  z %6.3f %6.3f %6.3f  local q %6.3f %6.3f %6.3f %6.3f\n", i,
                         static_cast<int>(raw32(bone + 0x30u)), static_cast<int>(raw32(bone + 0x34u)), real(bone + 0x10u), real(bone + 0x14u), real(bone + 0x18u),
                         real(m + 0x30u), real(m + 0x34u), real(m + 0x38u), real(m), real(m + 4u), real(m + 8u), real(m + 0x10u), real(m + 0x14u), real(m + 0x18u),
                         real(m + 0x20u), real(m + 0x24u), real(m + 0x28u), real(locals + i * 16u), real(locals + i * 16u + 4u), real(locals + i * 16u + 8u),
                         real(locals + i * 16u + 12u));
        }
    }

    // SOTC_VR_BODY_PROBE: which of the game's own state words tells play from a cutscene without bars (the opening's
    // ride)? Each getter's variable is found from its first load instruction, and the values are logged as they change.
    struct FlagProbe
    {
        const char *name;
        uint32_t fn, addr = 0, last = 0xDEADBEEFu, lines = 0;
    } g_flags[] = {{"getDemoEnableFlag", 0x0134B268u}, {"getDemoBarSw", 0x01346230u}, {"getDemoBar", 0x013462E0u}, {"getPlayerAliveInPauseFlag", 0x013451B0u},
                   {"CheckDemoCameraOrientFinished", 0x0134B260u}, {"getActivedemoStage", 0x013487C8u}, {"chkActiveDemoStart", 0x013487D8u},
                   {"opflowChkTitleDemoStart", 0x013576A8u}, {"gameflowGetJumpSekiban", 0x013524B8u}, {"demoscrCheckDemoFinish", 0x0134C838u},
                   {"getSelectWeapon", 0x01407310u}, {"getCurWeapon", 0x013B5078u}, {"player_getWeaponType", 0x013B5340u}, {"chkPossessWeapon", 0x01407520u},
                   {"setSelectWeapon", 0x01407358u}, {"selectWeaponNext", 0x01407460u}, {"getDemoBarSw", 0u, 0x01465A70u}, {"getDemoEnableFlag", 0u, 0x01465B24u},
                   {"getPlayerAliveInPauseFlag", 0u, 0x014659D8u},
                   {"opflowAdvertiseDemoStat", 0u, 0x01465E38u}, {"opflowOpCancel", 0u, 0x01465E14u}, {"gameflowStartMenuKaisou", 0u, 0x01465D2Cu}};
    void probeFlags(uint32_t gp)
    {
        static bool decoded = false;
        const uint64_t vblank = ps2_stats::vblanks.load(std::memory_order_relaxed);
        if (vblank < 600u)
            return;
        if (!decoded)
        {
            decoded = true;
            for (FlagProbe &f : g_flags)
            {
                uint32_t lui[32] = {};
                for (uint32_t k = 0; f.fn && k < 12u && !f.addr; ++k)
                {
                    const uint32_t w = raw32(f.fn + k * 4u), op = w >> 26, rs = (w >> 21) & 31u, rt = (w >> 16) & 31u;
                    const int32_t imm = static_cast<int16_t>(w & 0xFFFFu);
                    if (op == 0x0Fu)
                        lui[rt] = (w & 0xFFFFu) << 16;
                    else if (op == 0x09u && lui[rs])
                        lui[rt] = lui[rs] + static_cast<uint32_t>(imm); // addiu
                    else if (op == 0x23u || op == 0x24u || op == 0x20u || op == 0x25u || op == 0x21u || op == 0x31u)
                        f.addr = rs == 28u ? gp + static_cast<uint32_t>(imm) : lui[rs] ? lui[rs] + static_cast<uint32_t>(imm) : 0u;
                }
                std::fprintf(stderr, "[vr-body-flag] %s at 0x%08x reads 0x%08x; words", f.name, f.fn, f.addr);
                for (uint32_t k = 0; f.fn && k < 20u; ++k)
                    std::fprintf(stderr, " %08x", raw32(f.fn + k * 4u));
                std::fprintf(stderr, "\n");
            }
        }
        static uint32_t lines = 0;
        for (FlagProbe &f : g_flags)
            if (f.addr && inRam(f.addr & ~3u, 4u))
            {
                const uint32_t v = raw32(f.addr & ~3u);
                if (v != f.last && lines < 900u && f.lines < 40u)
                {
                    ++lines, ++f.lines;
                    std::fprintf(stderr, "[vr-body-flag] vblank %llu game frame %llu: %s 0x%08x -> 0x%08x (bars %.2f)\n", static_cast<unsigned long long>(vblank),
                                 static_cast<unsigned long long>(g_body.frames), f.name, f.last, v, real(0x01465A68u));
                    f.last = v;
                }
            }
    }

    // ---- SOTC_VR_BODY_PROBE: the weapons' own objects, and which of the game's routines run when he attacks ----
    Mat matOf(const Quat &q, V3 t)
    {
        V3 x, y, z;
        axesOf(q, x, y, z);
        return {x, y, z, t};
    }
    PS2Runtime::RecompiledFunction g_weaponOriginal = nullptr, g_motionOriginal = nullptr;
    // The game placed a weapon's object (on a bone of his, through the pose's table of turns): if it is at one of his
    // wrists, how it lies in that wrist's own frame. The sword's blade runs along its object's -z (seen in an eye
    // picture, docs/MILESTONE-4.md).
    void measureHeld(uint32_t obj)
    {
        const Player p = player();
        if (!p.ok || !inRam(obj, 0x1A0u))
            return;
        const uint32_t pp = raw32(obj + 0x134u), pq = raw32(obj + 0x13Cu);
        if (!inRam(pp, 16u) || !inRam(pq, 16u))
            return;
        const V3 pos{real(pp), real(pp + 4u), real(pp + 8u)};
        V3 sx, sy, sz;
        axesOf(Quat{-real(pq), -real(pq + 4u), -real(pq + 8u), real(pq + 12u)}, sx, sy, sz); // (the game's quaternions turn the other way)
        for (int h = 0; h < 2; ++h)
        {
            const Mat W = loadMat(p.matrices + kArm[h].wrist * 0x40u);
            const Mat U{unit(W.x), unit(W.y), unit(W.z), W.t};
            const V3 d = pos - W.t;
            if (!finite(d) || length(d) > 0.12 || length(U.x) < 0.5)
                continue;
            const uint32_t kind = raw32(obj + 0xF0u), node = raw32(obj + 0xC4u);
            if (kind == 1u && node == 0x00010000u && raw32(kSelectWeapon) == 4u && h == 0)
            {
                // the bow in his left hand (the game puts it there while it draws): how it lies in that wrist
                g_bowObj = obj, g_bowSeen = g_body.frames;
                const Mat rel{V3{dot(sx, U.x), dot(sx, U.y), dot(sx, U.z)}, V3{dot(sy, U.x), dot(sy, U.y), dot(sy, U.z)}, V3{dot(sz, U.x), dot(sz, U.y), dot(sz, U.z)},
                              V3{dot(d, U.x), dot(d, U.y), dot(d, U.z)}};
                static int told = 0;
                if ((!g_bowRelHave || length(rel.x - g_bowRel.x) > 0.05 || length(rel.z - g_bowRel.z) > 0.05 || length(rel.t - g_bowRel.t) > 0.01) && told < 10 && ++told)
                    std::fprintf(stderr, "[vr-bow] the bow in his left wrist's frame: x %.3f %.3f %.3f  y %.3f %.3f %.3f  z %.3f %.3f %.3f at %.4f %.4f %.4f (game frame %llu)\n", rel.x.x, rel.x.y,
                                 rel.x.z, rel.y.x, rel.y.y, rel.y.z, rel.z.x, rel.z.y, rel.z.z, rel.t.x, rel.t.y, rel.t.z, static_cast<unsigned long long>(g_body.frames));
                g_bowRel = rel, g_bowRelHave = true;
            }
            else if (kind == 1u && node == 0x00010000u && raw32(kSelectWeapon) == 4u && g_weapons.want == 0u && h == 1 && obj != g_bowObj)
            {
                // The bow at rest: the game shows it in his RIGHT hand (the object the sword is, too) and brings out
                // another in the left only while it draws. (In the player's first session they saw the bow in the
                // right hand and never took the string: the string hand is the right.) BOW_POSE: at rest it is
                // carried over to his left wrist, lying there as it lay in the right, so the hand that holds the
                // bow is always the left.
                const uint32_t mode = raw32(p.object + 0x7E0u);
                // (in every state but the draw itself, where the game has its other bow in the left hand, and the
                // weapon change, where it takes the bow off his back. In the player's session of 2026-12-18 the bow
                // was "sometimes in the right hand": the rule then knew only five states, standing, walking, turning,
                // in the air and riding.)
                const bool rest = !bowDrawn(mode) && mode != 0x018D9A90u;
                const Mat L = loadMat(p.matrices + kArm[0].wrist * 0x40u);
                const bool can = native_vr::settings().bowPose && g_body.first && g_arm[0].weight > 0.5 && length(L.x) > 0.5;
                if (!(rest && can))
                {
                    static uint32_t seen[12];
                    static int n = 0;
                    bool known = false;
                    for (int i = 0; i < n; ++i)
                        known = known || seen[i] == mode;
                    ++g_bowLeft;
                    if (!known && n < 12 && (seen[n++] = mode, true))
                        std::fprintf(stderr, "[vr-bow] game frame %llu: the resting bow is left in his right hand (control mode %08x, first person %d, the left arm on its controller %.2f)\n",
                                     static_cast<unsigned long long>(g_body.frames), mode, g_body.first ? 1 : 0, g_arm[0].weight);
                }
                if (rest && can)
                {
                    const Mat rel{V3{dot(sx, U.x), dot(sx, U.y), dot(sx, U.z)}, V3{dot(sy, U.x), dot(sy, U.y), dot(sy, U.z)}, V3{dot(sz, U.x), dot(sz, U.y), dot(sz, U.z)},
                                  V3{dot(d, U.x), dot(d, U.y), dot(d, U.z)}};
                    const Mat UL{unit(L.x), unit(L.y), unit(L.z), L.t};
                    const Mat O = mulMat(UL, rel);
                    const Quat q = quatOf(O);
                    const float fq[4] = {static_cast<float>(-q.x), static_cast<float>(-q.y), static_cast<float>(-q.z), static_cast<float>(q.w)};
                    const float fp[3] = {static_cast<float>(O.t.x), static_cast<float>(O.t.y), static_cast<float>(O.t.z)};
                    std::memcpy(g_ram + (pq & 0x1FFFFFCu), fq, 16);
                    std::memcpy(g_ram + (pp & 0x1FFFFFCu), fp, 12);
                    ++g_bowMoved, g_bowJustMoved = true;
                    continue;
                }
            }
            if (kind != 1u || node != 0x00010000u || h != 1)
            {
                static int other = 0;
                if (other < 6 && ++other)
                    std::fprintf(stderr, "[vr-hands] another thing at his %s wrist: object %08x, parent kind %u node %08x, weapon word %u (not measured)\n", h ? "right" : "left", obj,
                                 kind, node, raw32(kSelectWeapon));
                continue;
            }
            if (static const bool tell = std::getenv("SOTC_VR_TEST_HANDLE") != nullptr; tell && g_body.frames % 40u == 0u && length(g_handleAsk) > 0.5)
                std::fprintf(stderr, "[vr-handle] game frame %llu: weapon word %u: its long way is %.1f deg from the controller's handle\n", static_cast<unsigned long long>(g_body.frames), raw32(kSelectWeapon),
                             std::acos(std::clamp(-dot(sz, g_handleAsk), -1.0, 1.0)) * 180.0 / kPi);
            Held &held = g_held[h];
            const V3 blade = unit(V3{-dot(sz, U.x), -dot(sz, U.y), -dot(sz, U.z)}), hilt{dot(d, U.x), dot(d, U.y), dot(d, U.z)};
            if (!held.have || length(blade - held.blade) > 0.02 || length(hilt - held.hilt) > 0.005)
            {
                static int told = 0;
                if (told < 12 && ++told)
                    std::fprintf(stderr, "[vr-hands] the game hangs a weapon on his %s wrist (weapon word %u): its blade runs %.3f %.3f %.3f in the wrist's frame, its hilt is at "
                                         "%.4f %.4f %.4f there\n",
                                 h ? "right" : "left", raw32(kSelectWeapon), blade.x, blade.y, blade.z, hilt.x, hilt.y, hilt.z);
            }
            held.have = true, held.blade = blade, held.hilt = hilt, held.seen = g_body.frames;
        }
    }
    uint32_t g_poseQuats = 0, g_poseLocals = 0; // the player's last pose call's tables
    uint32_t g_placed[12];
    int g_placedN = 0;
    uint64_t g_placedFrame = 0;
    // (probe) the bow and the arrow as they lie in the world, and his wrists
    void bowProbe(const char *when)
    {
        const Player p = player();
        static int lines = 0;
        if (!g_probe || !p.ok || lines >= 60 || !++lines)
            return;
        std::fprintf(stderr, "[vr-bowprobe] %s, game frame %llu, mode %08x: left wrist %.3f %.3f %.3f right wrist %.3f %.3f %.3f head %.3f %.3f %.3f\n", when,
                     static_cast<unsigned long long>(g_body.frames), raw32(p.object + 0x7E0u), bonePos(p.matrices, 16u).x, bonePos(p.matrices, 16u).y, bonePos(p.matrices, 16u).z,
                     bonePos(p.matrices, 24u).x, bonePos(p.matrices, 24u).y, bonePos(p.matrices, 24u).z, p.head.x, p.head.y, p.head.z);
        for (int i = 0; i < g_placedN; ++i)
        {
            const uint32_t obj = g_placed[i];
            const uint32_t pp = inRam(obj, 0x1A0u) ? raw32(obj + 0x134u) : 0u, pq = inRam(obj, 0x1A0u) ? raw32(obj + 0x13Cu) : 0u;
            if (!inRam(pp, 16u) || !inRam(pq, 16u))
                continue;
            V3 x, y, z;
            axesOf(Quat{-real(pq), -real(pq + 4u), -real(pq + 8u), real(pq + 12u)}, x, y, z);
            const V3 at{real(pp), real(pp + 4u), real(pp + 8u)};
            std::fprintf(stderr, "[vr-bowprobe]   object %08x (kind %u node %08x parent %08x) at %.3f %.3f %.3f, %.3f from the left wrist, %.3f from the right: x %.3f %.3f %.3f  y %.3f %.3f %.3f  z %.3f %.3f %.3f\n",
                         obj, raw32(obj + 0xF0u), raw32(obj + 0xC4u), raw32(obj + 0xC0u), at.x, at.y, at.z, length(at - bonePos(p.matrices, 16u)), length(at - bonePos(p.matrices, 24u)), x.x, x.y, x.z,
                         y.x, y.y, y.z, z.x, z.y, z.z);
        }
    }
    void weaponHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t obj = GPR_U32(ctx, 4);
        { const bool was = cutWas(runtime); g_weaponOriginal(rdram, ctx, runtime); cutNote(runtime, 1, was); }
        measureHeld(obj);
        if (static const bool on = std::getenv("SOTC_VR_TEST_BOWARM") != nullptr; on && g_body.frames % 10u == 0u && inRam(obj, 0x1A0u))
            if (V3 aim; bowLine(aim))
            {
                const Player pl = player();
                const uint32_t pp = raw32(obj + 0x134u), pq = raw32(obj + 0x13Cu);
                if (pl.ok && inRam(pp, 16u) && inRam(pq, 16u))
                {
                    V3 x, y, z;
                    axesOf(Quat{-real(pq), -real(pq + 4u), -real(pq + 8u), real(pq + 12u)}, x, y, z);
                    const V3 at{real(pp), real(pp + 4u), real(pp + 8u)}, L = bonePos(pl.matrices, 16u), Rw = bonePos(pl.matrices, 24u);
                    std::fprintf(stderr, "[vr-arrow] game frame %llu object %08x node %08x kind %u: x y z against the line %.2f %.2f %.2f; %.3f from the left wrist, %.3f from the right; "
                                         "wrists %.3f apart; the line %.2f %.2f %.2f\n",
                                 static_cast<unsigned long long>(g_body.frames), obj, raw32(obj + 0xC4u), raw32(obj + 0xF0u), dot(x, aim), dot(y, aim), dot(z, aim), length(at - L), length(at - Rw),
                                 length(L - Rw), aim.x, aim.y, aim.z);
                }
            }
        if (g_bowJustMoved)
        {
            // (nico_weaponUpdateGeometry ends in UpdateLayoutClassSimpleGeometry(object, the float at 0x014657D4),
            // which makes the drawn matrix from the place and turn just rewritten: run once more)
            g_bowJustMoved = false;
            if (runtime->hasFunction(0x010EED58u))
            {
                R5900Context own = *ctx;
                SET_GPR_U32(&own, 4, obj);
                own.f[12] = real(0x014657D4u);
                guestCall(rdram, own, runtime, 0x010EED58u);
            }
        }
        if (g_probe)
        {
            if (g_placedFrame != g_body.frames)
                g_placedFrame = g_body.frames, g_placedN = 0;
            bool had = false;
            for (int i = 0; i < g_placedN; ++i)
                had = had || g_placed[i] == obj;
            if (!had && g_placedN < 12)
                g_placed[g_placedN++] = obj;
        }
        if (g_probe && inRam(obj, 0x1A0u))
        {
            // (each object's parent as it changes, and how it lies in the world then)
            static uint32_t po[16], pn[16], pc[16];
            static int pk = 0, plines = 0;
            int i = 0;
            while (i < pk && po[i] != obj)
                ++i;
            if (i == pk && pk < 16)
                po[pk] = obj, pn[pk] = 0xFFFFFFFFu, pc[pk] = 0, ++pk;
            const uint32_t qq = raw32(obj + 0x13Cu), qp = raw32(obj + 0x134u);
            if (i < pk && (pn[i] != raw32(obj + 0xC4u) || pc[i] != raw32(obj + 0xC0u) || g_body.frames % 45u == 0u) && plines < 160 && inRam(qq, 16u) && inRam(qp, 16u) &&
                ps2_stats::vblanks.load(std::memory_order_relaxed) > 6850u && ++plines)
            {
                pn[i] = raw32(obj + 0xC4u), pc[i] = raw32(obj + 0xC0u);
                V3 sx, sy, sz;
                axesOf(Quat{-real(qq), -real(qq + 4u), -real(qq + 8u), real(qq + 12u)}, sx, sy, sz);
                const Player pl = player();
                const V3 pos{real(qp), real(qp + 4u), real(qp + 8u)};
                std::fprintf(stderr, "[vr-weapon] parent: game frame %llu object %08x parent %08x node %08x word %u mode %08x; x %.3f %.3f %.3f y %.3f %.3f %.3f z %.3f %.3f %.3f; %.3f from "
                                     "the right wrist, %.3f from the left; words",
                             static_cast<unsigned long long>(g_body.frames), obj, pc[i], pn[i], raw32(kSelectWeapon), pl.ok ? raw32(pl.object + 0x7E0u) : 0u, sx.x, sx.y, sx.z, sy.x,
                             sy.y, sy.z, sz.x, sz.y, sz.z, pl.ok ? length(pos - bonePos(pl.matrices, 24u)) : -1.0, pl.ok ? length(pos - bonePos(pl.matrices, 16u)) : -1.0);
                for (uint32_t k = 0xC0u; k < 0x100u; k += 4u)
                    std::fprintf(stderr, " %08x", raw32(obj + k));
                std::fprintf(stderr, "\n");
            }
        }
        if (g_probe && inRam(obj, 0x1A0u))
        {
            static uint32_t seenObj[64], seenWord[64];
            static int n = 0;
            const uint32_t word = raw32(kSelectWeapon);
            bool had = false;
            for (int i = 0; i < n; ++i)
                had = had || (seenObj[i] == obj && seenWord[i] == word);
            const Player pl = player();
            const uint32_t pp = raw32(obj + 0x134u), pq = raw32(obj + 0x13Cu);
            if (!had && n < 64 && pl.ok && inRam(pp, 16u) && inRam(pq, 16u) && g_body.first)
            {
                seenObj[n] = obj, seenWord[n] = word, ++n;
                const V3 pos{real(pp), real(pp + 4u), real(pp + 8u)};
                V3 sx, sy, sz;
                axesOf(Quat{-real(pq), -real(pq + 4u), -real(pq + 8u), real(pq + 12u)}, sx, sy, sz);
                double best = 1e9;
                uint32_t bone = 0;
                for (uint32_t k = 0; k < kBones; ++k)
                    if (length(pos - bonePos(pl.matrices, k)) < best)
                        best = length(pos - bonePos(pl.matrices, k)), bone = k;
                std::fprintf(stderr, "[vr-weapon] list: weapon word %u, object %08x: parent object %08x node %08x kind %u, words +0xC8 %08x +0xCC %08x +0xF4 %08x +0xF8 %08x; at %.3f %.3f "
                                     "%.3f, nearest bone %u (%.3f away), %.3f from the right wrist, %.3f from the left; its -z %.3f %.3f %.3f; game frame %llu\n",
                             word, obj, raw32(obj + 0xC0u), raw32(obj + 0xC4u), raw32(obj + 0xF0u), raw32(obj + 0xC8u), raw32(obj + 0xCCu), raw32(obj + 0xF4u), raw32(obj + 0xF8u), pos.x,
                             pos.y, pos.z, bone, best, length(pos - bonePos(pl.matrices, 24u)), length(pos - bonePos(pl.matrices, 16u)), -sz.x, -sz.y, -sz.z,
                             static_cast<unsigned long long>(g_body.frames));
            }
        }
        if (g_probe && ps2_stats::vblanks.load(std::memory_order_relaxed) >= 7460u && ps2_stats::vblanks.load(std::memory_order_relaxed) < 7464u)
            std::fprintf(stderr, "[vr-pose] vblank %llu game frame %llu: weapon object %08x placed\n",
                         static_cast<unsigned long long>(ps2_stats::vblanks.load(std::memory_order_relaxed)), static_cast<unsigned long long>(g_body.frames), obj);
        static uint32_t seen[6] = {};
        static int lines[6] = {};
        const uint64_t vb = ps2_stats::vblanks.load(std::memory_order_relaxed);
        const Player p = player();
        if (!g_probe || !p.ok || vb < 7450u || !inRam(obj, 0x1A0u))
            return;
        int k = 0;
        while (k < 6 && seen[k] && seen[k] != obj)
            ++k;
        if (k >= 6)
            return;
        seen[k] = obj;
        const uint32_t pp = raw32(obj + 0x134u), pq = raw32(obj + 0x13Cu);
        if (!inRam(pp, 16u) || !inRam(pq, 16u))
            return;
        const V3 pos{real(pp), real(pp + 4u), real(pp + 8u)};
        const Quat q{real(pq), real(pq + 4u), real(pq + 8u), real(pq + 12u)};
        const Mat M = matOf(q, pos);
        const bool atRight = length(pos - bonePos(p.matrices, 24u)) < 0.25, atLeft = length(pos - bonePos(p.matrices, 16u)) < 0.25;
        if (atRight || atLeft)
        {
            // marks for the eye dumps: its place and 0.3 along each of its axes (play space, metres)
            const native_vr::Settings &s = native_vr::settings();
            const V3 origin = playOrigin(p);
            float marks[4][3];
            const V3 pts[4] = {pos, pos + M.x * 0.3, pos + M.y * 0.3, pos + M.z * 0.3};
            for (int i = 0; i < 4; ++i)
            {
                const V3 d = (pts[i] - origin) * native_vr::worldScale();
                marks[i][0] = static_cast<float>(dot(d, right(g_body.fwd))), marks[i][1] = static_cast<float>(dot(d, kUp)), marks[i][2] = static_cast<float>(-dot(d, g_body.fwd));
            }
            native_vr::setDebugMarks(&marks[0][0], 4);
        }
        if (vb % 120u > 1u || lines[k] >= 14)
            return;
        ++lines[k];
        std::fprintf(stderr, "[vr-weapon] vblank %llu: object %08x parent %08x, at %.3f %.3f %.3f quat %.4f %.4f %.4f %.4f, local quat %.4f %.4f %.4f %.4f, local +0x70 %.4f %.4f %.4f %.4f, scale %.3f %.3f %.3f, weapon word %u, %.3f from his right wrist, %.3f from his left\n",
                     static_cast<unsigned long long>(vb), obj, raw32(obj + 0x124u), pos.x, pos.y, pos.z, q.x, q.y, q.z, q.w, real(obj + 0x60u), real(obj + 0x64u),
                     real(obj + 0x68u), real(obj + 0x6Cu), real(obj + 0x70u), real(obj + 0x74u), real(obj + 0x78u), real(obj + 0x7Cu), real(obj + 0x90u), real(obj + 0x94u),
                     real(obj + 0x98u), raw32(kSelectWeapon), length(pos - bonePos(p.matrices, 24u)), length(pos - bonePos(p.matrices, 16u)));
        {
            const uint32_t gq = raw32(obj + 0xC0u), gpos = raw32(obj + 0xC4u);
            std::fprintf(stderr, "[vr-weapon]   parent: type %u, quaternion at %08x, place at %08x; local quat %.4f %.4f %.4f %.4f, local place %.4f %.4f %.4f; the pose's tables: matrices %08x quats %08x locals %08x\n",
                         raw32(obj + 0xF0u), gq, gpos, real(obj + 0xD0u), real(obj + 0xD4u), real(obj + 0xD8u), real(obj + 0xDCu), real(obj + 0xE0u), real(obj + 0xE4u),
                         real(obj + 0xE8u), p.matrices, g_poseQuats, g_poseLocals);
            if (inRam(gq, 16u))
            {
                const Quat g{real(gq), real(gq + 4u), real(gq + 8u), real(gq + 12u)};
                std::fprintf(stderr, "[vr-weapon]   the parent's quaternion %.4f %.4f %.4f %.4f; against the bones' matrices:", g.x, g.y, g.z, g.w);
                for (uint32_t b = 13u; b < kBones; ++b)
                {
                    const Mat B = loadMat(p.matrices + b * 0x40u);
                    const Quat m = quatOf(B);
                    std::fprintf(stderr, " %u:%.3f", b, std::fabs(m.x * g.x + m.y * g.y + m.z * g.z + m.w * g.w));
                }
                std::fprintf(stderr, "\n");
            }
        }
        {
            const uint32_t o = p.object, tq = raw32(o + 0x1E4u), nq = raw32(o + 0x90u + 840u), nm = raw32(o + 0x90u + 836u), op = raw32(o + 0x90u + 748u),
                           oq = raw32(o + 0x90u + 752u), lq = raw32(o + 0x13Cu), lp = raw32(o + 0x134u);
            std::fprintf(stderr, "[vr-weapon]   the player: tool quats %08x, plain quats %08x, plain matrices %08x, option places %08x, option quats %08x, own quat at %08x place at %08x\n",
                         tq, nq, nm, op, oq, lq, lp);
            {
                const uint32_t rq = raw32(o + 0x1CCu), rp = raw32(o + 0x1C4u);
                const V3 sh = bonePos(p.matrices, 22u) - bonePos(p.matrices, 14u), hip = bonePos(p.matrices, 5u) - bonePos(p.matrices, 1u);
                std::fprintf(stderr, "[vr-weapon]   his own turn: quat pointer %08x place pointer %08x", rq, rp);
                if (inRam(rq, 16u))
                {
                    V3 ax, ay, az;
                    axesOf(Quat{-real(rq), -real(rq + 4u), -real(rq + 8u), real(rq + 12u)}, ax, ay, az);
                    std::fprintf(stderr, "; quat %.4f %.4f %.4f %.4f: x %.3f %.3f %.3f  y %.3f %.3f %.3f  z %.3f %.3f %.3f", real(rq), real(rq + 4u), real(rq + 8u), real(rq + 12u),
                                 ax.x, ax.y, ax.z, ay.x, ay.y, ay.z, az.x, az.y, az.z);
                }
                std::fprintf(stderr, "; +0x500 quat %.4f %.4f %.4f %.4f; shoulders left to right %.3f %.3f %.3f, hips %.3f %.3f %.3f; play forward %.3f %.3f\n", real(o + 0x500u),
                             real(o + 0x504u), real(o + 0x508u), real(o + 0x50Cu), sh.x, sh.y, sh.z, hip.x, hip.y, hip.z, g_body.fwd.x, g_body.fwd.z);
            }
            if (inRam(lq, 16u) && inRam(lp, 16u))
                std::fprintf(stderr, "[vr-weapon]   the player's own quat %.4f %.4f %.4f %.4f at %.3f %.3f %.3f\n", real(lq), real(lq + 4u), real(lq + 8u), real(lq + 12u), real(lp),
                             real(lp + 4u), real(lp + 8u));
            for (uint32_t k = 0; k < 3u; ++k)
                if (inRam(op, 64u) && inRam(oq, 64u))
                    std::fprintf(stderr, "[vr-weapon]   option node %u: place %.4f %.4f %.4f %.4f, quat %.4f %.4f %.4f %.4f\n", k, real(op + k * 16u), real(op + k * 16u + 4u),
                                 real(op + k * 16u + 8u), real(op + k * 16u + 12u), real(oq + k * 16u), real(oq + k * 16u + 4u), real(oq + k * 16u + 8u), real(oq + k * 16u + 12u));
            for (uint32_t b : {0u, 9u, 12u, 14u, 22u, 24u, 25u, 26u, 27u, 28u})
            {
                const Quat m = quatOf(loadMat(p.matrices + b * 0x40u));
                std::fprintf(stderr, "[vr-weapon]   bone %u: its matrix as a quat %.4f %.4f %.4f %.4f", b, m.x, m.y, m.z, m.w);
                for (uint32_t table : {tq, nq})
                    if (inRam(table, kBones * 16u))
                        std::fprintf(stderr, "; table %08x: %.4f %.4f %.4f %.4f", table, real(table + b * 16u), real(table + b * 16u + 4u), real(table + b * 16u + 8u),
                                     real(table + b * 16u + 12u));
                if (inRam(nm, kBones * 64u))
                {
                    const Quat n = quatOf(loadMat(nm + b * 0x40u));
                    std::fprintf(stderr, "; plain matrix as a quat %.4f %.4f %.4f %.4f at %.3f %.3f %.3f", n.x, n.y, n.z, n.w, real(nm + b * 0x40u + 0x30u), real(nm + b * 0x40u + 0x34u),
                                 real(nm + b * 0x40u + 0x38u));
                }
                std::fprintf(stderr, "\n");
            }
        }
        for (uint32_t b : {24u, 25u, 26u, 27u, 28u})
        {
            Mat Bi;
            const Mat B = loadMat(p.matrices + b * 0x40u);
            // (the bone's axes made units first: a bone's matrix may carry a scale)
            const Mat Bu{unit(B.x), unit(B.y), unit(B.z), B.t};
            if (!invMat(Bu, Bi))
                continue;
            const Mat rel = mulMat(Bi, M);
            if (length(rel.t) < 0.3)
                std::fprintf(stderr, "[vr-weapon]   in bone %u: at %.4f %.4f %.4f; its x %.3f %.3f %.3f  y %.3f %.3f %.3f  z %.3f %.3f %.3f\n", b, rel.t.x, rel.t.y, rel.t.z,
                             rel.x.x, rel.x.y, rel.x.z, rel.y.x, rel.y.y, rel.y.z, rel.z.x, rel.z.y, rel.z.z);
        }
    }
    struct CallProbe
    {
        const char *name;
        uint32_t fn;
        PS2Runtime::RecompiledFunction original = nullptr;
        uint64_t calls = 0;
    } g_calls[] = {{"startAttackEffect", 0x013FA628u}, {"nico_SendAttackMailToVCol", 0x0134C110u}, {"SendCharaAttackMsg", 0x010CC8C0u},
                   {"SCRPlayerBeginAccumulateAttack", 0x013B6260u}, {"nico_playerBeginHoistSword", 0x013B4F28u}, {"nico_playerEndHoistSword", 0x013B4F90u},
                   {"DispWithSwordBlur", 0x013FDD68u}, {"resetAttackPower", 0x01358788u}, {"SCRWeaponSword", 0x013B6858u}, {"SCRWeaponHand", 0x013B6878u},
                   {"SCRArrowStart", 0x013B6290u}, {"begin_nico_sight_on", 0x013AA248u}, {"end_nico_sight_on", 0x013AA358u}, {"doit_nico_sight_on", 0x013A9508u},
                   {"SCRWeaponReload", 0x013B61A0u}, {"CancelSwordEffect", 0x013FD908u}, {"SCRSetupArrow1ByPlayer2", 0x0136CDE0u},
                   {"SCRArrowContinue", 0x013B62B0u}, {"SCRArrowLoopStart", 0x013B62D0u}, {"SCRArrowLoopEnd", 0x013B62F0u}, {"sendArrowPos", 0x013B6580u},
                   {"getArrowPos", 0x013B5298u}, {"getArrowInfo", 0x013B52F0u}, {"sendArrowInfo", 0x013B65B0u}, {"updateArrowThrustWork", 0x0144D220u},
                   {"SCRPlayerCallHorse", 0x013B60F0u}, {"nico_hydeHorseByNearClip", 0x01395DC0u},
                   {"player_SetGripDamage", 0x013B5678u}, {"nico_playeGripDamage", 0x013B6A40u}, {"SCRFuncSetGripDamage", 0x01452E88u}, {"nico_playeGripholdOn", 0x013B6A60u},
                   {"nico_playeGripholdOff", 0x013B6A88u}, {"motrootdyn_startpendulum", 0x010E69B0u}, {"motrootdyn_startpendulum_nochange_parent", 0x010E6988u},
                   {"motrootdyn_startpendulum_with_VCOL", 0x010E6A58u}, {"setgrip", 0x013FA660u}, {"setPlayerGrip", 0x013584F8u}, {"addPlayerGrip", 0x01358578u}};
    template <int N>
    void callProbe(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        CallProbe &c = g_calls[N];
        const uint32_t a0 = GPR_U32(ctx, 4), a1 = GPR_U32(ctx, 5), ra = GPR_U32(ctx, 31);
        const float f12 = ctx->f[12], f13 = ctx->f[13], f14 = ctx->f[14];
        ++c.calls;
        if (c.fn == 0x0136CDE0u && inRam(GPR_U32(ctx, 6), 16u) && inRam(GPR_U32(ctx, 7), 16u))
        {
            const uint32_t d = GPR_U32(ctx, 6), at = GPR_U32(ctx, 7);
            std::fprintf(stderr, "[vr-call] the arrow leaves: way %.3f %.3f %.3f %.3f from %.3f %.3f %.3f %.3f (kind %u, f12 %.3f f13 %.3f f14 %.3f f15 %.3f)\n", real(d), real(d + 4u),
                         real(d + 8u), real(d + 12u), real(at), real(at + 4u), real(at + 8u), real(at + 12u), a1, f12, f13, f14, ctx->f[15]);
        }
        const bool sight = c.fn == 0x013A9508u && inRam(a0, 0x2A0u);
        const bool say = c.calls <= 3u || (sight ? c.calls % 20u == 0u : c.calls % 120u == 0u);
        float before[5] = {};
        if (sight)
            before[0] = real(a0 + 516u), before[1] = real(a0 + 520u), before[2] = real(a0 + 584u), before[3] = real(a0 + 640u), before[4] = real(a0 + 644u);
        c.original(rdram, ctx, runtime);
        if (!say)
            return;
        std::fprintf(stderr, "[vr-call] vblank %llu: %s call %llu from %08x, a0 %08x a1 %08x, f12 %.3f f13 %.3f f14 %.3f",
                     static_cast<unsigned long long>(ps2_stats::vblanks.load(std::memory_order_relaxed)), c.name, static_cast<unsigned long long>(c.calls), ra, a0, a1, f12,
                     f13, f14);
        if (sight)
            std::fprintf(stderr, "; sight on %u config %08x; hope pitch %.3f -> %.3f yaw %.3f -> %.3f, offset yaw %.3f -> %.3f, base yaw %.3f -> %.3f pitch %.3f -> %.3f",
                         raw32(a0), raw32(a0 + 8u), before[0], real(a0 + 516u), before[1], real(a0 + 520u), before[2], real(a0 + 584u), before[3], real(a0 + 640u), before[4],
                         real(a0 + 644u));
        std::fprintf(stderr, "\n");
    }
    template <int... I>
    void installCallProbes(PS2Runtime *runtime, std::integer_sequence<int, I...>)
    {
        const PS2Runtime::RecompiledFunction hooks[] = {callProbe<I>...};
        for (size_t i = 0; i < sizeof...(I); ++i)
            if (runtime->hasFunction(g_calls[i].fn))
            {
                g_calls[i].original = runtime->lookupFunction(g_calls[i].fn);
                runtime->registerFunction(g_calls[i].fn, hooks[i]);
            }
            else
                std::fprintf(stderr, "[vr-call] no function at %08x (%s)\n", g_calls[i].fn, g_calls[i].name);
    }

    // ---- his root while he is fixed to a point of something (a colossus's fur, a ledge) ----
    // charrootdyn_parentpointxzfitstab(root, ?, an offset or 0) makes his place each frame from the point he is
    // parented to (a "geometry pointer" at root + 0xC0) and his offset from it in that point's own frame (root + 0x6D0).
    constexpr uint32_t kParentPointFit = 0x010E4020u, kAcceptRootOffset = 0x010D3D20u, kEdgePointStab = 0x010E31F0u, kUpdateParentGP = 0x010D5750u;
    constexpr uint32_t kRootParentGP = 0xC0u, kRootLocal = 0x6D0u;
    struct RootProbe
    {
        PS2Runtime::RecompiledFunction original[4] = {};
        uint64_t calls[4] = {}, told = 0;
    } g_rootProbe;
    template <int N>
    void rootProbe(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        RootProbe &r = g_rootProbe;
        g_ram = rdram;
        static const char *names[4] = {"parentpointxzfitstab", "acceptMotionRootOffset", "edgepointstab", "updateParentPointGPInfo"};
        static const bool told = std::getenv("SOTC_VR_TEST_ROOT") != nullptr;
        const uint32_t a0 = GPR_U32(ctx, 4), a1 = GPR_U32(ctx, 5), a2 = GPR_U32(ctx, 6), a3 = GPR_U32(ctx, 7), ra = GPR_U32(ctx, 31);
        const uint32_t object = raw32(kPlayerPointer);
        const bool his = inRam(object, 0xA00u) && (a0 == object + 0x90u || N == 1); // (his root's dynamics sit in his object, 0x90 in)
        ++r.calls[N];
        // SOTC_VR_TEST_ROOT_PUSH=<dx>,<dy>,<dz>@<tick>+<ticks>: his offset from the point he is parented to moved by
        // that much a frame, in the point's own frame, before the game makes his place from it.
        static const char *push = std::getenv("SOTC_VR_TEST_ROOT_PUSH");
        if (N == 0 && his && push && inRam(a0, 0x800u))
        {
            static float d[3];
            static unsigned long long at = 0, length = 0;
            static bool parsed = false;
            if (!parsed)
            {
                parsed = true;
                char *end = nullptr;
                d[0] = std::strtof(push, &end);
                d[1] = *end == ',' ? std::strtof(end + 1, &end) : 0.0f;
                d[2] = *end == ',' ? std::strtof(end + 1, &end) : 0.0f;
                at = *end == '@' ? std::strtoull(end + 1, &end, 10) : 0ull;
                length = *end == '+' ? std::strtoull(end + 1, &end, 10) : 1ull;
            }
            const uint64_t vb = ps2_stats::vblanks.load(std::memory_order_relaxed);
            static uint64_t lastVb = 0;
            if (vb >= at && vb < at + length && vb != lastVb)
            {
                lastVb = vb;
                float v[3];
                std::memcpy(v, g_ram + ((a0 + kRootLocal) & 0x1FFFFFCu), 12);
                v[0] += d[0], v[1] += d[1], v[2] += d[2];
                std::memcpy(g_ram + ((a0 + kRootLocal) & 0x1FFFFFCu), v, 12);
            }
        }
        const bool say = told && his && (r.told < 40u || g_body.frames % 30u == 0u) && r.told < 4000u;
        if (say && ++r.told)
        {
            std::fprintf(stderr, "[vr-root] game frame %llu: %s (call %llu) from %08x: a0 %08x a1 %08x a2 %08x a3 %08x; control mode %08x", static_cast<unsigned long long>(g_body.frames), names[N],
                         static_cast<unsigned long long>(r.calls[N]), ra, a0, a1, a2, a3, raw32(object + 0x7E0u));
            if (inRam(a0, 0x800u))
            {
                std::fprintf(stderr, "; his offset %.3f %.3f %.3f %.3f; the point:", real(a0 + kRootLocal), real(a0 + kRootLocal + 4u), real(a0 + kRootLocal + 8u), real(a0 + kRootLocal + 12u));
                for (uint32_t i = 0; i < 12u; ++i)
                    std::fprintf(stderr, " %08x", raw32(a0 + kRootParentGP + i * 4u));
            }
            if (N == 1 && inRam(a1, 16u))
                std::fprintf(stderr, "; at a1: %.3f %.3f %.3f %.3f", real(a1), real(a1 + 4u), real(a1 + 8u), real(a1 + 12u));
            if (N == 0 && inRam(a2, 16u))
                std::fprintf(stderr, "; at a2: %.3f %.3f %.3f %.3f", real(a2), real(a2 + 4u), real(a2 + 8u), real(a2 + 12u));
            std::fprintf(stderr, "\n");
        }
        else if (told && !his && r.calls[N] <= 3u)
            std::fprintf(stderr, "[vr-root] %s called for %08x (not him: %08x) from %08x\n", names[N], a0, object, ra);
        r.original[N](rdram, ctx, runtime);
    }
    // SOTC_VR_TEST_ROOTSCAN=1: which of the game's root-motion routines run with his object or his root as their
    // first or second argument, by what he is doing (at rest holding on, shaken, anything else).
    struct RootScan
    {
        uint32_t fn;
        const char *name;
        PS2Runtime::RecompiledFunction original = nullptr;
        uint64_t all = 0, his[3] = {};
    } g_rootScan[] = {
#include "vr_rootscan.inc"
    };
    template <int N>
    void rootScanHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        RootScan &r = g_rootScan[N];
        g_ram = rdram;
        const uint32_t a0 = GPR_U32(ctx, 4), a1 = GPR_U32(ctx, 5), object = raw32(kPlayerPointer);
        ++r.all;
        if (inRam(object, 0xA00u) && (a0 == object || a0 == object + 0x90u || a1 == object || a1 == object + 0x90u))
        {
            const uint32_t mode = raw32(object + 0x7E0u);
            ++r.his[mode == 0x018D9EB0u ? 0 : mode == 0x018D9F40u || mode == 0x018D9F58u ? 1 : 2];
        }
        r.original(rdram, ctx, runtime);
    }
    void rootScanReport()
    {
        if (!g_rootScan[0].original)
            return;
        std::fprintf(stderr, "[vr-rootscan] game frame %llu: calls with his object or root (at rest holding on / shaken / else; all calls):", static_cast<unsigned long long>(g_body.frames));
        for (RootScan &r : g_rootScan)
        {
            if (r.his[0] + r.his[1] + r.his[2] > 0u)
                std::fprintf(stderr, " %s@%08x %llu/%llu/%llu (%llu);", r.name, r.fn, static_cast<unsigned long long>(r.his[0]), static_cast<unsigned long long>(r.his[1]), static_cast<unsigned long long>(r.his[2]),
                             static_cast<unsigned long long>(r.all));
            r.all = r.his[0] = r.his[1] = r.his[2] = 0;
        }
        std::fprintf(stderr, "\n");
    }
    template <int... I>
    void installRootScan(PS2Runtime *runtime, std::integer_sequence<int, I...>)
    {
        static const PS2Runtime::RecompiledFunction hooks[] = {rootScanHook<I>...};
        int n = 0;
        for (size_t i = 0; i < sizeof...(I); ++i)
            if (runtime->hasFunction(g_rootScan[i].fn))
                g_rootScan[i].original = runtime->lookupFunction(g_rootScan[i].fn), runtime->registerFunction(g_rootScan[i].fn, hooks[i]), ++n;
        std::fprintf(stderr, "[vr-rootscan] %d of %zu routines hooked\n", n, sizeof...(I));
    }
    // xzfit(root, ?, ?, ?, ?; four floats): the game's slide over a surface he is fitted to (walking, and climbing fur
    // with the stick). SOTC_VR_TEST_XZFIT=1 logs what it is given and how far it moved him;
    // SOTC_VR_TEST_XZFIT_PUSH=<dx>,<dy>,<dz>[,<scale>] adds that much (world, metres) to his place before it runs while
    // he holds on, and/or scales the floats it is given.
    bool rootAxes(uint32_t object, V3 &X, V3 &Y, V3 &Z);
    float g_xzfitSign = 1.0f;
    PS2Runtime::RecompiledFunction g_xzfitOriginal = nullptr;
    void xzfitProbe(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        g_ram = rdram;
        static const bool told = std::getenv("SOTC_VR_TEST_XZFIT") != nullptr;
        static const char *push = std::getenv("SOTC_VR_TEST_XZFIT_PUSH");
        static uint64_t n = 0;
        const uint32_t a0 = GPR_U32(ctx, 4), a1 = GPR_U32(ctx, 5), a2 = GPR_U32(ctx, 6), a3 = GPR_U32(ctx, 7), t0 = GPR_U32(ctx, 8), object = raw32(kPlayerPointer);
        const bool his = inRam(object, 0xA00u) && (a0 == object + 0x90u || a0 == object || a1 == object + 0x90u || a1 == object), holds = his && holdMode(raw32(object + 0x7E0u));
        static int first = 0;
        if (told && first < 4 && ++first)
            std::fprintf(stderr, "[vr-xzfit] called: a0 %08x a1 %08x (his object %08x)\n", a0, a1, object);
        const float f[4] = {ctx->f[12], ctx->f[13], ctx->f[14], ctx->f[15]};
        float before[3] = {}, after[3] = {};
        if (his)
            std::memcpy(before, g_ram + ((object + 0xA0u) & 0x1FFFFFCu), 12);
        if (holds && push)
        {
            static float d[4] = {0, 0, 0, 1};
            static bool parsed = false;
            if (!parsed)
            {
                parsed = true;
                char *end = nullptr;
                d[0] = std::strtof(push, &end);
                for (int i = 1; i < 4 && *end == ','; ++i)
                    d[i] = std::strtof(end + 1, &end);
            }
            float v[3] = {before[0] + d[0], before[1] + d[1], before[2] + d[2]};
            std::memcpy(g_ram + ((object + 0xA0u) & 0x1FFFFFCu), v, 12);
            for (int i = 0; i < 4; ++i)
                ctx->f[12 + i] = f[i] * d[3];
        }
        // SOTC_VR_TEST_XZFIT_VEL=<x>,<y>,<z>: while he holds on, the speed it is handed (at a2) is replaced by this.
        static const char *vel = std::getenv("SOTC_VR_TEST_XZFIT_VEL");
        if (holds && vel && inRam(a2, 16u))
        {
            static float w[3];
            static bool parsed = false;
            if (!parsed)
            {
                parsed = true;
                char *end = nullptr;
                w[0] = std::strtof(vel, &end);
                for (int i = 1; i < 3 && *end == ','; ++i)
                    w[i] = std::strtof(end + 1, &end);
            }
            // (SOTC_VR_TEST_XZFIT_ALT=<calls>: its sign turned over every so many calls, to tell it from the colossus's carrying)
            static const int alt = std::getenv("SOTC_VR_TEST_XZFIT_ALT") ? std::atoi(std::getenv("SOTC_VR_TEST_XZFIT_ALT")) : 0;
            static uint64_t k = 0;
            const float sign = alt > 0 && (k++ / static_cast<uint64_t>(alt)) % 2u == 1u ? -1.0f : 1.0f;
            const float ww[3] = {w[0] * sign, w[1] * sign, w[2] * sign};
            std::memcpy(g_ram + (a2 & 0x1FFFFFCu), ww, 12);
            g_xzfitSign = sign;
        }
        g_xzfitOriginal(rdram, ctx, runtime);
        if (!his || !told)
            return;
        std::memcpy(after, g_ram + ((object + 0xA0u) & 0x1FFFFFCu), 12);
        if (V3 X, Y, Z; holds && rootAxes(object, X, Y, Z))
        {
            const uint32_t q = raw32(object + 0x90u + 0x13Cu);
            std::fprintf(stderr, "[vr-axes] %llu dt %.5f moved %.5f %.5f %.5f X %.3f %.3f %.3f Y %.3f %.3f %.3f Z %.3f %.3f %.3f q %.4f %.4f %.4f %.4f sign %.1f\n", static_cast<unsigned long long>(g_body.frames), f[1],
                         after[0] - before[0], after[1] - before[1], after[2] - before[2], X.x, X.y, X.z, Y.x, Y.y, Y.z, Z.x, Z.y, Z.z, real(q), real(q + 4u), real(q + 8u), real(q + 12u), g_xzfitSign);
        }
        if (++n <= 6u || (holds && n % 10u == 0u) || n % 200u == 0u)
        {
            std::fprintf(stderr, "[vr-xzfit] game frame %llu mode %04x: a1 %08x a2 %08x a3 %08x t0 %08x; f %.4f %.4f %.4f %.4f; moved %.4f %.4f %.4f", static_cast<unsigned long long>(g_body.frames),
                         raw32(object + 0x7E0u) & 0xFFFFu, a1, a2, a3, t0, f[0], f[1], f[2], f[3], after[0] - before[0], after[1] - before[1], after[2] - before[2]);
            for (uint32_t a : {a1, a2, a3, t0})
                if (inRam(a, 16u))
                    std::fprintf(stderr, "; at %08x: %.4f %.4f %.4f %.4f", a, real(a), real(a + 4u), real(a + 8u), real(a + 12u));
            std::fprintf(stderr, "\n");
        }
    }
    // His root's own axes in the world (his turn: a quaternion x y z w, pointed to from his root's dynamics).
    bool rootAxes(uint32_t object, V3 &X, V3 &Y, V3 &Z)
    {
        const uint32_t at = raw32(object + 0x90u + 0x13Cu);
        if (!inRam(at, 16u))
            return false;
        // (the game's turn is the other way round from the usual reading: measured in runs al1 and al2, where a speed
        // handed to the slide along x and along z moved him 1.18 and 1.06 of it along these X and Z, and nowhere else)
        const double x = -real(at), y = -real(at + 4u), z = -real(at + 8u), w = real(at + 12u), n = x * x + y * y + z * z + w * w;
        if (!(n > 0.5 && n < 2.0))
            return false;
        X = V3{1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w)};
        Y = V3{2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w)};
        Z = V3{2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)};
        return true;
    }
    // xzfit(his object, the animation's root place, its speed, ...; f13 the frame's seconds): see Slide.
    PS2Runtime::RecompiledFunction g_slideOriginal = nullptr;
    void slideHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        g_ram = rdram;
        Slide &sl = g_slide;
        const uint32_t a0 = GPR_U32(ctx, 4), a2 = GPR_U32(ctx, 6), object = raw32(kPlayerPointer);
        static const bool told = std::getenv("SOTC_VR_TEST_SLIDE") != nullptr;
        V3 X, Y, Z, sent{};
        float before[3] = {};
        bool drove = false;
        if (sl.on && inRam(object, 0xA00u) && a0 == object && inRam(a2, 16u) && raw32(object + 0x7E0u) == 0x018D9EB0u && rootAxes(object, X, Y, Z))
        {
            ++sl.calls;
            // (the player's own stick climbs him as the game does while the hands ask for nothing)
            float ox = 0, of = 0, px = 0, pf = 0;
            native_vr::climbSticks(ox, of, px, pf);
            const double dt = std::clamp(static_cast<double>(ctx->f[13]), 0.004, 0.05);
            // (what his body is short of the view over the surface, most of it each frame: it is measured again every
            // frame, so what the slide leaves undone, or a shake has slid him, is sent again)
            const V3 owed = sl.steadyHave ? sl.steady : sl.owed;
            double vx = kSlideGain * dot(owed, X) / dt, vz = kSlideGain * dot(owed, Z) / dt;
            const double speed = std::hypot(vx, vz);
            if (speed > kSlideTop)
                vx *= kSlideTop / speed, vz *= kSlideTop / speed;
            // (a number that is not one - a hand whose tracking was lost, a view not placed yet - never reaches the
            // game's routine: see run sn1 for what the game does with one)
            static uint64_t notNumbers = 0;
            const bool sane = std::isfinite(vx) && std::isfinite(vz);
            if (!sane && ++notNumbers <= 10u)
                std::fprintf(stderr, "[vr-tie] game frame %llu: the slide's speed came out as no number (owed %.3f %.3f %.3f): nothing sent (%llu so far)\n", static_cast<unsigned long long>(g_body.frames), owed.x,
                             owed.y, owed.z, static_cast<unsigned long long>(notNumbers));
            static const char *testNan = std::getenv("SOTC_VR_TEST_SLIDE_NAN"); // (tests: from this game frame on the speed sent is no number, past the guard)
            const bool inject = testNan && g_body.frames >= std::strtoull(testNan, nullptr, 10);
            if (inject)
                vx = vz = std::nan("");
            if ((sane || inject) && (inject || speed * dt > 0.0005 || std::fabs(ox) + std::fabs(of) < 0.3f))
            {
                const float v[3] = {static_cast<float>(vx), 0.0f, static_cast<float>(vz)};
                std::memcpy(before, g_ram + ((object + 0xA0u) & 0x1FFFFFCu), 12);
                std::memcpy(g_ram + (a2 & 0x1FFFFFCu), v, 12);
                sent = X * (vx * dt) + Z * (vz * dt);
                sl.asked += length(sent), sl.sent = sent;
                if (length(sent) > 0.0005)
                {
                    ++sl.driven;
                    if (sl.owedSince != 0u)
                    {
                        const uint64_t waited = g_body.frames > sl.owedSince ? g_body.frames - sl.owedSince : 0u;
                        ++sl.starts, sl.startFrames += waited, sl.startWorst = std::max(sl.startWorst, waited), sl.owedSince = 0;
                    }
                }
                drove = true;
            }
        }
        native_vr::gameThreadMark(drove ? "in the game's slide, with the mod's speed" : "in the game's slide, as the game called it");
        { const bool was = cutWas(runtime); g_slideOriginal(rdram, ctx, runtime); cutNote(runtime, 4, was); }
        native_vr::gameThreadMark("past the game's slide");
        if (drove && length(sent) > 0.0005)
        {
            float after[3];
            std::memcpy(after, g_ram + ((object + 0xA0u) & 0x1FFFFFCu), 12);
            const V3 moved{after[0] - before[0], after[1] - before[1], after[2] - before[2]};
            if (length(moved) < 0.5)
            {
                g_shakePull.stuck = length(sent) > 0.002 && dot(moved, sent) < 0.25 * dot(sent, sent) ? g_shakePull.stuck + 1u : 0u;
                if (g_shakePull.after > 0)
                    g_shakePull.went += dot(moved, g_shakePull.way);
                sl.slideUp += dot(moved, sent), sl.slideDown += dot(sent, sent);
                if (length(sent) > 0.002 && dot(moved, sent) < 0.25 * dot(sent, sent))
                {
                    ++sl.blocked;
                    // (where the game does not let him go on: a stretch of 15 such frames is told once, for the logs)
                    static uint64_t run = 0, was = 0, told15 = 0;
                    run = g_body.frames - was <= 3u ? run + 1u : 1u, was = g_body.frames;
                    if (run == 15u && ++told15 <= 60u)
                        std::fprintf(stderr, "[vr-tie] game frame %llu: 15 pulls in a row did not move him: asked %.2f across, %.2f up his body (m a frame x 100), he went %.3f; up is %.2f %.2f %.2f, out is %.2f %.2f %.2f\n",
                                     static_cast<unsigned long long>(g_body.frames), 100.0 * dot(sent, X), 100.0 * dot(sent, Z), 100.0 * length(moved), Z.x, Z.y, Z.z, Y.x, Y.y, Y.z);
                }
            }
        }
        if (drove && told && length(sent) > 0.0005 && sl.driven % 20u == 1u)
        {
            float after[3];
            std::memcpy(after, g_ram + ((object + 0xA0u) & 0x1FFFFFCu), 12);
            std::fprintf(stderr, "[vr-slide] game frame %llu: sent %.4f %.4f %.4f, he went %.4f %.4f %.4f (the slide's own count; the colossus carries him besides); still owed %.3f\n",
                         static_cast<unsigned long long>(g_body.frames), sent.x, sent.y, sent.z, after[0] - before[0], after[1] - before[1], after[2] - before[2], length(sl.owed));
        }
    }
    // SOTC_VR_TEST_ATTR=1: what the game reads as the kind of surface under him (charrootdyn_getCollisionAttribute),
    // told whenever it changes.
    // The point the game's own camera looks at when it looks at the colossus (GAMEUTIL_get_boss_interest_position): kept
    // each time the game asks for it.
    PS2Runtime::RecompiledFunction g_interestOriginal = nullptr;
    struct BossPoint { V3 at; uint64_t frame = 0, calls = 0; uint32_t answer = 0; bool have = false; } g_bossPoint;
    void interestHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        g_ram = rdram;
        const uint32_t out = GPR_U32(ctx, 4), caller = GPR_U32(ctx, 31);
        g_interestOriginal(rdram, ctx, runtime);
        BossPoint &q = g_bossPoint;
        ++q.calls, q.answer = GPR_U32(ctx, 2);
        if (!inRam(out, 16u))
            return;
        const V3 at{real(out), real(out + 4u), real(out + 8u)};
        static const bool tell = std::getenv("SOTC_VR_TEST_BOSS") != nullptr;
        if (tell && q.calls % 60u == 1u)
            std::fprintf(stderr, "[vr-boss] game frame %llu: asked from %08x (%llu times): answer %u, %.2f %.2f %.2f; he is at %.2f %.2f %.2f\n", static_cast<unsigned long long>(g_body.frames), caller,
                         static_cast<unsigned long long>(q.calls), q.answer, at.x, at.y, at.z, real(raw32(kPlayerPointer) + kPlayerPos), real(raw32(kPlayerPointer) + kPlayerPos + 4u), real(raw32(kPlayerPointer) + kPlayerPos + 8u));
        if (finite(at) && q.answer)
            q.at = at, q.frame = g_body.frames, q.have = true;
    }
    // GRAB_ANY, a cheat (asked for by a player, 2026-12-22): he may hold and climb a surface that is a colossus's (bit 0 of its
    // kind) and not marked as no hold (bit 1), or grass and vines (bit 2). That is the rule of the game's own judges:
    // 013b5cc8 for the next piece of surface he slides onto, 013b5fb0 for a break between two; and of the first catch of a
    // hold (013ca238, which asks by IsGeoColStatus, 0139ad68: that has no other use of these two bits). With the cheat the mark
    // is left out of the answer, for the player's own climbing routines only: what an arrow or the sword hits is as it was.
    PS2Runtime::RecompiledFunction g_kindOriginal[2] = {};
    uint64_t g_kindFreed = 0;
    bool climbAsks(uint32_t ra)
    {
        static const uint32_t from[][2] = {{0x013B5CC8u, 0x013B5DB8u}, {0x013B5FB0u, 0x013B5FF0u}, {0x0139AD68u, 0x0139ADA8u}, {0x013CA508u, 0x013CAD58u}};
        for (const auto &r : from)
            if (ra >= r[0] && ra < r[1])
                return true;
        return false;
    }
    template <int N> void kindHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        g_ram = rdram;
        const uint32_t ra = GPR_U32(ctx, 31);
        g_kindOriginal[N](rdram, ctx, runtime);
        // (tests, SOTC_VR_TEST_BARE=<game frame>: from then on a colossus's fur is marked as no hold)
        static const char *bare = std::getenv("SOTC_VR_TEST_BARE");
        static const uint64_t bareFrom = bare ? std::strtoull(bare, nullptr, 10) : 0u;
        if (bare && g_body.frames >= bareFrom && (GPR_U64(ctx, 2) & 7u) == 1u)
            SET_GPR_U64(ctx, 2, GPR_U64(ctx, 2) | 2ull);
        const uint64_t v = GPR_U64(ctx, 2);
        static const bool tell = std::getenv("SOTC_VR_TEST_GRAB_LOG") != nullptr;
        if (tell)
        {
            static std::map<std::pair<uint32_t, uint32_t>, uint64_t> seen;
            uint64_t &n = seen[{ra, static_cast<uint32_t>(v)}];
            if (++n == 1u || n == 100u || n == 10000u)
                std::fprintf(stderr, "[vr-kind] game frame %llu: asked from %08x: kind %08x (%llu times)\n", static_cast<unsigned long long>(g_body.frames), ra, static_cast<uint32_t>(v), static_cast<unsigned long long>(n));
        }
        // (told for the logs, cheat or not: how often such a part stops a climb. The next piece asked for while he hangs on fur)
        if ((v & 7u) == 3u && ra >= 0x013B5CC8u && ra < 0x013B5DB8u && !native_vr::settings().grabAny)
        {
            static uint64_t stops = 0, was = 0;
            if (g_body.frames != was && (was = g_body.frames, ++stops) <= 5u || stops % 200u == 0u)
                std::fprintf(stderr, "[vr-climb] game frame %llu: the next piece of the colossus is marked as no hold (kind %08x): the game stops him at its edge (%llu frames so far)\n",
                             static_cast<unsigned long long>(g_body.frames), static_cast<uint32_t>(v), static_cast<unsigned long long>(stops));
        }
        if ((v & 7u) == 3u && native_vr::settings().grabAny && climbAsks(ra))
        {
            SET_GPR_U64(ctx, 2, v & ~2ull);
            if (++g_kindFreed == 1u || g_kindFreed % 5000u == 0u)
                std::fprintf(stderr, "[vr-climb] game frame %llu: a part marked as no hold is let be climbed (GRAB_ANY; %llu times so far)\n", static_cast<unsigned long long>(g_body.frames), static_cast<unsigned long long>(g_kindFreed));
        }
    }
    // The kind of the surface he is on is also kept in his own record (at 1680, and the one before at 1688) while he is
    // shaken: charrootdyn_getGPPlaneInfoByCollisionDBData writes it straight from the colossus's data, and what asks
    // there let him drop on the second frame of every shake (runs h-*, m1-*, m2-*, 2026-12-22). His own record only.
    PS2Runtime::RecompiledFunction g_planeOriginal = nullptr;
    void planeHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        g_ram = rdram;
        const uint32_t cls = GPR_U32(ctx, 4);
        g_planeOriginal(rdram, ctx, runtime);
        if (!native_vr::settings().grabAny || !inRam(cls, 0x6A0u) || cls != raw32(kPlayerPointer) + 0x90u)
            return;
        for (const uint32_t at : {1680u, 1688u})
            if (const uint32_t v = raw32(cls + at); (v & 7u) == 3u)
            {
                const uint32_t w = v & ~2u;
                std::memcpy(rdram + ((cls + at) & 0x1FFFFFFu), &w, 4);
            }
    }
    // The same field's other writers get their copy here; the record they write to is in a register they keep.
    PS2Runtime::RecompiledFunction g_copyOriginal = nullptr;
    void copyHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        g_ram = rdram;
        const uint32_t ra = GPR_U32(ctx, 31), to = GPR_U32(ctx, 4);
        const uint32_t cls = ra == 0x010D5908u || ra == 0x010DC2A4u ? GPR_U32(ctx, 18) : ra == 0x010DC35Cu ? GPR_U32(ctx, 17) : ra == 0x010D826Cu ? GPR_U32(ctx, 16) : 0u;
        g_copyOriginal(rdram, ctx, runtime);
        if (!cls || !native_vr::settings().grabAny || !inRam(to, 8u) || cls != raw32(kPlayerPointer) + 0x90u)
            return;
        if (const uint32_t v = raw32(to); (v & 7u) == 3u)
        {
            const uint32_t w = v & ~2u;
            std::memcpy(rdram + (to & 0x1FFFFFFu), &w, 4);
        }
    }
    // (tests, SOTC_VR_TEST_MARK_LOG=1: who reads a bare part's mark at its source, by his control mode; =2: and every
    // reader of the copy gets it without the mark)
    PS2Runtime::RecompiledFunction g_markOriginal[2] = {};
    template <int N> void markProbe(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        g_ram = rdram;
        static const int how = std::atoi(std::getenv("SOTC_VR_TEST_MARK_LOG"));
        const uint32_t ra = GPR_U32(ctx, 31), a0 = GPR_U32(ctx, 4), sp = GPR_U32(ctx, 29);
        g_markOriginal[N](rdram, ctx, runtime);
        const uint32_t at = N == 0 ? a0 : GPR_U32(ctx, 2);
        if (!inRam(at, 8u))
            return;
        const uint32_t v = raw32(at), object = raw32(kPlayerPointer), mode = inRam(object, 0xA00u) ? raw32(object + 0x7E0u) & 0xFFFFu : 0u;
        if ((v & 7u) != 3u)
            return;
        // (the short readers in between pass their caller on: 010c1f68 keeps it at 16 over its own frame)
        const uint32_t up = N == 0 && ra == 0x010C1F7Cu ? raw32(sp + 16u) : 0u;
        static std::map<std::pair<uint64_t, uint32_t>, uint64_t> seen;
        if (++seen[{(static_cast<uint64_t>(ra) << 32) | up, mode}] == 1u)
            std::fprintf(stderr, "[vr-mark-read] game frame %llu mode %04x: %s from %08x (%08x): kind %08x\n", static_cast<unsigned long long>(g_body.frames), mode, N == 0 ? "copy" : "address", ra, up, v);
        if (N == 0 && how == 2)
        {
            const uint32_t w = v & ~2u;
            std::memcpy(rdram + (at & 0x1FFFFFFu), &w, 4);
        }
    }
    PS2Runtime::RecompiledFunction g_attrOriginal = nullptr;
    void attrProbe(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        g_ram = rdram;
        const uint32_t a0 = GPR_U32(ctx, 4), a1 = GPR_U32(ctx, 5), a2 = GPR_U32(ctx, 6), ra = GPR_U32(ctx, 31), object = raw32(kPlayerPointer);
        g_attrOriginal(rdram, ctx, runtime);
        const uint32_t v0 = GPR_U32(ctx, 2);
        static uint32_t last = 0xFFFFFFFFu, lastRa = 0;
        static uint64_t n = 0;
        if (inRam(object, 0xA00u) && (a0 == object || a0 == object + 0x90u) && (v0 != last || ra != lastRa) && ++n < 400u)
        {
            std::fprintf(stderr, "[vr-attr] game frame %llu mode %04x: the surface's kind %08x (asked from %08x; a1 %08x a2 %08x); his point %08x %08x\n", static_cast<unsigned long long>(g_body.frames),
                         raw32(object + 0x7E0u) & 0xFFFFu, v0, ra, a1, a2, raw32(object + 0x90u + 0xC0u), raw32(object + 0x90u + 0xC4u));
            last = v0, lastRa = ra;
        }
    }
    // motrootdyn_startpendulum_nochange_parent(his object, his root): the game lets him dangle from his hold - the start
    // of a shake (the control mode goes to 018d9f40 a frame later). SOTC_VR_TEST_NO_PENDULUM=1: the start is left out.
    PS2Runtime::RecompiledFunction g_pendulumOriginal = nullptr;
    uint64_t g_pendulumStarts = 0, g_pendulumLeftOut = 0;
    void pendulumHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        g_ram = rdram;
        static const bool leaveOut = std::getenv("SOTC_VR_TEST_NO_PENDULUM") != nullptr;
        const uint32_t a0 = GPR_U32(ctx, 4), object = raw32(kPlayerPointer);
        ++g_pendulumStarts;
        if (leaveOut && inRam(object, 0xA00u) && a0 == object)
        {
            if (++g_pendulumLeftOut <= 40u)
                std::fprintf(stderr, "[vr-climb] game frame %llu: the game asked to let him dangle (control mode %08x): left out (%llu so far)\n", static_cast<unsigned long long>(g_body.frames),
                             raw32(object + 0x7E0u), static_cast<unsigned long long>(g_pendulumLeftOut));
            return;
        }
        g_pendulumOriginal(rdram, ctx, runtime);
    }
    void installRootProbes(PS2Runtime *runtime)
    {
        if (std::getenv("SOTC_VR_TEST_NO_PENDULUM") && runtime->hasFunction(0x010E6988u))
            g_pendulumOriginal = runtime->lookupFunction(0x010E6988u), runtime->registerFunction(0x010E6988u, pendulumHook);
        if (std::getenv("SOTC_VR_TEST_BOSS") && runtime->hasFunction(0x01341EE8u))
            g_interestOriginal = runtime->lookupFunction(0x01341EE8u), runtime->registerFunction(0x01341EE8u, interestHook);
        if (std::getenv("SOTC_VR_TEST_ATTR") && runtime->hasFunction(0x010DE258u))
            g_attrOriginal = runtime->lookupFunction(0x010DE258u), runtime->registerFunction(0x010DE258u, attrProbe);
        if (runtime->hasFunction(0x010DF150u))
            g_planeOriginal = runtime->lookupFunction(0x010DF150u), runtime->registerFunction(0x010DF150u, planeHook);
        if (runtime->hasFunction(0x01132AF0u))
            g_copyOriginal = runtime->lookupFunction(0x01132AF0u), runtime->registerFunction(0x01132AF0u, copyHook);
        if (std::getenv("SOTC_VR_TEST_MARK_LOG") && runtime->hasFunction(0x01132AF0u) && runtime->hasFunction(0x01125B30u))
        {
            g_markOriginal[0] = runtime->lookupFunction(0x01132AF0u), runtime->registerFunction(0x01132AF0u, markProbe<0>);
            g_markOriginal[1] = runtime->lookupFunction(0x01125B30u), runtime->registerFunction(0x01125B30u, markProbe<1>);
        }
        if (runtime->hasFunction(0x0134C400u))
            g_kindOriginal[0] = runtime->lookupFunction(0x0134C400u), runtime->registerFunction(0x0134C400u, kindHook<0>);
        if (runtime->hasFunction(0x010DE258u))
            g_kindOriginal[1] = runtime->lookupFunction(0x010DE258u), runtime->registerFunction(0x010DE258u, kindHook<1>);
        if (!g_kindOriginal[0] || !g_kindOriginal[1])
            std::fprintf(stderr, "[vr-climb] the surface's kind: NOT FOUND, no GRAB_ANY\n");
        if (runtime->hasFunction(0x001B3410u))
            g_recoverOriginal[0] = runtime->lookupFunction(0x001B3410u), runtime->registerFunction(0x001B3410u, recoverHook<0>);
        if (runtime->hasFunction(0x00100C80u))
            g_recoverOriginal[1] = runtime->lookupFunction(0x00100C80u), runtime->registerFunction(0x00100C80u, recoverHook<1>);
        std::fprintf(stderr, "[vr-tie] the game's recover point is watched: iosJumpRecoverPoint %s, LoaderSysJumpRecoverPoint %s\n", g_recoverOriginal[0] ? "hooked" : "NOT FOUND", g_recoverOriginal[1] ? "hooked" : "NOT FOUND");
        if (runtime->hasFunction(0x010EB858u) && !std::getenv("SOTC_VR_TEST_XZFIT") && !std::getenv("SOTC_VR_TEST_XZFIT_PUSH") && !std::getenv("SOTC_VR_TEST_XZFIT_VEL"))
            g_slideOriginal = runtime->lookupFunction(0x010EB858u), runtime->registerFunction(0x010EB858u, slideHook);
        if ((std::getenv("SOTC_VR_TEST_XZFIT") || std::getenv("SOTC_VR_TEST_XZFIT_PUSH") || std::getenv("SOTC_VR_TEST_XZFIT_VEL")) && runtime->hasFunction(0x010EB858u))
            g_xzfitOriginal = runtime->lookupFunction(0x010EB858u), runtime->registerFunction(0x010EB858u, xzfitProbe);
        if (std::getenv("SOTC_VR_TEST_ROOTSCAN"))
            installRootScan(runtime, std::make_integer_sequence<int, static_cast<int>(sizeof(g_rootScan) / sizeof(g_rootScan[0]))>{});
        static const uint32_t fns[4] = {kParentPointFit, kAcceptRootOffset, kEdgePointStab, kUpdateParentGP};
        static const PS2Runtime::RecompiledFunction mine[4] = {rootProbe<0>, rootProbe<1>, rootProbe<2>, rootProbe<3>};
        if (!std::getenv("SOTC_VR_TEST_ROOT") && !std::getenv("SOTC_VR_TEST_ROOT_PUSH"))
            return;
        for (int i = 0; i < 4; ++i)
            if (runtime->hasFunction(fns[i]))
                g_rootProbe.original[i] = runtime->lookupFunction(fns[i]), runtime->registerFunction(fns[i], mine[i]);
            else
                std::fprintf(stderr, "[vr-root] no function at %08x\n", fns[i]);
    }

    // ---- his body under the view ----
    // The game makes his whole pose from his own turn and place (GetMotionMatrix, several times a frame: after each
    // change its own leg and hand fitting makes). In first person his turn is replaced for the length of that call by
    // the one the head leads (BODY=head), so every pass, and everything hung on his bones (weapons, his hair, the
    // cloak), is made from the same turned body. His own turn is put back at once: the game walks, jumps and grabs by
    // it as before. (The idea is Disonomouss/RDRVR's LockFacing and dariulone/cyberpunk-vr-port's head-led body, both
    // MIT; no code is copied.)
    // The line from his left leg's root to his right's, in his root bone's own frame (the same in every pose: both
    // hang on that bone), read from a finished pose.
    V3 g_hipLocal;
    bool g_hipHave = false;
    void hipLine(uint32_t matrices)
    {
        const Mat root = loadMat(matrices);
        const V3 d = bonePos(matrices, 5u) - bonePos(matrices, 1u), x = unit(root.x), y = unit(root.y), z = unit(root.z);
        if (!finite(d) || length(d) < 0.02 || length(root.x) < 1e-3)
            return;
        g_hipLocal = unit(V3{dot(d, x), dot(d, y), dot(d, z)});
        g_hipHave = true;
    }
    void motionHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        g_ram = rdram;
        Body &b = g_body;
        // (a3: the bones' own turns, the root's first: its turn in the world, the pose's start)
        const uint32_t matrices = GPR_U32(ctx, 4), rootQuat = GPR_U32(ctx, 7), object = raw32(kPlayerPointer);
        const bool his = inRam(object, 0xA00u) && matrices == raw32(object + kPlayerMatrices) && inRam(rootQuat, 16u);
        const uint32_t own = his ? raw32(object + kPlayerRootQuat) : 0u;
        if (his && inRam(own, 16u))
        {
            const Quat g{-real(rootQuat), -real(rootQuat + 4u), -real(rootQuat + 8u), real(rootQuat + 12u)};
            V3 ax, ay, az;
            axesOf(Quat{-real(own), -real(own + 4u), -real(own + 8u), real(own + 12u)}, ax, ay, az);
            const V3 facing = level(az); // (he faces along his own +z)
            // Some of the game's animations turn his hips far from the way he faces (its turn-arounds: over 100
            // degrees for a few frames, seen in a test). What they turn beyond 35 degrees is taken out, so the body
            // under the view does not swing round when the stick is pulled back. (His standing pose keeps its own
            // quarter turn of the hips: that is how he is drawn.)
            double excess = 0, un = 0;
            if (g_hipHave && length(facing) > 0.5)
            {
                V3 gx, gy, gz;
                axesOf(g, gx, gy, gz);
                const V3 hips = level(gx * g_hipLocal.x + gy * g_hipLocal.y + gz * g_hipLocal.z);
                if (length(hips) > 0.5)
                {
                    const double anim = leftOf(facing, turnLeft(hips, kPi * 0.5)), most = 35.0 * kPi / 180.0;
                    b.hipAnim = anim;
                    un = native_vr::settings().bodySquare ? b.untwist : 0.0;
                    excess = (anim - un) - std::clamp(anim - un, -most, most);
                }
            }
            double delta = 0;
            b.untwistUsed = 0;
            if (b.first && b.bodyHave && native_vr::settings().bodyFollow && length(facing) > 0.5)
            {
                delta = wrapPi(leftOf(facing, turnLeft(b.fwd, b.bodyYaw)) - excess - un) * b.bodyBlend;
                b.untwistUsed = un * b.bodyBlend;
            }
            // (the upper body's own turn, given in poseHook: the head's lead without the part squared out of the legs)
            b.upperTurn = native_vr::settings().bodyUpper ? wrapPi(delta + b.untwistUsed) : 0.0;
            b.upperFrame = b.frames;
            const V3 drawn = length(facing) > 0.5 ? turnLeft(facing, delta) : b.fwd;
            b.drawnFwd = drawn;
            b.drawnYaw = leftOf(b.fwd, drawn);
            b.bodyDelta = delta;
            ++b.bodyPoses;
            if (std::fabs(delta) > 1e-4)
            {
                // q' = (the turn about up) x q; up is +y, and a turn to the left is +y's by the world's hand
                const double th = delta * b.hand, s = std::sin(th * 0.5), c = std::cos(th * 0.5);
                const Quat q{c * g.x + s * g.z, c * g.y + s * g.w, c * g.z - s * g.x, c * g.w - s * g.y};
                uint8_t keep[16];
                uint8_t *at = g_ram + (rootQuat & 0x1FFFFFCu);
                std::memcpy(keep, at, 16);
                const float f[4] = {static_cast<float>(-q.x), static_cast<float>(-q.y), static_cast<float>(-q.z), static_cast<float>(q.w)};
                std::memcpy(at, f, 16);
                { const bool was = cutWas(runtime); g_motionOriginal(rdram, ctx, runtime); cutNote(runtime, 2, was); }
                std::memcpy(at, keep, 16);
                ++b.bodyTurned;
                b.bodyDeltaMax = std::max(b.bodyDeltaMax, std::fabs(delta));
                hipLine(matrices);
                return;
            }
        }
        { const bool was = cutWas(runtime); g_motionOriginal(rdram, ctx, runtime); cutNote(runtime, 2, was); }
        if (his)
            hipLine(matrices);
    }
    // Once a game frame (the camera built): where the head leads his body. It holds while the head is within
    // BODY_DEAD_ZONE of it (70 degrees while the head looks more than 30 degrees down: looking at the belt or a hip
    // does not turn the body away from under the eyes), then follows the head at BODY_TURN_SPEED until the head rests.
    // On a horse, and while a grip holds on, the body is the game's.
    void bodyStep(const Player &p, double dt, float carried)
    {
        Body &b = g_body;
        const native_vr::Settings &s = native_vr::settings();
        const double h = headYaw(), pitch = headPitch();
        if (!b.bodyHave)
            b.bodyYaw = h, b.bodyHave = true, b.bodyTurning = false, b.lastHeadYaw = h, b.bodyBlend = 0;
        if (carried != 0.0f)
            b.bodyYaw = h, b.lastHeadYaw = h, b.bodyTurning = false; // (a recentre turned the play space under it: under the head again)
        const double rate = std::fabs(wrapPi(h - b.lastHeadYaw)) / std::max(dt, 1e-3), diff = wrapPi(h - b.bodyYaw);
        b.lastHeadYaw = h;
        const double tol = (pitch < -30.0 * kPi / 180.0 ? 70.0 : s.bodyDeadDeg) * kPi / 180.0;
        if (!b.bodyTurning && std::fabs(diff) > tol)
            b.bodyTurning = true;
        if (b.bodyTurning)
        {
            const double step = s.bodyTurnSpeed * kPi / 180.0 * dt;
            b.bodyYaw = std::fabs(diff) <= step ? h : wrapPi(b.bodyYaw + (diff > 0 ? step : -step));
            if (std::fabs(wrapPi(h - b.bodyYaw)) < 0.5 * kPi / 180.0 && rate < 10.0 * kPi / 180.0)
                b.bodyTurning = false;
        }
        // His body is turned only in the game's control modes seen on foot (read from the running game on the test
        // route: standing, walking, attacking, turning, the sword raised, in the air, and 0x018D9C28, which begins
        // the roll a grip gives while walking). In every other one (the roll itself, climbing, hanging, riding,
        // swimming: the last four not reached by a test yet) it is the game's, as it must be where his body lies
        // against something.
        const uint32_t horse = raw32(p.object + kPlayerHorse), mode = raw32(p.object + 0x7E0u);
        const bool riding = horse != 0u && horse != p.object, holding = native_vr::gripHeld(0) || native_vr::gripHeld(1);
        bool onFoot = false;
        // (0x018D9A90 a weapon change, 0x018D9B80 the bow drawn, 0x018D9B98 the shot: seen in the bow's tests)
        for (const uint32_t known : {0x018D99D0u, 0x018D99E8u, 0x018D9A18u, 0x018D9A30u, 0x018D9B08u, 0x018D9BF8u, 0x018D9C28u, 0x018D9A90u, 0x018D9B80u, 0x018D9B98u})
            onFoot = onFoot || mode == known;
        const double goal = s.bodyFollow && !riding && onFoot ? 1.0 : 0.0, step = dt / 0.25;
        b.bodyBlend = std::clamp(b.bodyBlend + std::clamp(goal - b.bodyBlend, -step, step), 0.0, 1.0);
        {
            const double want = std::clamp(b.hipAnim, -40.0 * kPi / 180.0, 40.0 * kPi / 180.0);
            b.untwist += (want - b.untwist) * std::min(1.0, dt / 0.35);
        }
        // (the holsters hang on the body the head leads, also while the drawn one is the game's: holding on, riding)
        native_vr::setBodyYaw(static_cast<float>(b.bodyYaw));
        // The count of results: how far his drawn hips (the line from his left leg's root to his right's, turned a
        // quarter left: his front) face from the head's way, to the left, on the frames the body is his to turn and
        // has come to rest. It should stay within the dead zone (70 degrees while the head looks down).
        const V3 hips = level(bonePos(p.matrices, 5u) - bonePos(p.matrices, 1u));
        const V3 cf = length(hips) > 0.5 ? turnLeft(hips, kPi * 0.5) : V3{};
        if (length(cf) > 0.5 && b.bodyBlend >= 1.0 && !b.bodyTurning && pitch >= -30.0 * kPi / 180.0)
        {
            const double off = leftOf(turnLeft(b.fwd, h), cf);
            b.shoulderOffSum += off, b.shoulderOffMax = std::max(b.shoulderOffMax, std::fabs(off)), ++b.shoulderOffN;
        }
        const V3 sh = level(bonePos(p.matrices, 22u) - bonePos(p.matrices, 14u));
        if (length(sh) > 0.5 && b.bodyBlend >= 1.0 && !b.bodyTurning && pitch >= -30.0 * kPi / 180.0)
        {
            const double off = leftOf(turnLeft(b.fwd, h), turnLeft(sh, kPi * 0.5));
            b.chestOffSum += off, b.chestOffMax = std::max(b.chestOffMax, std::fabs(off)), ++b.chestOffN;
        }
        static uint32_t lastMode = 0, lines = 0;
        if (mode != lastMode && lines < 4000u && ++lines)
        {
            // (which of the game's control modes are climbing and hanging is not known yet: each change is logged)
            std::fprintf(stderr, "[vr-body] game frame %llu: control mode %08x -> %08x%s%s%s\n", static_cast<unsigned long long>(b.frames), lastMode, mode,
                         riding ? ", riding" : "", holding ? ", a grip holds" : "", onFoot ? "" : " (not one seen on foot: his body is the game's)");
            lastMode = mode;
        }
    }

    // ---- his own body kept in the picture (KEEP_BODY) ----
    // The game leaves a model out when its bounding ball is outside the camera's view (modelClipSkin for bodies,
    // modelClipSolid for things: both answer -2.0 for "not drawn"). In first person the camera is at his eyes, and his
    // body, what he holds and the horse under him are under and beside the eyes: with the head level or up the game
    // left them all out, hands and sword too. (Until this the launcher stood the camera 0.6 behind the head instead:
    // that drew them, but his own shadow's volume is built for the camera, and the eyes were then inside it, so the
    // shadow turned over the whole picture as the head moved: "the lighting inverting", the player's first session;
    // runs sh-0, sh-0.6.) Here a model within KEEP_NEAR of his hips that the game has just left out for the view alone
    // is asked again with the view test off (bit 0 of the word at its data + 24, put back at once).
    constexpr uint32_t kClipSkin = 0x01098450u, kClipSolid = 0x01098840u;
    PS2Runtime::RecompiledFunction g_clipOriginal[2] = {nullptr, nullptr};
    struct Keep
    {
        uint64_t asked = 0, nearby = 0, leftOut = 0, kept = 0, still = 0, told = 0;
    } g_keep[2];
    // His body is three models on one skeleton, known by the names of their materials (the model's data, from +0x80):
    // his clothes ("wanda_wear", his own instance), his skin with the face and both arms ("wanda_face2",
    // "shoulder_kawa"), and his cloak ("wanda_mantle"). Until 2026-12-19 BODY_SHOW's arms-only left both of the others
    // out whole, the arms with them: "the arms only just doesn't show anything" (the player; run ao2). Only the cloak
    // is left out whole now (it hangs from the upper arms' bones, which stay); the other two are drawn into points
    // bone by bone (hideHead), all but the arms.
    bool mantleModel(uint32_t model)
    {
        const uint32_t head = inRam(model, 4u) ? raw32(model) : 0u, data = inRam(head, 40u) ? raw32(head + 32u) : 0u;
        if (!inRam(data, 0x180u))
            return false;
        const char *names = reinterpret_cast<const char *>(g_ram + ((data + 0x80u) & 0x1FFFFFFu));
        static const char word[] = "mantle";
        for (uint32_t i = 0; i + 6u <= 0x100u; ++i)
            if (std::memcmp(names + i, word, 6) == 0)
                return true;
        return false;
    }
    // ---- nothing vanishes close up (NEAR_SHOW) ----
    // A model may carry a distance (its distance table + 48) nearer than which the game does not draw it at all, while
    // the word at 0x0118BFD4 is not 0: a rule for a camera that must not stand inside things. In first person the
    // camera is his eyes, and he does stand there: a player's clip of 2026-12-21 shows the second colossus's whole
    // head and tail blinking out at the weak spots. So in first person that word reads 0 while the question is asked.
    constexpr uint32_t kNearRule = 0x0118BFD4u;
    struct NearShow
    {
        uint32_t word = 0;
        explicit NearShow(uint32_t model)
        {
            if (!g_body.first || !inRam(model, 0x260u))
                return;
            const uint32_t head = raw32(model), data = inRam(head, 40u) ? raw32(head + 32u) : 0u, table = inRam(data, 0x180u) ? raw32(data + 8u) : 0u;
            const uint32_t now = raw32(kNearRule);
            if (!now || !inRam(table, 56u) || !(real(table + 48u) > 0.0))
                return;
            static std::map<uint32_t, uint32_t> seen;
            if (seen.size() < 80u && seen.emplace(data, 1u).second)
            {
                char name[25] = {};
                for (int i = 0; i < 24; ++i)
                {
                    const char c = static_cast<char>(g_ram[(data + 0x80u + i) & 0x1FFFFFFu]);
                    name[i] = c >= 32 && c < 127 ? c : '.';
                }
                static const bool raw = std::getenv("SOTC_VR_TEST_NEAR") != nullptr; // (tests: the block and the table as they are)
                for (uint32_t i = 0; raw && i < 64u; i += 4u)
                    std::fprintf(stderr, "%s%08x %08x%s", i ? " " : "[near-raw] ", raw32(data + i), raw32(table + i), i == 60u ? "\n" : "");
                std::fprintf(stderr, "[vr-near-show] game frame %llu: model %08x (%s, ball %.1f) is one the game hides nearer than %.2f\n",
                             static_cast<unsigned long long>(g_body.frames), model, name, real(data + 44u), real(table + 48u));
            }
            if (!native_vr::settings().nearShow)
                return;
            word = now;
            const uint32_t off = 0u;
            std::memcpy(g_ram + (kNearRule & 0x1FFFFFCu), &off, 4);
        }
        ~NearShow()
        {
            if (word)
                std::memcpy(g_ram + (kNearRule & 0x1FFFFFCu), &word, 4);
        }
    };
    bool namesNow(const char *from) // (tests: SOTC_VR_TEST_NAMES: that game frame, and every 30th after it, 16 times)
    {
        const uint64_t n = static_cast<uint64_t>(std::atoll(from)), f = g_body.frames;
        return f >= n && f <= n + 450u && (f - n) % 30u == 0u;
    }
    template <int N>
    void clipAsk(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        g_ram = rdram;
        Keep &k = g_keep[N];
        ++k.asked;
        const uint32_t model = GPR_U32(ctx, 4), matrix = GPR_U32(ctx, 5);
        const NearShow nearShow(model); // (NEAR_SHOW: put back when this call ends)
        if (!g_body.first || !inRam(model, 0x260u) || !inRam(matrix, 64u))
            return g_clipOriginal[N](rdram, ctx, runtime);
        const uint32_t object = raw32(kPlayerPointer);
        if (!inRam(object, 0xA00u))
            return g_clipOriginal[N](rdram, ctx, runtime);
        const V3 at{real(matrix + 48u), real(matrix + 52u), real(matrix + 56u)}, hips{real(object + kPlayerPos), real(object + kPlayerPos + 4u), real(object + kPlayerPos + 8u)};
        // (tests, SOTC_VR_TEST_NAMES=<frame>: every thing and body asked about on that game frame, with its data's names)
        if (static const char *names = std::getenv("SOTC_VR_TEST_NAMES"); names && namesNow(names))
        {
            const uint32_t head = raw32(model), data = inRam(head, 40u) ? raw32(head + 32u) : 0u;
            char text[65] = {};
            for (int i = 0; i < 64 && inRam(data, 0x180u); ++i)
            {
                const char ch = static_cast<char>(g_ram[(data + 0x80u + i) & 0x1FFFFFFu]);
                text[i] = ch >= 32 && ch < 127 ? ch : '.';
            }
            std::fprintf(stderr, "[vr-names] %llu %s %08x %.2f from his hips, ball %.2f: %s\n", static_cast<unsigned long long>(g_body.frames), N ? "thing" : "body", model, length(at - hips), inRam(data, 0x180u) ? real(data + 44u) : 0.0, text);
        }
        // (tests, SOTC_VR_TEST_HIDE_NAME=<text>: things with that in their data's names are left out of the picture)
        if (static const char *hide = std::getenv("SOTC_VR_TEST_HIDE_NAME"); hide)
        {
            const uint32_t head = raw32(model), data = inRam(head, 40u) ? raw32(head + 32u) : 0u;
            const size_t n = std::strlen(hide);
            for (uint32_t i = 0; inRam(data, 0x180u) && i + n <= 0x60u; ++i)
                if (std::memcmp(g_ram + ((data + 0x80u + i) & 0x1FFFFFFu), hide, n) == 0)
                {
                    ctx->f[0] = -2.0f;
                    ctx->pc = GPR_U32(ctx, 31);
                    return;
                }
        }
        if (N == 1)
            if (const int piece = bowPiece(model))
            {
                const Player pl = player();
                // (tests, SOTC_VR_TEST_FLIGHT=1: where an arrow let go of flies, against the mark it was aimed by)
                static const bool flight = std::getenv("SOTC_VR_TEST_FLIGHT") != nullptr;
                if (flight && piece == 1 && !g_bow.drawing && g_shot.have && g_body.frames - g_bow.releasedAt < 90u && length(at - hips) > 1.2)
                {
                    const V3 d = at - g_shot.rest;
                    std::fprintf(stderr, "[vr-flight] game frame %llu: arrow %08x at %.2f %.2f %.2f, %.2f out, %.3f off the line it was let go on; %.2f from the mark\n", static_cast<unsigned long long>(g_body.frames), model,
                                 at.x, at.y, at.z, length(d), length(d - g_shot.way * dot(d, g_shot.way)), length(at - g_marker.at));
                }
                if (pl.ok && finite(at))
                    layPiece(piece, model, matrix, pl);
            }
        // KEEP_BIG: a colossus he is on, or on the ground by (within four of its balls), is never left out for the view alone. The game asks one ball round the whole
        // body, made for its resting shape and for a camera that hangs far back; from a head or a tail held out past
        // the ball, looking away from the body, that could leave all of it out, what is under his hands too [guess: a
        // player's clip of the second colossus; never seen on the first: run ball]. Counted and logged, so a log shows it.
        // On the ground too since 2026-12-25: the thirteenth bends far out of its ball (90.9 round its resting shape), and
        // a player's clip shows all of it blink out for half a second before his eyes as it dives, and back at a small turn
        // of the head. On it, his log has it left out 8845 times of 42141, each drawn after all by this.
        // SOTC_VR_TEST_BIG_OLD=1: only while he is on it, as before.
        if (N == 0 && native_vr::settings().keepBig && finite(at) && finite(hips))
        {
            const uint32_t head = raw32(model), data = inRam(head, 40u) ? raw32(head + 32u) : 0u;
            const uint32_t mode = raw32(object + 0x7E0u);
            const double ball = inRam(data, 0x180u) ? real(data + 44u) : 0.0;
            static const bool onlyOn = std::getenv("SOTC_VR_TEST_BIG_OLD") != nullptr;
            const bool onIt = onColossus(g_body.frames) || holdMode(mode);
            static const double test = std::getenv("SOTC_VR_TEST_BIG") ? std::atof(std::getenv("SOTC_VR_TEST_BIG")) : 0.0; // (tests: the ball made this many times smaller)
            if (ball > 4.0 && ball < 200.0 && length(at - hips) < 4.0 * ball && (raw32(data + 24u) & 0x01000001u) == 1u && (!onlyOn || onIt || test > 0.0))
            {
                static uint64_t asked = 0, out = 0, kept = 0;
                ++asked;
                const R5900Context before = *ctx;
                const uint32_t size = raw32(data + 44u), mid = raw32(data + 36u);
                static const bool off60 = std::getenv("SOTC_VR_TEST_BIG_OFF") != nullptr;
                if (test > 0.0)
                {
                    // (and its middle 60 units over him, SOTC_VR_TEST_BIG_OFF: as with a body bent far out of its ball)
                    const float small = static_cast<float>(ball / test), high = real(data + 36u) + (off60 ? 60.0f : 0.0f);
                    std::memcpy(g_ram + ((data + 44u) & 0x1FFFFFCu), &small, 4);
                    std::memcpy(g_ram + ((data + 36u) & 0x1FFFFFCu), &high, 4);
                }
                { const bool was = cutWas(runtime); g_clipOriginal[N](rdram, ctx, runtime); cutNote(runtime, 3, was); }
                if (test > 0.0)
                    std::memcpy(g_ram + ((data + 44u) & 0x1FFFFFCu), &size, 4), std::memcpy(g_ram + ((data + 36u) & 0x1FFFFFCu), &mid, 4);
                if (ctx->f[0] == -2.0f && (!onlyOn || onIt))
                {
                    const R5900Context after = *ctx;
                    const uint32_t word = raw32(data + 24u), off = word & ~1u;
                    std::memcpy(g_ram + ((data + 24u) & 0x1FFFFFCu), &off, 4);
                    *ctx = before;
                    { const bool was = cutWas(runtime); g_clipOriginal[N](rdram, ctx, runtime); cutNote(runtime, 3, was); }
                    std::memcpy(g_ram + ((data + 24u) & 0x1FFFFFCu), &word, 4);
                    ++out, kept += ctx->f[0] != -2.0f ? 1u : 0u;
                    if (ctx->f[0] == -2.0f)
                        *ctx = after;
                    static uint64_t toldAt = 0, told = 0;
                    if ((toldAt == 0 || g_body.frames - toldAt >= 120u) && ++told <= 200u)
                        toldAt = g_body.frames, std::fprintf(stderr, "[vr-keep] game frame %llu: the colossus he is %s (model %08x, ball %.1f, he is %.1f from its root) was left out by the game for the view alone: %s (%llu of %llu times so far, %llu drawn after all)\n",
                                                             static_cast<unsigned long long>(g_body.frames), onIt ? "on" : "by", model, ball, length(at - hips), ctx->f[0] != -2.0f ? "drawn after all" : "still left out",
                                                             static_cast<unsigned long long>(out), static_cast<unsigned long long>(asked), static_cast<unsigned long long>(kept));
                }
                return;
            }
        }
        // (tests: the big bodies: how far he is from the middle of their ball, against its size, and the game's answer)
        static const bool ballTrace = std::getenv("SOTC_VR_TEST_BALL") != nullptr;
        if (ballTrace && N == 0 && finite(at) && finite(hips))
        {
            const uint32_t head = raw32(model), data = inRam(head, 40u) ? raw32(head + 32u) : 0u;
            if (inRam(data, 0x180u) && real(data + 44u) > 4.0)
            {
                V3 c = at;
                for (int i = 0; i < 3; ++i)
                {
                    const double q = real(data + 32u + 4u * i);
                    c = c + V3{real(matrix + 16u * i), real(matrix + 16u * i + 4u), real(matrix + 16u * i + 8u)} * q;
                }
                const uint32_t tab = raw32(data + 8u);
                g_clipOriginal[N](rdram, ctx, runtime);
                char name[17] = {};
                for (int i = 0; i < 16; ++i)
                {
                    const char ch = static_cast<char>(g_ram[(data + 0x80u + i) & 0x1FFFFFFu]);
                    name[i] = ch >= 32 && ch < 127 ? ch : '.';
                }
                static uint64_t n = 0;
                for (uint32_t i = 0; n == 0 && i < 64u && inRam(tab, 64u); i += 4u)
                    std::fprintf(stderr, "%s%08x%s", i ? " " : "[near-raw] big ", raw32(tab + i), i == 60u ? "\n" : "");
                if (++n < 40000u)
                    std::fprintf(stderr, "[vr-ball] %llu %08x %s ball %.2f x %.2f x %.2f him %.2f from it, root %.2f, flags %08x: %.1f\n", static_cast<unsigned long long>(g_body.frames), model, name, real(data + 44u),
                                 real(model + 592u), inRam(tab, 64u) ? real(tab + 52u) : 1.2, length(c - hips), length(at - hips), raw32(data + 24u), ctx->f[0]);
                return;
            }
        }
        if (!finite(at) || !finite(hips) || length(at - hips) > 3.0)
            return g_clipOriginal[N](rdram, ctx, runtime);
        ++k.nearby;
        ProfScope prof(2);
        if (const Player pl = player(); pl.ok)
        {
            // What of him is left out of the picture in first person, by the game's own "not drawn" answer:
            // - his face and hair (a body model of its own, carried by his head joint) whenever his head is hidden:
            //   its skin was already drawn into a point (hideHead), but its hair was not - it is no skin - and hung
            //   in the view: "remove the hair still on the head", the session of 2026-12-19;
            // - with only his arms shown (BODY_SHOW): the other models carried by his skeleton (his cloak, and a
            //   piece of his trunk), and the things at his hips and back that no hand holds (the arrows, the quiver,
            //   a sheathed sword). His own model stays: its trunk and legs are drawn into points (hideHead).
            if (static const bool on = std::getenv("SOTC_VR_TEST_BOWARM") != nullptr; on && g_body.frames % 30u == 0u)
                if (V3 aim; bowLine(aim) && model != pl.instance)
                {
                    const Mat W = loadMat(pl.matrices + 24u * 0x40u), M = loadMat(matrix), L = loadMat(pl.matrices + 16u * 0x40u);
                    const V3 ux = unit(W.x), uy = unit(W.y), uz = unit(W.z), d = at - W.t, e = at - L.t;
                    // (the thing's line carried by the right hand, as it would run with the hands where the game had posed them: how it passes the left wrist)
                    if (length(d) < 0.9)
                    {
                        const auto rel = [](const Mat &U, V3 v) { return V3{dot(v, unit(U.x)), dot(v, unit(U.y)), dot(v, unit(U.z))}; };
                        const auto out = [](const Mat &U, V3 v) { return unit(U.x) * v.x + unit(U.y) * v.y + unit(U.z) * v.z; };
                        const Mat &GR = g_gameHand[1], &GL = g_gameHand[0];
                        const V3 o = rel(GL, GR.t + out(GR, rel(W, d)) - GL.t), w = rel(GL, out(GR, rel(W, unit(M.z)))), oNow = rel(L, at - L.t), wNow = rel(L, unit(M.z));
                        const V3 c{0, 0, -0.06}, near = o + w * dot(c - o, w), nearNow = oNow + wNow * dot(c - oNow, wNow);
                        std::fprintf(stderr, "[vr-near]   model %08x: in the LEFT wrist's frame by the game's pose: way %.2f %.2f %.2f, nearest the bow's place (%.3f %.3f %.3f) at %.3f %.3f %.3f; as posed now way %.2f %.2f %.2f, at %.3f %.3f %.3f; "
                                             "the game's hands %.3f apart, its left wrist from its right one, in the right one's frame %.3f %.3f %.3f\n",
                                     model, w.x, w.y, w.z, c.x, c.y, c.z, near.x, near.y, near.z, wNow.x, wNow.y, wNow.z, nearNow.x, nearNow.y, nearNow.z, length(GL.t - GR.t), rel(GR, GL.t - GR.t).x,
                                     rel(GR, GL.t - GR.t).y, rel(GR, GL.t - GR.t).z);
                    }
                    if (length(d) < 0.9)
                    {
                        const uint32_t hd = inRam(model, 4u) ? raw32(model) : 0u, dt = inRam(hd, 40u) ? raw32(hd + 32u) : 0u;
                        char names[97] = {};
                        for (int i = 0; i < 96 && inRam(dt, 0x180u); ++i)
                        {
                            const char ch = static_cast<char>(g_ram[(dt + 0x80u + i) & 0x1FFFFFFu]);
                            names[i] = ch >= 32 && ch < 127 ? ch : '.';
                        }
                        std::fprintf(stderr, "[vr-near]   model %08x data %08x ball %.3f at %.3f %.3f %.3f names %s\n", model, dt, inRam(dt, 0x180u) ? real(dt + 44u) : 0.0, inRam(dt, 0x180u) ? real(dt + 32u) : 0.0,
                                     inRam(dt, 0x180u) ? real(dt + 36u) : 0.0, inRam(dt, 0x180u) ? real(dt + 40u) : 0.0, names);
                    }
                    if (length(d) < 0.9)
                        std::fprintf(stderr, "[vr-near] game frame %llu %s model %08x matrix %08x: in the right wrist's frame at %.3f %.3f %.3f, its x %.2f %.2f %.2f y %.2f %.2f %.2f z %.2f %.2f %.2f; against the "
                                             "line %.2f %.2f %.2f; %.3f from the left wrist\n",
                                     static_cast<unsigned long long>(g_body.frames), N == 0 ? "body" : "thing", model, matrix, dot(d, ux), dot(d, uy), dot(d, uz), dot(M.x, ux), dot(M.x, uy), dot(M.x, uz),
                                     dot(M.y, ux), dot(M.y, uy), dot(M.y, uz), dot(M.z, ux), dot(M.z, uy), dot(M.z, uz), dot(M.x, aim), dot(M.y, aim), dot(M.z, aim), length(e));
                }
            static uint32_t hisMatrix = 0;
            static uint64_t hidden[3] = {0, 0, 0}, told = 0;
            if (model == pl.instance)
                hisMatrix = matrix;
            const int show = native_vr::settings().bodyShow;
            const bool armsOnly = show >= 2 || (show == 1 && (g_holdsFor > 0.0 || g_rideSwing));
            // (with his body drawn under the view, CLIMB_BODY: the things on his back and hips - the sheathed sword, the
            // quiver - are placed by the game where his body really is, and would hang in the air there. They are left
            // out for as long. His cloak is skinned to his own bones and goes with him.)
            const bool away = armsOnly || (native_vr::settings().climbBody && native_vr::settings().climbPhysical && (g_tie.have || length(attachDrawn()) > 0.03));
            int why = -1;
            if (N == 0 && model != pl.instance)
            {
                if (native_vr::settings().hideHead && length(at - pl.head) < 0.03)
                    why = 0;
                else if (armsOnly && hisMatrix != 0u && matrix == hisMatrix && mantleModel(model))
                    why = 1;
            }
            else if (N == 1 && away)
            {
                // (held or worn: a thing a hand holds sits on that hand's bones, within centimetres; one worn sits on
                // his trunk. "30 cm from a wrist" was not the test: holding on, his body swings to the hands and the
                // sheathed sword, the quiver and its arrows then showed, white bars across the view: run we.)
                double hand = 1e9, trunk = length(at - hips);
                for (uint32_t k : {16u, 17u, 18u, 19u, 20u, 24u, 25u, 26u, 27u, 28u})
                    hand = std::min(hand, length(at - bonePos(pl.matrices, k)));
                for (uint32_t k : {0u, 9u, 10u, 11u})
                    trunk = std::min(trunk, length(at - bonePos(pl.matrices, k)));
                if (trunk < 0.8 && hand > 0.12 && trunk < hand)
                    why = 2;
                // (with no body in the picture at all, the quiver's arrows too when a hand is by the hip)
                if (show >= 2 && trunk < 0.8 && hand > 0.16 && bowPiece(model) == 1 && !(model == g_pieces.arrow && g_body.frames - g_pieces.arrowAt <= 2u))
                    why = 2;
            }
            if (static const char *all = std::getenv("SOTC_VR_TEST_HIDE_ALL"); all && model != pl.instance && length(at - hips) < std::atof(all))
                why = 2; // (tests: everything this near him but his own model is left out)
            if (static const bool self = std::getenv("SOTC_VR_TEST_HIDE_SELF") != nullptr; self && model == pl.instance)
                why = 2; // (tests: his own model is left out too)
            if (why >= 0)
            {
                ++hidden[why], ++g_attach.out[why];
                if (++told % 20000u == 1u)
                    std::fprintf(stderr, "[vr-body] left out of the picture so far: his face and hair %llu times, his cloak and trunk pieces %llu, things at his hips %llu (body shown: %s)\n",
                                 static_cast<unsigned long long>(hidden[0]), static_cast<unsigned long long>(hidden[1]), static_cast<unsigned long long>(hidden[2]),
                                 show == 0 ? "whole" : show == 1 ? "arms only while he holds on" : show == 2 ? "arms only" : "hands only");
                ctx->f[0] = -2.0f;
                ctx->pc = GPR_U32(ctx, 31);
                return;
            }
        }
        {
            // SOTC_VR_TEST_MODELS=1: the models the game asks about near him, once each (which are his hair and cloak?)
            // SOTC_VR_TEST_HIDE_MODEL=<n>[,<n>...]: the n-th of that list (as logged) is left out of the picture
            static const bool list = std::getenv("SOTC_VR_TEST_MODELS") != nullptr;
            static uint32_t seen[64];
            static int count = 0;
            if (list || std::getenv("SOTC_VR_TEST_HIDE_MODEL"))
            {
                int at_ = -1;
                for (int i = 0; i < count; ++i)
                    if (seen[i] == model)
                        at_ = i;
                if (at_ < 0 && count < 64)
                {
                    at_ = count, seen[count++] = model;
                    const Player pl = player();
                    const uint32_t head = raw32(model), data = inRam(head, 40u) ? raw32(head + 32u) : 0u;
                    std::fprintf(stderr, "[vr-models] %d: a %s, model %08x (head %08x, data %08x, word %08x), %.2f from his hips, %.2f from his head joint, matrix %08x%s; his instance %08x\n", at_,
                                 N == 0 ? "body" : "thing", model, head, data, inRam(data, 32u) ? raw32(data + 24u) : 0u, length(at - hips), pl.ok ? length(at - pl.head) : -1.0, matrix,
                                 pl.ok && matrix >= pl.matrices && matrix < pl.matrices + kBones * 0x40u ? " (one of his bones)" : "", pl.ok ? pl.instance : 0u);
                    if (N == 0 && std::getenv("SOTC_VR_TEST_MODEL_WORDS"))
                    {
                        for (const uint32_t base : {model, head, data})
                        {
                            std::fprintf(stderr, "[vr-models]   words at %08x:", base);
                            for (uint32_t w = 0; w < 48u && inRam(base, 200u); ++w)
                                std::fprintf(stderr, " %08x", raw32(base + w * 4u));
                            std::fprintf(stderr, "\n");
                        }
                    }
                }
                if (const char *h = std::getenv("SOTC_VR_TEST_HIDE_MODEL"))
                    for (const char *q = h; *q;)
                    {
                        char *end = nullptr;
                        const long n = std::strtol(q, &end, 10);
                        if (end == q)
                            break;
                        if (n == at_)
                        {
                            ctx->f[0] = -2.0f;
                            ctx->pc = GPR_U32(ctx, 31);
                            return;
                        }
                        q = *end == ',' ? end + 1 : end;
                    }
            }
        }
        if (!native_vr::settings().keepBody)
            return g_clipOriginal[N](rdram, ctx, runtime);
        const R5900Context before = *ctx;
        { const bool was = cutWas(runtime); g_clipOriginal[N](rdram, ctx, runtime); cutNote(runtime, 3, was); }
        if (ctx->f[0] != -2.0f)
            return;
        const uint32_t head = raw32(model), data = inRam(head, 40u) ? raw32(head + 32u) : 0u;
        // (bit 24 of the same word: the model is hidden by the game itself, as his head is not: left alone)
        if (!inRam(data, 32u) || (raw32(data + 24u) & 0x01000000u) != 0u || (raw32(data + 24u) & 1u) == 0u)
            return;
        ++k.leftOut;
        const R5900Context after = *ctx;
        const uint32_t word = raw32(data + 24u), off = word & ~1u;
        std::memcpy(g_ram + (data + 24u & 0x1FFFFFCu), &off, 4);
        *ctx = before;
        { const bool was = cutWas(runtime); g_clipOriginal[N](rdram, ctx, runtime); cutNote(runtime, 3, was); }
        std::memcpy(g_ram + (data + 24u & 0x1FFFFFCu), &word, 4);
        if (ctx->f[0] != -2.0f)
            ++k.kept;
        else
            ++k.still, *ctx = after;
        if (k.told < 12u && ++k.told)
            std::fprintf(stderr, "[vr-keep] game frame %llu: a %s %.2f from his hips (model %08x) was left out by the game for the view alone; asked again without the view test: %s\n",
                         static_cast<unsigned long long>(g_body.frames), N == 0 ? "body" : "thing", length(at - hips), model, ctx->f[0] != -2.0f ? "drawn" : "still left out");
    }
    // ---- what is before the eyes is not behind the camera (CULL_DEPTH) ----
    // The mod turns the game's clip matrices to the head, but not its view matrix (his body hangs on that one). The
    // question above also leaves a ball's depth along that view with the model (+0x230 its far side, +0x234 its middle,
    // +0x238 its near side), and picks the level of detail by it: a thing behind the game's own camera had a depth below
    // 0 and was not shown, a thing far from it could be past its last level (-1), however near to the head it was. On
    // foot CAM_FOLLOW turned the camera after the head in a second or two; on the horse and while he holds on nothing
    // did, and the walls of the shrine's hall were missing (a player's report, 2026-12-24; runs cp-*, cq-m). So such a
    // thing is asked about once more with the head's view and place. Nothing that was shown is taken away by it, and
    // what is about him (his body, his weapons) keeps the game's answer.
    struct FromHead
    {
        uint64_t asked = 0, again = 0, shown = 0, told = 0;
    } g_fromHead;
    void fromHead(int n, uint32_t model, uint32_t matrix, const R5900Context &before, uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        if (!g_body.first || !native_vr::settings().cullDepth || !inRam(model, 0x260u) || !inRam(matrix, 64u) || ctx->f[0] == -2.0f)
            return;
        FromHead &k = g_fromHead;
        ++k.asked;
        // (the display walk shows a thing whose level is 0 or more and whose far side has a depth above 0, and no other)
        if (ctx->f[0] >= 0.0f && real(model + 0x230u) > 0.0)
            return;
        static const bool each = std::getenv("SOTC_VR_TEST_DEPTH") != nullptr;
        const uint32_t object = raw32(kPlayerPointer);
        if (!inRam(object, 0xA00u))
            return;
        const V3 at{real(matrix + 48u), real(matrix + 52u), real(matrix + 56u)}, hips{real(object + kPlayerPos), real(object + kPlayerPos + 4u), real(object + kPlayerPos + 8u)};
        const uint32_t head = raw32(model), data = inRam(head, 40u) ? raw32(head + 32u) : 0u;
        if (!finite(at) || !finite(hips) || (length(at - hips) < 3.0 && !(inRam(data, 0x180u) && real(data + 44u) > 3.0)))
            return;
        uint32_t camera = 0;
        float view[16], eye[4], ownView[16], ownEye[4], depths[4];
        if (!sotcVrHeadView(camera, view, eye) || !inRam(camera, 0x6A0u))
            return;
        uint8_t *const c = g_ram + (camera & 0x1FFFFFCu), *const d = g_ram + ((model + 0x230u) & 0x1FFFFFCu);
        std::memcpy(ownView, c + 0x1A0u, 64), std::memcpy(ownEye, c + 0x140u, 16), std::memcpy(depths, d, 16);
        std::memcpy(c + 0x1A0u, view, 64), std::memcpy(c + 0x140u, eye, 12);
        const R5900Context after = *ctx;
        *ctx = before;
        {
            const NearShow nearShow(model);
            g_clipOriginal[n](rdram, ctx, runtime);
        }
        std::memcpy(c + 0x1A0u, ownView, 64), std::memcpy(c + 0x140u, ownEye, 16);
        ++k.again;
        if (each && g_body.frames % 30u == 0u) // (tests, SOTC_VR_TEST_DEPTH=1)
            std::fprintf(stderr, "[vr-depth] game frame %llu: %s %08x (%.24s, ball %.1f, %.1f from his hips): %.1f, depths %.1f %.1f %.1f; from the head %.1f, depths %.1f %.1f %.1f\n", static_cast<unsigned long long>(g_body.frames),
                         n ? "thing" : "body", model, inRam(data, 0x180u) ? reinterpret_cast<const char *>(g_ram + ((data + 0x80u) & 0x1FFFFFFu)) : "", inRam(data, 0x180u) ? real(data + 44u) : 0.0, length(at - hips), after.f[0],
                         depths[0], depths[1], depths[2], ctx->f[0], real(model + 0x230u), real(model + 0x234u), real(model + 0x238u));
        if (ctx->pc != after.pc || ctx->f[0] < 0.0f)
        {
            // (one kept in the picture although outside the view, KEEP_BIG: its place before the eyes all the same)
            const bool kept = ctx->pc == after.pc && after.f[0] >= 0.0f && real(model + 0x230u) > 0.0;
            *ctx = after;
            if (!kept)
                std::memcpy(d, depths, 16);
            return;
        }
        ++k.shown;
        if (g_body.frames - k.told >= 1800u || k.told == 0u)
            k.told = g_body.frames, std::fprintf(stderr, "[vr-from-head] game frame %llu: %llu things asked about, %llu behind the game's camera or too far from it asked again from the head, %llu of them shown\n",
                                                 static_cast<unsigned long long>(g_body.frames), static_cast<unsigned long long>(k.asked), static_cast<unsigned long long>(k.again), static_cast<unsigned long long>(k.shown));
    }
    template <int N>
    void clipHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t model = GPR_U32(ctx, 4), matrix = GPR_U32(ctx, 5);
        const R5900Context before = *ctx;
        clipAsk<N>(rdram, ctx, runtime);
        fromHead(N, model, matrix, before, rdram, ctx, runtime);
        static const char *names = std::getenv("SOTC_VR_TEST_NAMES"); // (tests: with [vr-names], the answer; -2 is "not drawn")
        if (names && namesNow(names))
            std::fprintf(stderr, "[vr-answer] %llu %08x %.3f lod %u dist %.1f %.1f %.1f fade %.2f %.2f flags %08x %08x table %08x %08x %08x\n", static_cast<unsigned long long>(g_body.frames), model, ctx->f[0],
                         (raw32(model + 0x254u) >> 8) & 7u, real(model + 0x230u), real(model + 0x234u), real(model + 0x238u), real(model + 0x244u), real(model + 0x248u), raw32(model + 0x260u), raw32(raw32(raw32(model) + 32u) + 24u), raw32(raw32(raw32(model) + 32u) + 8u), raw32(raw32(raw32(model) + 32u) + 48u), raw32(raw32(raw32(model) + 32u) + 52u));
    }
    void keepReport()
    {
        static uint64_t last[2][2] = {};
        for (int n = 0; n < 2; ++n)
        {
            const Keep &k = g_keep[n];
            if (k.leftOut != last[n][0] || k.still != last[n][1])
                std::fprintf(stderr, "[vr-keep] so far, %s: asked %llu times, %llu near him; of those the game left %llu out for the view alone, %llu were drawn after all, %llu not\n",
                             n == 0 ? "bodies" : "things", static_cast<unsigned long long>(k.asked), static_cast<unsigned long long>(k.nearby), static_cast<unsigned long long>(k.leftOut),
                             static_cast<unsigned long long>(k.kept), static_cast<unsigned long long>(k.still));
            last[n][0] = k.leftOut, last[n][1] = k.still;
        }
    }

    void poseHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        g_ram = rdram;
        const uint32_t first = GPR_U32(ctx, 4), matrices = GPR_U32(ctx, 5), quats = GPR_U32(ctx, 6), skeleton = GPR_U32(ctx, 7), locals = GPR_U32(ctx, 8);
        const bool trace = g_probe && inRam(raw32(kPlayerPointer), 0x800u) && matrices == raw32(raw32(kPlayerPointer) + kPlayerMatrices) &&
                           ps2_stats::vblanks.load(std::memory_order_relaxed) >= 7460u && ps2_stats::vblanks.load(std::memory_order_relaxed) < 7464u;
        uint8_t before[29 * 64];
        if (trace)
            std::memcpy(before, g_ram + (matrices & 0x1FFFFFCu), sizeof before);
        static const bool chestTrace = std::getenv("SOTC_VR_TEST_CHEST") != nullptr;
        const bool his = inRam(raw32(kPlayerPointer), 0x800u) && matrices == raw32(raw32(kPlayerPointer) + kPlayerMatrices);
        const auto chestNow = [&]()
        {
            const V3 sh = level(bonePos(matrices, 22u) - bonePos(matrices, 14u)), hp = level(bonePos(matrices, 5u) - bonePos(matrices, 1u));
            const V3 head = turnLeft(g_body.fwd, headYaw());
            return std::pair<double, double>{length(sh) > 0.5 ? leftOf(head, turnLeft(sh, kPi * 0.5)) * 180.0 / kPi : 999.0, length(hp) > 0.5 ? leftOf(head, turnLeft(hp, kPi * 0.5)) * 180.0 / kPi : 999.0};
        };
        static int chestLines = 0;
        const bool ct = chestTrace && his && g_body.first && g_body.frames % 120u < 2u && chestLines < 80;
        const std::pair<double, double> c0 = ct ? chestNow() : std::pair<double, double>{0, 0};
        { const bool was = cutWas(runtime); g_poseOriginal(rdram, ctx, runtime); cutNote(runtime, 0, was); }
        if (ct && ++chestLines)
            std::fprintf(stderr, "[vr-chest] game frame %llu pose call first %u: shoulders %.1f -> %.1f, hips %.1f -> %.1f deg left of the head (before -> after the game's call); root turn given %.1f, "
                                 "untwist %.1f\n",
                         static_cast<unsigned long long>(g_body.frames), first, c0.first, chestNow().first, c0.second, chestNow().second, g_body.bodyDelta * 180.0 / kPi, g_body.untwistUsed * 180.0 / kPi);
        if (trace)
        {
            std::fprintf(stderr, "[vr-pose] vblank %llu game frame %llu: pose call first %u from %08x; bones it changed:",
                         static_cast<unsigned long long>(ps2_stats::vblanks.load(std::memory_order_relaxed)), static_cast<unsigned long long>(g_body.frames), first,
                         GPR_U32(ctx, 31));
            for (uint32_t b = 0; b < kBones; ++b)
                if (std::memcmp(before + b * 64u, g_ram + ((matrices + b * 64u) & 0x1FFFFFCu), 64) != 0)
                    std::fprintf(stderr, " %u", b);
            std::fprintf(stderr, "\n");
        }
        if (matrices == raw32(raw32(kPlayerPointer) + kPlayerMatrices))
            g_poseQuats = quats, g_poseLocals = locals;
        // (only with a turn worked out for this frame's pose, in first person: not left over from an earlier frame)
        if (first == 9u && his && g_body.first && g_body.frames - g_body.upperFrame <= 1u && std::fabs(g_body.upperTurn) > 1e-3 && inRam(matrices, kBones * 0x40u))
        {
            // His upper body turns with the head too. The turn given to his pose in motionHook reaches only his legs:
            // the game makes the upper body (this call, from the waist's bone 9 on) facing its own way whatever the
            // root's turn is (measured: with the root turned -25.5 degrees his hips went with it and his shoulders
            // stayed where they were, run ch-1). That is what the player saw in their first session: "my legs follow
            // the head but the body does not". So what the call has just made is turned here, about the upright line
            // through the waist: by the head's turn, less the part BODY_SQUARE took out of the legs alone. (Each call
            // makes these bones afresh: measured, the turn does not add up from call to call.)
            const double a = g_body.upperTurn;
            const V3 pivot = bonePos(matrices, 9u);
            const auto spin = [&](V3 v)
            {
                const V3 h = v - kUp * dot(v, kUp);
                return kUp * dot(v, kUp) + h * std::cos(a) - cross(h, kUp) * (g_body.hand * std::sin(a));
            };
            for (uint32_t bone = 9u; bone < kBones; ++bone)
            {
                const Mat m = loadMat(matrices + bone * 0x40u);
                storeMat(matrices + bone * 0x40u, Mat{spin(m.x), spin(m.y), spin(m.z), pivot + spin(m.t - pivot)});
                if (g_quatLayout > 0 && inRam(quats, kBones * 16u))
                {
                    const Quat q = quatOf(loadMat(matrices + bone * 0x40u));
                    const float f[4] = {static_cast<float>(-q.x), static_cast<float>(-q.y), static_cast<float>(-q.z), static_cast<float>(q.w)};
                    std::memcpy(g_ram + ((quats + bone * 16u) & 0x1FFFFFCu), f, 16);
                }
            }
            ++g_body.untwisted;
        }
        if (first == 9u && his && g_body.first)
            if (const Player pl = player(); pl.ok)
                attachStep(pl); // (his body under the view, CLIMB_BODY: from the pose as the game has just made it)
        if (first == 9u && (g_arm[0].weight > 0.0 || g_arm[1].weight > 0.0))
        {
            // (the holds' places of this moment are asked of the game's own routine: it needs the game's context)
            R5900Context *const keptCtx = g_guestCtx;
            PS2Runtime *const keptRt = g_guestRt;
            g_guestCtx = ctx, g_guestRt = runtime;
            armsToHands(matrices, quats); // (each time the game makes the pose again in a frame)
            g_guestCtx = keptCtx, g_guestRt = keptRt;
        }
        if (ct)
            std::fprintf(stderr, "[vr-chest]   after the mod's own changes: shoulders %.1f, hips %.1f\n", chestNow().first, chestNow().second);
        if (g_probe)
            probePose(skeleton, matrices, locals);
    }

    // The port puts its own native pose routine in place after our apply() has run, so ours goes in later: at the
    // first game frame.
    bool g_late = false;
    void frameInitHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        g_ram = rdram;
        {
            // (test: SOTC_VR_TEST_MCSAVE=<vblank> starts the game's own memory card save there, as a shrine's script does)
            static const char *mc = std::getenv("SOTC_VR_TEST_MCSAVE");
            static bool done = false;
            if (mc && !done && ps2_stats::vblanks.load(std::memory_order_relaxed) >= static_cast<uint64_t>(std::atoll(mc)) && runtime->hasFunction(0x013A4048u))
            {
                done = true;
                R5900Context own = *ctx;
                SET_GPR_U32(&own, 4, 0u);
                std::fprintf(stderr, "[vr-pad] test: the game's memory card save started (game frame %llu)\n", static_cast<unsigned long long>(g_body.frames));
                guestCall(rdram, own, runtime, 0x013A4048u);
            }
        }
        if (!g_late)
        {
            g_late = true;
            if (runtime->hasFunction(kSkeletonPose))
            {
                g_poseOriginal = runtime->lookupFunction(kSkeletonPose);
                runtime->registerFunction(kSkeletonPose, poseHook);
                std::fprintf(stderr, "[vr-body] skeleton pose hook in at 0x%08x%s\n", kSkeletonPose, g_probe ? " (probe on)" : "");
            }
            else
                std::fprintf(stderr, "[vr-body] MISSING the skeleton pose routine at 0x%08x\n", kSkeletonPose);
            if (runtime->hasFunction(kWeaponGeometry))
            {
                g_weaponOriginal = runtime->lookupFunction(kWeaponGeometry);
                runtime->registerFunction(kWeaponGeometry, weaponHook);
            }
            else
                std::fprintf(stderr, "[vr-body] MISSING the weapon placing routine at 0x%08x: a held sword is not lined up with the controller\n", kWeaponGeometry);
            if (runtime->hasFunction(kMotionMatrix))
            {
                g_motionOriginal = runtime->lookupFunction(kMotionMatrix);
                runtime->registerFunction(kMotionMatrix, motionHook);
                std::fprintf(stderr, "[vr-body] body turn hook in at 0x%08x\n", kMotionMatrix);
            }
            else
                std::fprintf(stderr, "[vr-body] MISSING the motion routine at 0x%08x: his body is not turned with the head\n", kMotionMatrix);
            swordHooks(runtime);
            installRootProbes(runtime);
            {
                const uint32_t fn[2] = {kClipSkin, kClipSolid};
                PS2Runtime::RecompiledFunction mine[2] = {clipHook<0>, clipHook<1>};
                for (int n = 0; n < 2; ++n)
                    if (runtime->hasFunction(fn[n]))
                        g_clipOriginal[n] = runtime->lookupFunction(fn[n]), runtime->registerFunction(fn[n], mine[n]);
                    else
                        std::fprintf(stderr, "[vr-keep] MISSING the game's visibility routine at 0x%08x: his body is left out when the head looks level or up\n", fn[n]);
            }
            if (g_probe)
            {
                installCallProbes(runtime, std::make_integer_sequence<int, static_cast<int>(sizeof(g_calls) / sizeof(g_calls[0]))>{});
                std::fprintf(stderr, "[vr-body] probe: call hooks in\n");
            }
        }
        if (g_probe)
        {
            probeFlags(GPR_U32(ctx, 28));
            // the player's own state words (GetCharacterClass is the object + 0x90): control mode, horse, a short
            const uint32_t o = raw32(kPlayerPointer);
            static uint32_t last[3] = {0xDEADBEEFu, 0xDEADBEEFu, 0xDEADBEEFu};
            static int lines = 0;
            if (inRam(o, 0xA00u) && ps2_stats::vblanks.load(std::memory_order_relaxed) > 6700u)
            {
                const uint32_t now[3] = {raw32(o + 0x7E0u), raw32(o + 0x9E0u), raw32(o + 0x400u) & 0xFFFFu};
                if ((now[0] != last[0] || now[1] != last[1] || now[2] != last[2]) && lines < 200 && ++lines)
                {
                    std::fprintf(stderr, "[vr-body-state] vblank %llu: control mode %08x (was %08x), horse word %08x, class short %04x; the player object %08x",
                                 static_cast<unsigned long long>(ps2_stats::vblanks.load(std::memory_order_relaxed)), now[0], last[0], now[1], now[2], o);
                    if (inRam(now[0], 0x20u))
                    {
                        std::fprintf(stderr, "; mode record");
                        for (uint32_t k = 0; k < 8u; ++k)
                            std::fprintf(stderr, " %08x", raw32(now[0] + k * 4u));
                    }
                    std::fprintf(stderr, "\n");
                    last[0] = now[0], last[1] = now[1], last[2] = now[2];
                }
            }
        }
        if (g_testMount >= 0 && g_body.frames % 30u == 0u && runtime->hasFunction(kGetHorse) &&
            ps2_stats::vblanks.load(std::memory_order_relaxed) + 60u >= static_cast<uint64_t>(g_testMount))
        {
            // (the game's own routine, run on a copy of the registers: nothing of this frame's is left changed)
            R5900Context own = *ctx;
            if (guestCall(rdram, own, runtime, kGetHorse))
                g_horse = GPR_U32(&own, 2);
        }
        if (native_vr::settings().climbHands && g_body.frames % 4u == 0u && runtime->hasFunction(kOnBossAsk))
        {
            BossFloor &f = g_bossFloor;
            const uint32_t o = raw32(kPlayerPointer);
            if (inRam(o, 0xA00u) && inRam(raw32(o + kPlayerMatrices), 0x40u))
            {
                R5900Context own = *ctx;
                SET_GPR_U32(&own, 4, o);
                ++f.asked;
                const bool ok = guestCall(rdram, own, runtime, kOnBossAsk);
                f.failed += ok ? 0u : 1u;
                const bool yes = ok && GPR_U32(&own, 2) != 0u;
                if (yes)
                    ++f.yes, f.seen = g_body.frames + 1u;
                if (yes != f.now && ++f.told <= 400u)
                    std::fprintf(stderr, "[vr-climb] game frame %llu: he %s a colossus (control mode %04x)\n", static_cast<unsigned long long>(g_body.frames),
                                 yes ? "is on" : "is no more on", raw32(o + 0x7E0u) & 0xFFFFu);
                f.now = yes;
            }
        }
        bossLife(rdram, ctx, runtime);
        bossLook(rdram, ctx, runtime);
        torchFrame(rdram, ctx, runtime);
        if (g_wantBoss && g_body.frames % 6u == 0u && runtime->hasFunction(kGetBoss))
        {
            R5900Context own = *ctx;
            if (guestCall(rdram, own, runtime, kGetBoss))
                g_boss = GPR_U32(&own, 2);
        }
        { const bool was = cutWas(runtime); g_frameInitOriginal(rdram, ctx, runtime); cutNote(runtime, 5, was); }
    }

    void apply(PS2Runtime &runtime)
    {
        if (!native_vr::enabled())
            return;
        g_rtKept = &runtime;
        native_vr::setStallReporter(sotcVrGuestThreads);
        g_probe = std::getenv("SOTC_VR_BODY_PROBE") != nullptr;
        g_testSteady = std::getenv("SOTC_VR_TEST_STEADY") != nullptr;
        if (const char *c = std::getenv("SOTC_VR_TEST_ARROW_SIGN"))
            g_arrowSign = std::atof(c) < 0 ? -1.0 : 1.0;
        if (const char *c = std::getenv("SOTC_VR_TEST_MOUNT"))
            g_testMount = std::atol(c);
        if (!runtime.hasFunction(kFrameInit))
        {
            std::fprintf(stderr, "[vr-body] MISSING iosGPFrameInit at 0x%08x: no body hooks\n", kFrameInit);
            return;
        }
        g_frameInitOriginal = runtime.lookupFunction(kFrameInit);
        runtime.registerFunction(kFrameInit, frameInitHook);
        std::fprintf(stderr, "[vr-body] applied: frame hook at 0x%08x\n", kFrameInit);
    }
}

// ---- for vr_game.cpp (game thread) ----
// The camera manager built the frame's camera: `cam` holds the game's own clip and view.
void sotcVrBodyCameraBuilt(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, const native_vr::FrameCamera &cam, float bars)
{
    g_ram = rdram;
    g_guestCtx = ctx, g_guestRt = runtime;
    native_vr::gameThreadMark("in the camera step");
    if (static const char *hang = std::getenv("SOTC_VR_TEST_HANG"); hang && g_body.frames == std::strtoull(hang, nullptr, 10))
        std::this_thread::sleep_for(std::chrono::seconds(8)); // (tests: the game thread stands still for 8 s, for the stall watch to see)
    cameraBuilt(cam, bars);
    if (static const char *many = std::getenv("SOTC_VR_TEST_GP_REPEAT"); many && g_tie.have)
    {
        // (tests: a held point's place asked this many more times a frame, so that the scheduler cuts some)
        for (int h = 0; h < 2; ++h)
            if (g_tie.on[h] && g_tie.onGp[h])
            {
                V3 p, X, Y, Z;
                for (int i = 0, n = std::atoi(many); i < n; ++i)
                    gpPlace(g_tie.gp[h], p, X, Y, Z);
                break;
            }
    }
    if (static const char *block = std::getenv("SOTC_VR_TEST_GUEST_BLOCK"); block && g_body.frames == std::strtoull(block, nullptr, 10))
    {
        // (tests: the game's main thread put to sleep inside the game, as a wait that never ends would: the host
        // thread stays alive and serves the interrupts)
        std::fprintf(stderr, "[vr-test] game frame %llu: the game's own thread is put to sleep (nothing wakes it)\n", static_cast<unsigned long long>(g_body.frames));
        g_guestCtx = nullptr;
        runtime->eeScheduler().sleepCurrent();
    }
    if (static const char *own = std::getenv("SOTC_VR_TEST_BAD_OWN_GP"); own && g_body.frames == std::strtoull(own, nullptr, 10))
    {
        // (tests: his own hold point gets a kind the game does not know, for the game's own code to meet)
        const uint32_t object = raw32(kPlayerPointer), at = object + 0x90u + 0xC0u + 0x30u;
        if (inRam(at, 4u))
        {
            const uint32_t was = raw32(at), bad = 11u;
            std::memcpy(g_ram + (at & 0x1FFFFFCu), &bad, 4);
            std::fprintf(stderr, "[vr-test] game frame %llu: his own hold point's kind was %u, set to 11 (control mode %08x)\n", static_cast<unsigned long long>(g_body.frames), was, raw32(object + 0x7E0u));
        }
    }
    native_vr::gameThreadMark("past the camera step");
    if (g_body.frames % 600u == 599u)
        cutReport(g_body.frames);
    g_guestCtx = nullptr;
}
// The frame's anchor (not valid: third person), and whether the view jumped at this frame.
const native_vr::Anchor &sotcVrBodyAnchor(bool *cut)
{
    if (cut)
        *cut = g_body.cutFrames > 0;
    return g_body.anchor;
}
// The frame is over. In a frame without a camera build (a pause, a menu) the pad is the game's own again.
void sotcVrBodyFrameEnd()
{
    Body &b = g_body;
    ++b.frames;
    native_vr::setGameTick(ps2_stats::vblanks.load(std::memory_order_relaxed));
    if (g_ram)
        testStateAndWarp(player());
    if (b.cutFrames > 0)
        --b.cutFrames;
    gameDialogStep();
    if (!b.managerRan)
        native_vr::setFirstPerson(false, 0.0f);
    b.managerRan = false;
    if (b.pendingTurn != 0.0)
    {
        b.fwd = turnLeft(b.fwd, b.pendingTurn);
        b.pendingTurn = 0;
    }
}

// A skinned model's bone palette as the renderer is about to use it (camera space; qwords lo..hi of vu). From the
// mod's copy of sotc_native.cpp: at the model's draw (instance set) and when the port reads a chain again at the
// frame's end (instance 0).
void sotcVrPalette(uint32_t chain, uint32_t instance, float *vu, uint32_t lo, uint32_t hi)
{
    if (!g_ram)
        return;
    // SOTC_VR_BODY_PROBE: every skinned model drawn in a few first-person frames, and how far its joints are from
    // his head joint (what is his head drawn with?)
    static const bool probe = std::getenv("SOTC_VR_BODY_PROBE") != nullptr;
    if (probe && g_body.first && hi > lo)
    {
        static int lines = 0;
        const uint64_t vb = ps2_stats::vblanks.load(std::memory_order_relaxed);
        const Player p = player();
        const uint32_t cam = raw32(kContextTable + (raw32(kContextIndex) << 2)) & 0x1FFFFFFFu;
        static const uint64_t probeAt = std::getenv("SOTC_VR_BODY_PROBE_AT") ? std::strtoull(std::getenv("SOTC_VR_BODY_PROBE_AT"), nullptr, 10) : 7440ull;
        if (lines < 120 && vb >= probeAt && vb < probeAt + 3u && p.ok && inRam(cam, 0x6A0u))
        {
            float V[16];
            std::memcpy(V, g_ram + ((cam + kCameraView) & 0x1FFFFFCu), 64);
            const float h[3] = {static_cast<float>(p.head.x), static_cast<float>(p.head.y), static_cast<float>(p.head.z)};
            float hc[3];
            for (int r = 0; r < 3; ++r)
                hc[r] = V[r] * h[0] + V[4 + r] * h[1] + V[8 + r] * h[2] + V[12 + r];
            double nearest = 1e9, farthest = 0;
            int nearestAt = -1;
            for (uint32_t k = (lo + 3u) / 4u; k * 4u + 4u <= hi; ++k)
            {
                const float *m = vu + k * 16u;
                const double d = std::sqrt((m[12] - hc[0]) * (m[12] - hc[0]) + (m[13] - hc[1]) * (m[13] - hc[1]) + (m[14] - hc[2]) * (m[14] - hc[2]));
                if (d < nearest)
                    nearest = d, nearestAt = static_cast<int>(k);
                farthest = std::max(farthest, d);
            }
            ++lines;
            std::fprintf(stderr, "[vr-body] probe vblank %llu: skinned draw chain %08x instance %08x%s, palette rows %u..%u (%u matrices), joints %.3f to %.3f from his head joint (nearest: matrix %d)\n",
                         static_cast<unsigned long long>(vb), chain, instance, inRam(p.instance, 0x10u) && raw32(p.instance + 0xCu) == chain ? " (the player's)" : "", lo, hi,
                         (hi - lo) / 4u, nearest, farthest, nearestAt);
        }
    }
    hideHead(chain, vu, lo, hi);
}

PS2_REGISTER_GAME_OVERRIDE("SotC VR body", "SCUS_974.72", 0u, 0u, apply)
// (vr_game.cpp's hooks count their cut-short originals here too: 6 the camera getter, 7 the camera manager)
bool sotcVrCutWas(PS2Runtime *runtime) { return cutWas(runtime); }
// The camera manager came back cut short: it is run on to its end before the mod's step looks at the camera (the
// step used to run on a half-made camera then, about one frame in fifty; the interrupt that was due waits that long).
bool sotcVrFinishManager(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t back, uint32_t sp)
{
    static const bool off = std::getenv("SOTC_VR_TEST_NO_FINISH") != nullptr;
    if (off)
        return false;
    const bool done = guestFinish(rdram, *ctx, runtime, back, sp, 30000, g_cuts.managerSteps);
    ++(done ? g_cuts.managerFinished : g_cuts.managerUnfinished);
    return done;
}
// What the stall watch adds to its report: the game's own threads, as its scheduler last published them.
void sotcVrGuestThreads()
{
    PS2Runtime *rt = g_rtKept;
    if (!rt)
    {
        std::fprintf(stderr, "[vr-stall]   (the game's threads: no runtime known yet)\n");
        return;
    }
    static const char *const status[] = {"running", "ready", "WAITING", "WAITING, suspended", "suspended", "dormant"};
    static const char *const reason[] = {"", "sleep", "a semaphore", "an event flag", "the vertical blank", "an outside wait", "a film"};
    (void)rt->eeScheduler().snapshot(); // (asks for a fresh one)
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    const EeKernelSnapshot k = rt->eeScheduler().snapshot();
    std::fprintf(stderr, "[vr-stall]   the game's own threads (list %llu, cycle %llu; running now: %d):\n", static_cast<unsigned long long>(k.sequence), static_cast<unsigned long long>(k.eeCycle), k.runningThreadId);
    for (const EeThreadSnapshot &t : k.threads)
    {
        const unsigned st = static_cast<unsigned>(t.status), why = static_cast<unsigned>(t.waitReason);
        if (st == 5u)
            continue;
        std::fprintf(stderr, "[vr-stall]     thread %d: %s%s%s%s, priority %d, at %08x, to return to %08x, stack at %08x, begun at %08x, calls from outside pending %u\n", t.id, st < 6u ? status[st] : "?",
                     why && why < 7u ? " for " : "", why && why < 7u ? reason[why] : "", why ? (" number " + std::to_string(t.waitId)).c_str() : "", t.currentPriority, t.pc, t.ra, t.sp, t.entry,
                     t.invocationDepth);
    }
    for (const EeSemaphoreSnapshot &m : k.semaphores)
        if (m.waiters)
            std::fprintf(stderr, "[vr-stall]     semaphore %d: count %d of %d, %u waiting\n", m.id, m.count, m.maxCount, m.waiters);
    for (const EeEventFlagSnapshot &e : k.eventFlags)
        if (e.waiters)
            std::fprintf(stderr, "[vr-stall]     event flag %d: bits %08x, %u waiting\n", e.id, e.bits, e.waiters);
}
void sotcVrCutNote(PS2Runtime *runtime, int which, bool was) { cutNote(runtime, which, was); }
