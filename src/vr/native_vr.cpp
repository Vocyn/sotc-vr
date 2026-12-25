// The VR mod's OpenXR side (native_vr.h): the session on the native renderer's own GL context (XR_KHR_opengl_enable,
// the Win32 binding), the eye swapchains, the frame loop's waits, the head's pose, recentring, the Touch controllers
// as the game's pad, and the eye maths. The GL backend's render thread drives it (native_renderer_gl.cpp, vrLoop)
// and draws the eyes itself from the newest recorded frame.
//
// Ported from astromaddie/sotc-vr (GPL-3.0), commit 256b05a, PS2Recomp/ps2xRuntime/src/lib/native/native_vr.cpp.
// The eye maths, the recentre, the scripted head and the frame loop are theirs; the Windows binding, the runtime
// lookup (xr_loader.h), the Touch profile, the fake session and the camera reader are this mod's.

#include "native_vr.h"

#if defined(PS2X_VR)

#define XR_NO_PROTOTYPES 1
#define XR_USE_PLATFORM_WIN32
#define XR_USE_GRAPHICS_API_OPENGL
#include <windows.h>
#include <tlhelp32.h>
#include <GL/gl.h>
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include "xr_loader.h"
#include "vr_face_buttons.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace native_vr
{
    namespace
    {
        constexpr double kPi = 3.14159265358979323846;
        constexpr const char *kBuild = "sotc-vr-mod milestone 1 (port 1.2.38)";
        double nowS() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
        const char *env(const char *key)
        {
            const char *v = std::getenv(key);
            return (v && *v) ? v : nullptr;
        }
        float envF(const char *key, float fallback)
        {
            const char *v = env(key);
            return v ? static_cast<float>(std::atof(v)) : fallback;
        }
        bool envB(const char *key, bool fallback)
        {
            const char *v = env(key);
            return v ? (std::atoi(v) != 0 || std::strcmp(v, "true") == 0 || std::strcmp(v, "on") == 0) : fallback;
        }

        // ---- small maths (column-major 4x4, row-major 3x3) ----
        void quatRotate(const float q[4], const float v[3], float out[3])
        {
            const float x = q[0], y = q[1], z = q[2], w = q[3];
            const float tx = 2.0f * (y * v[2] - z * v[1]), ty = 2.0f * (z * v[0] - x * v[2]), tz = 2.0f * (x * v[1] - y * v[0]);
            out[0] = v[0] + w * tx + (y * tz - z * ty);
            out[1] = v[1] + w * ty + (z * tx - x * tz);
            out[2] = v[2] + w * tz + (x * ty - y * tx);
        }
        void quatMul(const float a[4], const float b[4], float out[4])
        {
            const float x = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
            const float y = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
            const float z = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
            const float w = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
            out[0] = x, out[1] = y, out[2] = z, out[3] = w;
        }
        void quatYaw(float yaw, float q[4]) { q[0] = 0, q[1] = std::sin(yaw * 0.5f), q[2] = 0, q[3] = std::cos(yaw * 0.5f); }
        float yawOf(const float q[4])
        {
            const float f[3] = {0, 0, -1};
            float d[3];
            quatRotate(q, f, d);
            return std::atan2(-d[0], -d[2]);
        }
        float pitchOf(const float q[4])
        {
            const float f[3] = {0, 0, -1};
            float d[3];
            quatRotate(q, f, d);
            return std::asin(std::clamp(d[1], -1.0f, 1.0f));
        }
        bool invert4(const float m[16], float out[16])
        {
            float inv[16];
            inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
            inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
            inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
            inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
            inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
            inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
            inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
            inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
            inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
            inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
            inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
            inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
            inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
            inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
            inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
            inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
            double det = static_cast<double>(m[0]) * inv[0] + static_cast<double>(m[1]) * inv[4] + static_cast<double>(m[2]) * inv[8] + static_cast<double>(m[3]) * inv[12];
            if (!(std::fabs(det) > 1e-30))
                return false;
            const float r = static_cast<float>(1.0 / det);
            for (int i = 0; i < 16; ++i)
                out[i] = inv[i] * r;
            return true;
        }
        bool invert3(const float m[9], float out[9])
        {
            const double a = m[0], b = m[1], c = m[2], d = m[3], e = m[4], f = m[5], g = m[6], h = m[7], i = m[8];
            const double A = e * i - f * h, B = -(d * i - f * g), C = d * h - e * g;
            const double det = a * A + b * B + c * C;
            if (!(std::fabs(det) > 1e-30))
                return false;
            const double r = 1.0 / det;
            out[0] = static_cast<float>(A * r), out[1] = static_cast<float>(-(b * i - c * h) * r), out[2] = static_cast<float>((b * f - c * e) * r);
            out[3] = static_cast<float>(B * r), out[4] = static_cast<float>((a * i - c * g) * r), out[5] = static_cast<float>(-(a * f - c * d) * r);
            out[6] = static_cast<float>(C * r), out[7] = static_cast<float>(-(a * h - b * g) * r), out[8] = static_cast<float>((a * e - b * d) * r);
            return true;
        }
        void mul4(const float a[16], const float b[16], float out[16])
        {
            float r[16];
            for (int c = 0; c < 4; ++c)
                for (int k = 0; k < 4; ++k)
                {
                    float s = 0.0f;
                    for (int j = 0; j < 4; ++j)
                        s += a[j * 4 + k] * b[c * 4 + j];
                    r[c * 4 + k] = s;
                }
            std::memcpy(out, r, sizeof(r));
        }
        // The eye's projection from its fov (the four angles): x_c = (2 x + (r + l) d) / (r - l) with d = -z, w = d.
        void fovProjection(const float fov[4], float P[16])
        {
            const float l = std::tan(fov[0]), r = std::tan(fov[1]), u = std::tan(fov[2]), d = std::tan(fov[3]);
            std::memset(P, 0, sizeof(float) * 16);
            P[0] = 2.0f / (r - l);
            P[8] = (r + l) / (r - l);
            P[5] = 2.0f / (u - d);
            P[9] = (u + d) / (u - d);
            P[11] = -1.0f; // w = -z
            P[10] = -1.0f; // z row = w row (the backend takes depth from w)
        }
        // A Quest 3S-like eye when there is no runtime to ask (forced runs): about 94 x 99 degrees per eye.
        void syntheticFov(int eye, float fov[4])
        {
            const float outer = 0.942f, inner = 0.698f;
            fov[0] = eye == 0 ? -outer : -inner;
            fov[1] = eye == 0 ? inner : outer;
            fov[2] = 0.768f;
            fov[3] = -0.960f;
        }
    }

    // ---------------------------------------------------------------- settings
    Settings &settingsLive(); // (the VR menu changes settings while the game runs)
    // His eyes over his feet, game units: the view's eyes 1.032 over his lowest joint (a toe, about 0.02 over his sole)
    // standing in run floor-j (2026-12-20). Before, the scale was the player's height over his 1.25 (a picture's
    // measure, hair and all): his eyes then came 0.17 m under the player's own in play on 2026-12-20 (eyes 1.598 m
    // over the floor, 1.05 x 1.365 = 1.43 m over his feet): the ground stood under the player's real floor's height
    // and the world was a tenth smaller than his eyes make it. SOTC_VR_EYE_UNITS changes it.
    float eyeUnits()
    {
        static const float v = std::clamp(envF("SOTC_VR_EYE_UNITS", 1.05f), 0.8f, 1.3f);
        return v;
    }
    const Settings &settings()
    {
        static Settings s = []
        {
            Settings v;
            v.worldScale = std::clamp(envF("SOTC_VR_WORLD_SCALE", 1.36f), 0.1f, 10.0f);
            v.worldScaleSet = env("SOTC_VR_WORLD_SCALE") != nullptr;
            v.playerHeight = envF("SOTC_VR_HEIGHT", 0.0f);
            if (v.playerHeight > 0.0f)
            {
                v.playerHeight = std::clamp(v.playerHeight, 1.40f, 2.20f);
                if (!v.worldScaleSet)
                    v.worldScale = v.playerHeight * 0.936f / eyeUnits();
            }
            v.armScale = std::clamp(envF("SOTC_VR_ARM_SCALE", v.armScale), 0.8f, 1.5f);
            v.armStretch = std::clamp(envF("SOTC_VR_ARM_STRETCH", v.armStretch), 1.0f, 2.0f);
            v.weaponTiltDeg = std::clamp(envF("SOTC_VR_WEAPON_TILT", v.weaponTiltDeg), -90.0f, 90.0f);
            if (const char *c = env("SOTC_VR_BODY"))
                v.bodyFollow = std::strcmp(c, "game") != 0;
            v.bodyDeadDeg = std::clamp(envF("SOTC_VR_BODY_DEAD_ZONE", v.bodyDeadDeg), 0.0f, 90.0f);
            v.bodyTurnSpeed = std::clamp(envF("SOTC_VR_BODY_TURN_SPEED", v.bodyTurnSpeed), 30.0f, 2000.0f);
            v.swing = envB("SOTC_VR_SWING", true);
            v.raise = envB("SOTC_VR_RAISE", true);
            v.bow = envB("SOTC_VR_BOW", true);
            v.bowAim = envB("SOTC_VR_BOW_AIM", true);
            v.bowNock = std::clamp(envF("SOTC_VR_BOW_NOCK", v.bowNock), 0.08f, 0.60f);
            v.whistle = envB("SOTC_VR_WHISTLE", true);
            v.aimGain = std::clamp(envF("SOTC_VR_AIM_GAIN", v.aimGain), 0.0f, 40.0f);
            v.cullBack = std::clamp(envF("SOTC_VR_CULL_BACK", v.cullBack), 0.0f, 3.0f);
            v.camFollow = std::clamp(envF("SOTC_VR_CAM_FOLLOW", v.camFollow), -1.0f, 1.0f);
            v.bowTrigger = envB("SOTC_VR_BOW_TRIGGER", true);
            v.bowArrow = envB("SOTC_VR_BOW_ARROW", true);
            v.aimMark = std::clamp(static_cast<int>(envF("SOTC_VR_AIM_MARK", 1.0f)), 0, 2);
            v.swordLight = std::clamp(static_cast<int>(envF("SOTC_VR_SWORD_LIGHT", 1.0f)), 0, 2);
            v.bowPose = envB("SOTC_VR_BOW_POSE", true);
            v.keepBody = envB("SOTC_VR_KEEP_BODY", true);
            v.keepBig = envB("SOTC_VR_KEEP_BIG", true);
            v.cullDepth = envB("SOTC_VR_CULL_DEPTH", true);
            v.nearShow = envB("SOTC_VR_NEAR_SHOW", false);
            v.bodySquare = envB("SOTC_VR_BODY_SQUARE", true);
            v.bodyUpper = envB("SOTC_VR_BODY_UPPER", true);
            v.actionTrigger = envB("SOTC_VR_ACTION_TRIGGER", true);
            v.headBob = envB("SOTC_VR_HEAD_BOB", true);
            v.climbHands = envB("SOTC_VR_CLIMB_HANDS", true);
            v.climbPhysical = envB("SOTC_VR_CLIMB_PHYSICAL", true);
            v.climbSeat = envB("SOTC_VR_CLIMB_SEAT", true);
            v.climbSnap = envB("SOTC_VR_CLIMB_SNAP", true);
            v.climbLedges = envB("SOTC_VR_CLIMB_LEDGES", false);
            v.ledgeLock = envB("SOTC_VR_LEDGE_LOCK", true);
            v.skinKeep = std::clamp(envF("SOTC_VR_SKIN_KEEP", v.skinKeep), 0.0f, 0.5f);
            v.shakeLock = envB("SOTC_VR_SHAKE_LOCK", true);
            v.climbBody = envB("SOTC_VR_CLIMB_BODY", true);
            v.climbSwap = std::clamp(envF("SOTC_VR_CLIMB_SWAP", 0.20f), 0.0f, 0.5f);
            v.jumpGaze = envB("SOTC_VR_JUMP_GAZE", true);
            v.worldSize = std::clamp(envF("SOTC_VR_WORLD_SIZE", 1.0f), 0.5f, 2.0f);
            v.ledgeJumpWait = std::clamp(envF("SOTC_VR_LEDGE_JUMP_WAIT", 5.0f), 0.0f, 10.0f);
            v.climbOverJump = envB("SOTC_VR_CLIMB_OVER_JUMP", false);
            if (const char *c = env("SOTC_VR_BODY_SHOW"))
                v.bodyShow = std::clamp(std::atoi(c), 0, 3);
            v.climbOver = envF("SOTC_VR_CLIMB_OVER", 0.30f);
            v.climbPull = std::clamp(envF("SOTC_VR_CLIMB_PULL", 0.22f), 0.08f, 0.8f);
            v.climbReachUp = std::clamp(envF("SOTC_VR_CLIMB_REACH_UP", v.climbReachUp), -1.0f, 0.5f);
            v.climbReachOut = std::clamp(envF("SOTC_VR_CLIMB_REACH_OUT", v.climbReachOut), 0.1f, 1.0f);
            v.climbLow = std::clamp(envF("SOTC_VR_CLIMB_LOW", v.climbLow), 0.0f, 1.0f);
            v.climbFront = std::clamp(envF("SOTC_VR_CLIMB_FRONT", v.climbFront), 0.0f, 0.8f);
            v.climbBoss = envB("SOTC_VR_CLIMB_BOSS", true);
            v.earlyCatch = std::clamp(envF("SOTC_VR_EARLY_CATCH", 0.35f), 0.0f, 0.6f);
            v.shakePull = envB("SOTC_VR_SHAKE_PULL", true);
            v.climbEase = std::clamp(envF("SOTC_VR_CLIMB_EASE", v.climbEase), 0.1f, 10.0f);
            v.climbView = std::clamp(envF("SOTC_VR_CLIMB_VIEW", v.climbView), 0.0f, 1.0f);
            v.vrMenu = envB("SOTC_VR_MENU", true);
            if (const char *c = env("SOTC_VR_HEAD_LOCK"))
                v.headLock = std::strcmp(c, "xz") == 0 ? 2 : std::strcmp(c, "0") == 0 || std::strcmp(c, "off") == 0 ? 0 : std::strcmp(c, "1") == 0 || std::strcmp(c, "full") == 0 ? 1 : 3;
            v.headLeash = std::clamp(envF("SOTC_VR_HEAD_LEASH", v.headLeash), 0.05f, 2.0f);
            v.headLeashDown = std::clamp(envF("SOTC_VR_HEAD_LEASH_DOWN", v.headLeashDown), 0.05f, 2.0f);
            v.headLeashWait = std::clamp(envF("SOTC_VR_HEAD_LEASH_WAIT", v.headLeashWait), 0.0f, 5.0f);
            v.headLeashGlide = std::clamp(envF("SOTC_VR_HEAD_LEASH_GLIDE", v.headLeashGlide), 0.0f, 2.0f);
            if (const char *c = env("SOTC_VR_BUTTONS"))
                v.buttonsNew = std::strcmp(c, "old") != 0;
            v.cullUp = std::clamp(envF("SOTC_VR_CULL_UP", v.cullUp), 0.0f, 1.0f);
            v.ride = envB("SOTC_VR_RIDE_VIEW", true);
            v.rideTurn = envB("SOTC_VR_RIDE_TURN", true);
            v.rideUp = std::clamp(envF("SOTC_VR_RIDE_UP", v.rideUp), -0.5f, 0.5f);
            v.rideBack = std::clamp(envF("SOTC_VR_RIDE_BACK", v.rideBack), -0.5f, 0.5f);
            v.rideLean = std::clamp(envF("SOTC_VR_RIDE_LEAN", v.rideLean), 0.0f, 1.0f);
            v.rideFade = std::clamp(envF("SOTC_VR_RIDE_FADE", v.rideFade), 0.0f, 1.0f);
            v.torchWave = envB("SOTC_VR_TORCH_WAVE", true);
            v.swingSpeed = std::clamp(envF("SOTC_VR_SWING_SPEED", v.swingSpeed), 0.5f, 15.0f);
            v.stabAnywhere = env("SOTC_VR_STAB") && std::strcmp(env("SOTC_VR_STAB"), "anywhere") == 0;
            v.endlessGrip = envB("SOTC_VR_ENDLESS_GRIP", false);
            v.grabAny = envB("SOTC_VR_GRAB_ANY", false);
            v.stickBody = envB("SOTC_VR_STICK_BODY", true);
            v.stabPower = std::clamp(envF("SOTC_VR_STAB_POWER", v.stabPower), 0.0f, 100.0f);
            v.stabUndo = envF("SOTC_VR_STAB_UNDO", 1.0f) != 0.0f;
            v.stabWait = std::clamp(envF("SOTC_VR_STAB_WAIT", v.stabWait), 0.0f, 2.0f);
            v.stabCrouch = envF("SOTC_VR_STAB_CROUCH", 1.0f) != 0.0f;
            v.stabFind = envF("SOTC_VR_STAB_FIND", 1.0f) != 0.0f;
            v.stabFlat = envF("SOTC_VR_STAB_FLAT", 1.0f) != 0.0f;
            v.stabEasy = envF("SOTC_VR_STAB_EASY", 1.0f) != 0.0f;
            v.stabForward = envF("SOTC_VR_STAB_FORWARD", 1.0f) != 0.0f;
            v.stabTrigger = envF("SOTC_VR_STAB_TRIGGER", 1.0f) != 0.0f;
            if (v.playerHeight > 0.0f || v.worldScaleSet)
                std::fprintf(stderr, "[vr-height] the world's scale is %.3f, %s: the player's height is not measured\n", v.worldScale,
                             v.worldScaleSet ? "set by SOTC_VR_WORLD_SCALE" : "from SOTC_VR_HEIGHT");
            v.headTranslation = std::clamp(envF("SOTC_VR_HEAD_TRANSLATION", 1.0f), 0.0f, 2.0f);
            v.levelPitch = envB("SOTC_VR_LEVEL_PITCH", true);
            v.hudDistance = std::clamp(envF("SOTC_VR_HUD_DISTANCE", 1.5f), 0.5f, 10.0f);
            v.hudFovDeg = std::clamp(envF("SOTC_VR_HUD_FOV", 50.0f), 20.0f, 100.0f);
            v.hudScale = std::clamp(envF("SOTC_VR_HUD_SCALE", 2.0f), 1.0f, 4.0f);
            v.cinemaDistance = std::clamp(envF("SOTC_VR_CINEMA_DISTANCE", 3.0f), 1.0f, 20.0f);
            v.cinemaWidth = std::clamp(envF("SOTC_VR_CINEMA_WIDTH", 3.6f), 0.5f, 30.0f);
            if (const char *c = env("SOTC_VR_CUTSCENES"))
                v.cinema = std::strcmp(c, "immersive") != 0;
            if (const char *m = env("SOTC_VR_MIRROR"))
            {
                v.mirror = std::strcmp(m, "flat") == 0 || std::strcmp(m, "1") == 0;
                v.mirrorEye = std::strcmp(m, "eye") == 0;
            }
            if (const char *m = env("SOTC_VR_REDRAW"))
                v.redraw = std::strcmp(m, "always") == 0 ? 0 : std::strcmp(m, "fresh") == 0 ? 1 : 2;
            v.farDetail = std::clamp(envF("SOTC_VR_FAR_DETAIL", v.farDetail), 0.0f, 1.0f);
            v.eyeCull = envB("SOTC_VR_EYE_CULL", true);
            if (const char *m = std::getenv("SOTC_VR_EYE_CULL"); m && std::strcmp(m, "check") == 0)
                v.eyeCull = v.eyeCullCheck = true;
            v.hudReuse = envB("SOTC_VR_HUD_REUSE", true);
            v.eyeWidth = static_cast<uint32_t>(std::max(0, std::atoi(env("SOTC_VR_EYE_WIDTH") ? env("SOTC_VR_EYE_WIDTH") : "0")));
            v.eyeScale = std::clamp(envF("SOTC_VR_EYE_SCALE", 1.0f), 0.25f, 2.0f);
            v.eyeRes = std::clamp(envF("SOTC_VR_EYE_RES", 1.0f), 0.5f, 1.0f);
            v.fastEdges = envB("SOTC_VR_FAST_EDGES", true);
            v.autoRes = envB("SOTC_VR_AUTO_RES", false);
            v.hold = envB("SOTC_VR_HOLD", false);
            v.refresh = std::clamp(envF("SOTC_VR_REFRESH", 0.0f), 0.0f, 144.0f);
            v.forceRender = envB("SOTC_VR_FORCE_RENDER", false);
            v.headPath = v.forceRender && envB("SOTC_VR_HEAD_PATH", false);
            v.diagYaw = envF("SOTC_VR_DIAG_YAW", 0.0f);
            v.diagPitch = envF("SOTC_VR_DIAG_PITCH", 0.0f);
            v.forceHz = std::clamp(envF("SOTC_VR_FORCE_HZ", 72.0f), 1.0f, 144.0f);
            v.dumpEvery = std::max(0, std::atoi(env("SOTC_VR_DUMP_EVERY") ? env("SOTC_VR_DUMP_EVERY") : "0"));
            v.dumpFrom = env("SOTC_VR_DUMP_FROM") ? std::strtoull(env("SOTC_VR_DUMP_FROM"), nullptr, 10) : 0ull;
            v.dumpDir = env("SOTC_VR_DUMP_DIR");
            if (const char *e = env("SOTC_VR_EYE"))
                v.eyeMode = std::strcmp(e, "identity") == 0 ? EyeMode::Identity : EyeMode::Gameplay;
            if (const char *c = env("SOTC_VR_CULL"))
                v.cullHead = std::strcmp(c, "game") != 0;
            v.cullMarginDeg = std::clamp(envF("SOTC_VR_CULL_MARGIN", 15.0f), 0.0f, 40.0f);
            if (const char *c = env("SOTC_VR_VIEW"))
                v.firstPerson = std::strcmp(c, "third") != 0;
            if (const char *c = env("SOTC_VR_TURN"))
                v.turn = std::strcmp(c, "smooth") == 0 ? 2 : std::strcmp(c, "off") == 0 || std::strcmp(c, "0") == 0 ? 0 : 1;
            v.snapDeg = std::clamp(envF("SOTC_VR_SNAP_DEG", v.snapDeg), 5.0f, 90.0f);
            v.turnSpeed = std::clamp(envF("SOTC_VR_TURN_SPEED", v.turnSpeed), 10.0f, 360.0f);
            v.eyeUp = std::clamp(envF("SOTC_VR_EYE_UP", v.eyeUp), -0.3f, 2.0f); // (the wide ends are for test pictures of him from outside)
            v.eyeForward = std::clamp(envF("SOTC_VR_EYE_FORWARD", v.eyeForward), -4.0f, 0.5f);
            v.headSmooth = std::clamp(envF("SOTC_VR_HEAD_SMOOTH", v.headSmooth), 0.0f, 2.0f);
            v.hideHead = envB("SOTC_VR_HIDE_HEAD", true);
            v.headSlack = std::clamp(envF("SOTC_VR_HEAD_SLACK", v.headSlack), 0.0f, 1.0f);
            v.climbSteady = std::clamp(envF("SOTC_VR_CLIMB_STEADY", v.climbSteady), 0.0f, 2.0f);
            v.climbSlack = std::clamp(envF("SOTC_VR_CLIMB_SLACK", v.climbSlack), 0.05f, 5.0f);
            v.vignette = std::clamp(envF("SOTC_VR_VIGNETTE", 0.0f), 0.0f, 1.0f);
            v.hands = envB("SOTC_VR_HANDS", true);
            v.holsters = envB("SOTC_VR_HOLSTERS", true);
            v.holstersClimbOff = envB("SOTC_VR_HOLSTERS_CLIMB_OFF", true);
            v.holsterSize = std::clamp(envF("SOTC_VR_HOLSTER_SIZE", v.holsterSize), 0.3f, 3.0f);
            v.forearmTwist = std::clamp(envF("SOTC_VR_FOREARM_TWIST", v.forearmTwist), 0.0f, 1.0f);
            v.wristBack = std::clamp(envF("SOTC_VR_WRIST_BACK", v.wristBack), -0.2f, 0.3f);
            v.handPitchDeg = std::clamp(envF("SOTC_VR_HAND_PITCH", v.handPitchDeg), -180.0f, 180.0f);
            v.gripPitchDeg = std::clamp(envF("SOTC_VR_GRIP_PITCH", v.gripPitchDeg), -90.0f, 90.0f);
            v.xyMenu = envB("SOTC_VR_XY_MENU", true);
            v.rideASpur = envB("SOTC_VR_RIDE_A_SPUR", true);
            v.rideLock = envB("SOTC_VR_RIDE_LOCK", true);
            v.dialogPad = envB("SOTC_VR_DIALOG_PAD", true);
            v.fakeHands = env("SOTC_VR_FAKE_HANDS") != nullptr;
            v.startDelayMs = std::clamp(std::atoi(env("SOTC_VR_START_DELAY_MS") ? env("SOTC_VR_START_DELAY_MS") : "0"), 0, 5000);
            return v;
        }();
        return s;
    }
    Settings &settingsLive() { return const_cast<Settings &>(settings()); }

    bool enabled()
    {
        static const bool on = []
        {
            const char *v = env("SOTC_VR");
            return v && std::atoi(v) != 0;
        }();
        return on;
    }

    bool testRun()
    {
        const Settings &s = settings();
        return s.forceRender || s.headPath || s.diagYaw != 0.0f || s.diagPitch != 0.0f || env("SOTC_VR_DIAG_YAW_LIST") || env("PS2X_INPUT_SCRIPT");
    }

    // ---------------------------------------------------------------- the frame's camera (game thread)
    namespace
    {
        std::atomic<CameraReader> g_reader{nullptr};
        // the game's frames, timed where it hands each one over (the game thread): for the [vr-perf] line
        std::atomic<uint64_t> g_gameFrames{0}, g_gameSumUs{0}, g_gameMaxUs{0};
        double g_gameLast = 0; // game thread only
    }
    void setCameraReader(CameraReader reader) { g_reader = reader; }
    FrameCamera takeFrameCamera()
    {
        FrameCamera cam;
        if (const CameraReader reader = g_reader.load())
            cam.valid = reader(cam);
        const double now = nowS();
        if (g_gameLast > 0)
        {
            const uint64_t us = static_cast<uint64_t>((now - g_gameLast) * 1e6);
            g_gameFrames.fetch_add(1, std::memory_order_relaxed);
            g_gameSumUs.fetch_add(us, std::memory_order_relaxed);
            uint64_t seen = g_gameMaxUs.load(std::memory_order_relaxed);
            while (us > seen && !g_gameMaxUs.compare_exchange_weak(seen, us, std::memory_order_relaxed))
            {
            }
        }
        g_gameLast = now;
        return cam;
    }

    FrameCamera cameraBefore(const FrameCamera &frame)
    {
        FrameCamera b;
        if (!frame.beforeValid || frame.split == 0u)
            return b;
        std::memcpy(b.clip, frame.beforeClip, sizeof(b.clip));
        std::memcpy(b.view, frame.beforeView, sizeof(b.view));
        std::memcpy(b.wideInv, frame.beforeWideInv, sizeof(b.wideInv));
        b.wide = frame.beforeWide;
        b.own = frame.beforeOwn;
        b.anchor = frame.anchor; // one play space for all of a frame's draws
        b.bars = frame.bars;
        b.gameFrame = frame.gameFrame;
        b.valid = true;
        return b;
    }
    namespace
    {
        std::atomic<uint32_t> g_cameraEpoch{0};
    }
    void bumpCameraEpoch() { g_cameraEpoch.fetch_add(1, std::memory_order_relaxed); }
    uint32_t cameraEpoch() { return g_cameraEpoch.load(std::memory_order_relaxed); }

    // ---------------------------------------------------------------- the culling view (render thread -> game thread)
    // astromaddie/sotc-vr commits a497d3f and 4350186.
    namespace
    {
        std::mutex g_cullMutex;
        float g_cullQuat[4] = {0, 0, 0, 1};
        float g_cullTan[4] = {0, 0, 0, 0};
        float g_headPos[3] = {0, 0, 0};
        bool g_cullValid = false;
        std::atomic<float> g_headYaw{0.0f};
        // first person: the game thread's word to the pad, the pad's to the game thread
        std::atomic<bool> g_fpActive{false}, g_viewToggle{false};
        std::atomic<bool> g_gameDialog{false}; // the game's memory card save script runs (a shrine's save questions): the pad is the game's
        std::atomic<float> g_fpBasis{0.0f}, g_turnStick{0.0f}, g_upStick{0.0f}, g_recentreYaw{0.0f}, g_stickX{0.0f}, g_stickF{0.0f};
        std::atomic<unsigned> g_recentres{0};
        std::atomic<bool> g_stickOn{false};
        std::atomic<uint64_t> g_gameTick{0};
        // hands: the newest grip poses (under g_cullMutex), a holster's squeeze, buttons pressed for the game
        Hand g_hands[2];
        std::atomic<int> g_holsterGrab{0};
        std::atomic<uint32_t> g_virtualButtons{0}, g_heldButtons{0};
        std::atomic<float> g_worldScale{0.0f}, g_bodyYaw{0.0f};
        std::atomic<bool> g_bodyYawSet{false}, g_gripHeld[2], g_inHolster[2], g_handTaken[2];
        std::atomic<float> g_dim{0.0f}, g_skinDark{0.0f};
        std::atomic<float> g_pulseAmp[2];
        std::atomic<double> g_pulseFor[2];
        std::atomic<double> g_virtualUntil{0.0};
    }
    bool hand(int which, Hand &out)
    {
        std::lock_guard<std::mutex> lock(g_cullMutex);
        out = g_hands[which & 1];
        return out.valid;
    }
    int takeHolsterGrab() { return g_holsterGrab.exchange(0); }
    namespace
    {
        std::atomic<float> g_motion{0.0f};
    }
    void setMotion(float amount) { g_motion.store(amount, std::memory_order_relaxed); }
    float vignette(double now)
    {
        static double last = 0;
        static float shown = 0;
        const float want = settings().vignette * std::clamp(g_motion.load(std::memory_order_relaxed), 0.0f, 1.0f);
        const double dt = last > 0 ? std::clamp(now - last, 0.0, 0.1) : 0.0;
        last = now;
        shown += (want - shown) * static_cast<float>(1.0 - std::exp(-dt / 0.15)); // (eased: no flicker at a stop and go)
        return shown < 0.004f ? 0.0f : shown;
    }
    float worldScale()
    {
        const float v = g_worldScale.load(std::memory_order_relaxed);
        // (the menu's World size on top: above 1 the world is bigger round the player, below 1 smaller)
        return (v > 0.0f ? v : settings().worldScale) * std::clamp(settings().worldSize, 0.5f, 2.0f);
    }
    void setBodyYaw(float yaw)
    {
        g_bodyYaw.store(yaw, std::memory_order_relaxed);
        g_bodyYawSet.store(true, std::memory_order_relaxed);
    }
    bool gripHeld(int which) { return g_gripHeld[which & 1].load(std::memory_order_relaxed); }
    bool inHolster(int which) { return g_inHolster[which & 1].load(std::memory_order_relaxed); }
    std::atomic<bool> g_holdingOn{false};
    void holdingOn(bool held) { g_holdingOn.store(held, std::memory_order_relaxed); }
    void pulse(int which, float amplitude, double seconds)
    {
        g_pulseFor[which & 1].store(seconds, std::memory_order_relaxed);
        g_pulseAmp[which & 1].store(amplitude, std::memory_order_relaxed);
    }
    void holdButtons(uint32_t mask) { g_heldButtons.store(mask, std::memory_order_relaxed); }
    void setHandTaken(int which, bool taken) { g_handTaken[which & 1].store(taken, std::memory_order_relaxed); }
    void setSkinDark(float amount) { g_skinDark.store(amount, std::memory_order_relaxed); }
    void setDim(float amount) { g_dim.store(std::clamp(amount, 0.0f, 1.0f), std::memory_order_relaxed); }
    float dim(double now)
    {
        static double last = 0;
        static float shown = 0;
        const float want = std::max(g_dim.load(std::memory_order_relaxed), g_skinDark.load(std::memory_order_relaxed));
        const double dt = last > 0 ? std::clamp(now - last, 0.0, 0.1) : 0.0;
        last = now;
        shown += (want - shown) * static_cast<float>(1.0 - std::exp(-dt / 0.07));
        return shown < 0.004f ? 0.0f : shown;
    }
    void setGameTick(uint64_t tick) { g_gameTick.store(tick, std::memory_order_relaxed); }
    uint64_t gameTick() { return g_gameTick.load(std::memory_order_relaxed); }
    void holdStick(bool on, float x, float forward)
    {
        g_stickX.store(x, std::memory_order_relaxed), g_stickF.store(forward, std::memory_order_relaxed);
        g_stickOn.store(on, std::memory_order_relaxed);
    }
    namespace
    {
        std::atomic<float> g_climbX{0.0f}, g_climbF{0.0f};
        std::atomic<int> g_stateAsk{0};
    }
    int takeStateAsk() { return g_stateAsk.exchange(0, std::memory_order_relaxed); }
    std::atomic<float> g_ownX{0.0f}, g_ownF{0.0f};
    void climbSticks(float &ownX, float &ownF, float &pullX, float &pullF)
    {
        ownX = g_ownX.load(std::memory_order_relaxed), ownF = g_ownF.load(std::memory_order_relaxed);
        pullX = g_climbX.load(std::memory_order_relaxed), pullF = g_climbF.load(std::memory_order_relaxed);
    }
    void climbStick(float x, float forward) { g_climbX.store(x, std::memory_order_relaxed), g_climbF.store(forward, std::memory_order_relaxed); }
    namespace
    {
        std::atomic<float> g_jumpX{0.0f}, g_jumpF{0.0f}, g_jumpLead{0.0f};
        std::atomic<double> g_jumpSetAt{-1.0}, g_jumpUntil{-1.0};
        std::atomic<bool> g_jumpValid{false}, g_jumpDown{false};
    }
    void jumpStick(bool valid, float x, float forward, float lead)
    {
        g_jumpX.store(x, std::memory_order_relaxed), g_jumpF.store(forward, std::memory_order_relaxed);
        g_jumpLead.store(lead, std::memory_order_relaxed);
        g_jumpSetAt.store(nowS(), std::memory_order_relaxed);
        g_jumpValid.store(valid, std::memory_order_relaxed);
    }
    bool jumpDown() { return g_jumpDown.load(std::memory_order_relaxed); }
    namespace
    {
        std::atomic<double> g_muteAt{-1.0};
    }
    namespace
    {
        std::atomic<double> g_blockAt{-1.0};
        std::atomic<bool> g_jumpAsked{false};
    }
    std::atomic<double> g_testTouchAt{-1.0};
    void testTouch() { g_testTouchAt.store(nowS()); }
    bool jumpAsked() { return g_jumpAsked.load(std::memory_order_relaxed); }
    void blockJump(bool on) { g_blockAt.store(on ? nowS() : -1.0, std::memory_order_relaxed); }
    void muteStick(bool on) { g_muteAt.store(on ? nowS() : -1.0, std::memory_order_relaxed); }
    void pressButtons(uint32_t mask, double seconds)
    {
        if (g_gameDialog.load(std::memory_order_relaxed))
            return; // (no gesture answers the game's save questions)
        g_virtualButtons.store(mask, std::memory_order_relaxed);
        g_virtualUntil.store(nowS() + seconds, std::memory_order_relaxed);
    }
    namespace
    {
        std::atomic<float> g_handFloor[2] = {-1.0f, -1.0f}; // (eye thread) each hand over the STAGE floor, -1 unknown
        std::atomic<bool> g_floorStanding{true};           // the last height read was a standing person's (or none was made)
    }
    float handOverFloor(int hand)
    {
        static const float test = [] { const char *v = std::getenv("SOTC_VR_TEST_HAND_FLOOR"); return v && *v ? static_cast<float>(std::atof(v)) : -1.0f; }();
        if (test >= 0.0f)
            return test;
        if (hand < 0 || hand > 1 || !g_floorStanding.load(std::memory_order_relaxed))
            return -1.0f;
        return g_handFloor[hand].load(std::memory_order_relaxed);
    }
    bool headPose(float pos[3], float quat[4])
    {
        std::lock_guard<std::mutex> lock(g_cullMutex);
        if (!g_cullValid)
            return false;
        std::memcpy(pos, g_headPos, sizeof(g_headPos));
        std::memcpy(quat, g_cullQuat, sizeof(g_cullQuat));
        return true;
    }
    void setFirstPerson(bool active, float basis)
    {
        g_fpBasis.store(basis, std::memory_order_relaxed);
        g_fpActive.store(active && !g_gameDialog.load(std::memory_order_relaxed), std::memory_order_relaxed);
    }
    void setGameDialog(bool on)
    {
        g_gameDialog.store(on, std::memory_order_relaxed);
        if (on)
            g_fpActive.store(false, std::memory_order_relaxed);
    }
    namespace
    {
        std::atomic<bool> g_stickYawOn{false};
        std::atomic<float> g_stickYaw{0.0f};
    }
    void setStickYaw(bool on, float yaw)
    {
        g_stickYaw.store(yaw, std::memory_order_relaxed);
        g_stickYawOn.store(on, std::memory_order_relaxed);
    }
    namespace
    {
        std::atomic<bool> g_stickBody{false};
        std::atomic<float> g_camFollowPush{0.0f};
        std::atomic<bool> g_camFollowOk{true}, g_camSenseOk{true};
        bool menuIsOpen();
    }
    void setStickBody(bool on) { g_stickBody.store(on, std::memory_order_relaxed); }
    void firstPersonPad(float &lx, float &ly, float &rx, float &ry, float turn)
    {
        g_turnStick.store(turn, std::memory_order_relaxed);
        g_upStick.store(-ry, std::memory_order_relaxed);
        if (!g_fpActive.load(std::memory_order_relaxed))
            return;
        // forward on the stick walks where the head looks: the stick turned by the view's turn from the game camera
        // (on the horse the stick goes to the game as it is held: forward is the way the horse goes, whichever way
        // the head looks. Turned by the head's way as on foot, a stick held forward rode him in circles: run ride-7)
        static const bool rawStick = std::getenv("SOTC_VR_TEST_STICK_RAW") != nullptr; // (tests: the stick goes to the game as it is held)
        const float a = g_stickYawOn.load(std::memory_order_relaxed) || g_stickBody.load(std::memory_order_relaxed) || rawStick ? 0.0f : g_fpBasis.load(std::memory_order_relaxed) + g_headYaw.load(std::memory_order_relaxed);
        // (STICK_BODY: holding on, the game reads the stick by the surface he holds - forward up it, back off it - and
        // not by its camera: runs sa*, sb* on a ledge, ga*, gc* on a grass wall, 2026-12-22)
        const float c = std::cos(a), s = std::sin(a), sx = lx, sf = -ly;
        lx = sx * c - sf * s;
        ly = -(sx * s + sf * c);
        rx = ry = 0.0f; // the right stick turns the view (the game thread reads turnStick), not the game's camera
        // CAM_FOLLOW: the game's own camera is turned after the head (its right stick pushed by the angle between
        // them), so that all the game decides from its camera - which characters it updates and fades, levels of
        // detail, what it loads - is decided for where the head looks. Left alone, the game's camera swings round
        // behind him as he runs: running backwards it faced 180 degrees from the view and the colossus before the
        // eyes faded away (run lb-back). Not on the horse, where the stick is the horse's and goes by the camera.
        const float follow = settings().camFollow;
        if (follow != 0.0f && !g_stickYawOn.load(std::memory_order_relaxed) && g_camFollowOk.load(std::memory_order_relaxed) && !menuIsOpen())
        {
            static const float testOffset = std::getenv("SOTC_VR_TEST_CAM_OFFSET") ? static_cast<float>(std::atof(std::getenv("SOTC_VR_TEST_CAM_OFFSET")) * 3.14159265 / 180.0) : 0.0f; // (tests: the camera kept this far from the head's look)
            float e = std::remainder((rawStick || g_stickBody.load(std::memory_order_relaxed) ? g_fpBasis.load(std::memory_order_relaxed) + g_headYaw.load(std::memory_order_relaxed) : a) + testOffset, 6.2831853f); // the head's look from the game camera, left positive
            const float dead = 0.09f, full = 0.6f;   // about 5 and 34 degrees
            const float m = std::fabs(e) <= dead ? 0.0f : std::min(1.0f, (std::fabs(e) - dead) / (full - dead));
            // (the stick's sense is the game's camera option, normal or reversed, which the mod cannot read: if the
            // camera has gone the wrong way under a full push for 1.5 s - 45 degrees off or more and 10 degrees farther
            // than when the push began - the sense is turned over. Where the game holds its camera itself the push
            // does nothing either way and the sense stays.)
            static float sense = 1.0f, pushFrom = 0.0f;
            static double pushSince = -1;
            static int flips = 0;
            const double t = nowS();
            // (judged only while he stands or walks: in the session of 2026-12-19 the sense was turned over twice within
            // seconds in some other state, where the game's camera does not answer the stick)
            if (m < 1.0f || !g_camSenseOk.load(std::memory_order_relaxed))
                pushSince = -1;
            else if (pushSince < 0)
                pushSince = t, pushFrom = std::fabs(e);
            else if (t - pushSince > 1.5)
            {
                if (std::fabs(e) > 0.78f && std::fabs(e) > pushFrom + 0.17f)
                {
                    sense = -sense;
                    if (++flips <= 20)
                        std::fprintf(stderr, "[vr-cull] the game's camera went the wrong way under the push (%.0f deg off, %.0f when it began): the stick's sense is turned over (now %s; %d times so far)\n",
                                     std::fabs(e) * 57.29578, pushFrom * 57.29578, sense > 0 ? "normal" : "reversed", flips);
                }
                pushSince = t, pushFrom = std::fabs(e);
            }
            rx = std::clamp((e < 0 ? -m : m) * follow * sense, -1.0f, 1.0f);
            g_camFollowPush.store(rx, std::memory_order_relaxed);
        }
        else
            g_camFollowPush.store(0.0f, std::memory_order_relaxed);
    }
    float camFollowPush() { return g_camFollowPush.load(std::memory_order_relaxed); }
    void camFollowOk(bool ok) { g_camFollowOk.store(ok, std::memory_order_relaxed); }
    void camSenseOk(bool ok) { g_camSenseOk.store(ok, std::memory_order_relaxed); }
    float turnStick() { return g_turnStick.load(std::memory_order_relaxed); }
    float upStick() { return g_upStick.load(std::memory_order_relaxed); }
    bool takeViewToggle() { return g_viewToggle.exchange(false); }
    float takeRecentreYaw() { return g_recentreYaw.exchange(0.0f); }
    unsigned recentres() { return g_recentres.load(std::memory_order_relaxed); }
    bool cullView(float quat[4], float tanSide[4])
    {
        const Settings &s = settings();
        if (!s.cullHead || s.eyeMode != EyeMode::Gameplay)
            return false;
        std::lock_guard<std::mutex> lock(g_cullMutex);
        if (!g_cullValid)
            return false;
        std::memcpy(quat, g_cullQuat, sizeof(g_cullQuat));
        for (int i = 0; i < 4; ++i)
            tanSide[i] = g_cullTan[i];
        return true;
    }
    namespace
    {
        // The culling view for the game thread: on each side the furthest either eye reaches, plus the margin, kept
        // short of 90 degrees.
        void publishCullView(const Frame &f)
        {
            float side[4] = {0, 0, 0, 0};
            for (int e = 0; e < 2; ++e)
            {
                side[0] = std::max(side[0], -f.eye[e].fov[0]);
                side[1] = std::max(side[1], f.eye[e].fov[1]);
                side[2] = std::max(side[2], f.eye[e].fov[2]);
                side[3] = std::max(side[3], -f.eye[e].fov[3]);
            }
            const float m = settings().cullMarginDeg * static_cast<float>(kPi / 180.0), cap = static_cast<float>(84.0 * kPi / 180.0);
            std::lock_guard<std::mutex> lock(g_cullMutex);
            std::memcpy(g_cullQuat, f.head.quat, sizeof(g_cullQuat));
            for (int i = 0; i < 3; ++i)
                g_headPos[i] = f.head.pos[i] * settings().headTranslation;
            g_headYaw.store(yawOf(f.head.quat), std::memory_order_relaxed);
            for (int i = 0; i < 4; ++i)
                g_cullTan[i] = std::tan(std::clamp(side[i] + m, 0.05f, cap));
            g_cullValid = true;
        }
    }

    // ---------------------------------------------------------------- the eye maths
    Intrinsics intrinsics(const FrameCamera &cam)
    {
        Intrinsics in;
        if (!cam.valid)
            return in;
        float vinv[16], P[16];
        if (!invert4(cam.view, vinv))
            return in;
        mul4(cam.clip, vinv, P); // the projection the clip matrix was made with
        auto at = [&](int r, int c) { return P[c * 4 + r]; };
        // x, y, w rows over camera space (no translation column for a perspective camera)
        const float L[9] = {at(0, 0), at(0, 1), at(0, 2), at(1, 0), at(1, 1), at(1, 2), at(3, 0), at(3, 1), at(3, 2)};
        const float scale = std::max({std::fabs(L[0]), std::fabs(L[4]), std::fabs(L[8]), 1e-6f});
        const float trans = std::max({std::fabs(at(0, 3)), std::fabs(at(1, 3)), std::fabs(at(3, 3))});
        // The camera's own sense: x right where clip x grows, y up where clip y grows, forward where w grows.
        const float sx = L[0] >= 0 ? 1.0f : -1.0f, sy = L[4] >= 0 ? 1.0f : -1.0f, sz = L[8] >= 0 ? -1.0f : 1.0f;
        float LS[9] = {L[0] * sx, L[1] * sy, L[2] * sz, L[3] * sx, L[4] * sy, L[5] * sz, L[6] * sx, L[7] * sy, L[8] * sz};
        float inv[9];
        if (!invert3(LS, inv))
            return in;
        std::memcpy(in.inv, inv, sizeof(inv));
        std::memcpy(in.fwd, LS, sizeof(LS));
        in.sign[0] = sx, in.sign[1] = sy, in.sign[2] = sz;
        // In the canonical sense (x right, y up, z back, depth d = -z): x_c = fx x + cx d
        in.fx = LS[0];
        in.cx = -LS[2];
        in.fy = LS[4];
        in.cy = -LS[5];
        // World up in camera space: the view matrix's column of the world axis that's most vertical in the picture.
        float best = -1.0f;
        float up[3] = {0, 1, 0};
        for (int axis = 0; axis < 3; ++axis)
        {
            const float c[3] = {cam.view[axis * 4 + 0] * sx, cam.view[axis * 4 + 1] * sy, cam.view[axis * 4 + 2] * sz};
            const float n = std::sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]);
            if (n < 1e-6f)
                continue;
            if (std::fabs(c[1] / n) > best)
            {
                best = std::fabs(c[1] / n);
                const float s = c[1] >= 0 ? 1.0f : -1.0f;
                up[0] = s * c[0] / n, up[1] = s * c[1] / n, up[2] = s * c[2] / n;
            }
        }
        static int logged = 0;
        if (logged < 1 || (trans > 1e-3f * scale && logged < 3))
        {
            ++logged;
            std::fprintf(stderr, "[vr] game camera: fx %.4f fy %.4f cx %.4f cy %.4f (fov %.1f x %.1f deg), w row %.3f %.3f %.3f, translation %.5f (of %.3f), "
                                 "world up in camera %.3f %.3f %.3f\n",
                         in.fx, in.fy, in.cx, in.cy, 2.0 * std::atan(1.0 / std::fabs(in.fx)) * 180.0 / kPi, 2.0 * std::atan(1.0 / std::fabs(in.fy)) * 180.0 / kPi,
                         LS[6], LS[7], LS[8], trans, scale, up[0], up[1], up[2]);
        }
        // The levelled frame: up, and the forward (-z) laid flat.
        float f[3] = {0, 0, -1};
        const float fu = f[0] * up[0] + f[1] * up[1] + f[2] * up[2];
        float fl[3] = {f[0] - fu * up[0], f[1] - fu * up[1], f[2] - fu * up[2]};
        float n = std::sqrt(fl[0] * fl[0] + fl[1] * fl[1] + fl[2] * fl[2]);
        if (n < 1e-3f || !settings().levelPitch)
        {
            const float id[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
            std::memcpy(in.level, id, sizeof(id));
        }
        else
        {
            fl[0] /= n, fl[1] /= n, fl[2] /= n;
            // right = forward x up
            const float r[3] = {fl[1] * up[2] - fl[2] * up[1], fl[2] * up[0] - fl[0] * up[2], fl[0] * up[1] - fl[1] * up[0]};
            const float b[3] = {-fl[0], -fl[1], -fl[2]};
            const float lv[9] = {r[0], r[1], r[2], up[0], up[1], up[2], b[0], b[1], b[2]};
            std::memcpy(in.level, lv, sizeof(lv));
        }
        in.pitchDeg = static_cast<float>(std::asin(std::clamp(fu, -1.0f, 1.0f)) * 180.0 / kPi);
        in.rollDeg = static_cast<float>(std::atan2(up[0], up[1]) * 180.0 / kPi);
        if (cam.anchor.valid)
        {
            // First person: the play space is fixed in the world (the anchor), not on this camera. Its axes and its
            // origin as this camera sees them: a world direction v is sign x (the view's rotation x v) here.
            const double sg[3] = {sx, sy, sz};
            double fc[3], uc[3], oc[3];
            for (int r = 0; r < 3; ++r)
            {
                fc[r] = sg[r] * (static_cast<double>(cam.view[r]) * cam.anchor.fwd[0] + static_cast<double>(cam.view[4 + r]) * cam.anchor.fwd[1] +
                                 static_cast<double>(cam.view[8 + r]) * cam.anchor.fwd[2]);
                uc[r] = sg[r] * (static_cast<double>(cam.view[r]) * cam.anchor.up[0] + static_cast<double>(cam.view[4 + r]) * cam.anchor.up[1] +
                                 static_cast<double>(cam.view[8 + r]) * cam.anchor.up[2]);
                oc[r] = sg[r] * (static_cast<double>(cam.view[r]) * cam.anchor.pos[0] + static_cast<double>(cam.view[4 + r]) * cam.anchor.pos[1] +
                                 static_cast<double>(cam.view[8 + r]) * cam.anchor.pos[2] + static_cast<double>(cam.view[12 + r]));
            }
            const double rc[3] = {fc[1] * uc[2] - fc[2] * uc[1], fc[2] * uc[0] - fc[0] * uc[2], fc[0] * uc[1] - fc[1] * uc[0]}; // right = forward x up
            for (int c = 0; c < 3; ++c)
            {
                in.level[c] = static_cast<float>(rc[c]);
                in.level[3 + c] = static_cast<float>(uc[c]);
                in.level[6 + c] = static_cast<float>(-fc[c]);
                in.origin[c] = static_cast<float>(oc[c]);
            }
        }
        if (cam.wide && !cam.own)
        {
            // The frame's draws came through the head's wide camera: their clip x, y and w rows go back to the game
            // camera's through wideInv's x, y, w block (its z column is 0 for a perspective camera: clip z never feeds
            // x, y or w), so canonical camera space = inv x Q x (clip x, y, w) of a wide draw.
            const int idx[3] = {0, 1, 3};
            float Q[9], iq[9];
            for (int r = 0; r < 3; ++r)
                for (int c = 0; c < 3; ++c)
                    Q[r * 3 + c] = cam.wideInv[idx[c] * 4 + idx[r]];
            for (int r = 0; r < 3; ++r)
                for (int c = 0; c < 3; ++c)
                    iq[r * 3 + c] = inv[r * 3] * Q[c] + inv[r * 3 + 1] * Q[3 + c] + inv[r * 3 + 2] * Q[6 + c];
            std::memcpy(in.inv, iq, sizeof(iq));
        }
        in.ok = true;
        return in;
    }

    void eyeMatrix(const Intrinsics &in, const View &eye, EyeMode mode, float G[16])
    {
        std::memset(G, 0, sizeof(float) * 16);
        if (mode == EyeMode::Identity)
        {
            // The game's own projection over canonical camera space (its x, y, w rows exactly: this gives back the
            // draw's own clip).
            const int rows[4] = {0, 1, 2, 2}; // clip rows x, y, z (= w), w from the forward rows x, y, w
            for (int r = 0; r < 4; ++r)
                for (int c = 0; c < 3; ++c)
                    G[c * 4 + r] = in.fwd[rows[r] * 3 + c];
            return;
        }
        // Gameplay: canonical camera -> the levelled game camera frame (the play space, scaled) -> the eye.
        const Settings &s = settings();
        float T[16] = {};
        // eye space = R^T (worldScale x level x (q - origin) - eyePos)
        float R[9]; // the eye's rotation, rows = its axes in the play space
        {
            const float ex[3] = {1, 0, 0}, ey[3] = {0, 1, 0}, ez[3] = {0, 0, 1};
            float ax[3], ay[3], az[3];
            quatRotate(eye.quat, ex, ax);
            quatRotate(eye.quat, ey, ay);
            quatRotate(eye.quat, ez, az);
            const float r[9] = {ax[0], ax[1], ax[2], ay[0], ay[1], ay[2], az[0], az[1], az[2]};
            std::memcpy(R, r, sizeof(r));
        }
        float M[9]; // R x level x scale
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
            {
                float sum = 0.0f;
                for (int k = 0; k < 3; ++k)
                    sum += R[i * 3 + k] * in.level[k * 3 + j];
                M[i * 3 + j] = sum * worldScale();
            }
        float t[3];
        // (the play space's origin: at the camera, or in first person where the anchor is)
        for (int i = 0; i < 3; ++i)
            t[i] = -(R[i * 3 + 0] * eye.pos[0] + R[i * 3 + 1] * eye.pos[1] + R[i * 3 + 2] * eye.pos[2]) -
                   (M[i * 3 + 0] * in.origin[0] + M[i * 3 + 1] * in.origin[1] + M[i * 3 + 2] * in.origin[2]);
        for (int c = 0; c < 3; ++c)
            for (int r = 0; r < 3; ++r)
                T[c * 4 + r] = M[r * 3 + c];
        T[12] = t[0], T[13] = t[1], T[14] = t[2], T[15] = 1.0f;
        float P[16];
        fovProjection(eye.fov, P);
        mul4(P, T, G);
        // The same picture with w in game units (not metres x scale): the game's fog and near plane read w.
        const float k = 1.0f / worldScale();
        for (int i = 0; i < 16; ++i)
            G[i] *= k;
    }

    void eyeClip(const float G[16], const Intrinsics &in, const float clip[16], float out[16])
    {
        // CM: rows 0-2 = inv x (clip rows 0, 1, 3), row 3 = (0 0 0 1)
        float CM[16];
        for (int c = 0; c < 4; ++c)
        {
            const float qx = clip[c * 4 + 0], qy = clip[c * 4 + 1], qw = clip[c * 4 + 3];
            CM[c * 4 + 0] = in.inv[0] * qx + in.inv[1] * qy + in.inv[2] * qw;
            CM[c * 4 + 1] = in.inv[3] * qx + in.inv[4] * qy + in.inv[5] * qw;
            CM[c * 4 + 2] = in.inv[6] * qx + in.inv[7] * qy + in.inv[8] * qw;
            CM[c * 4 + 3] = c == 3 ? 1.0f : 0.0f;
        }
        mul4(G, CM, out);
    }

    void project(const View &eye, const float p[3], float clip[4])
    {
        const float d[3] = {p[0] - eye.pos[0], p[1] - eye.pos[1], p[2] - eye.pos[2]};
        const float qi[4] = {-eye.quat[0], -eye.quat[1], -eye.quat[2], eye.quat[3]};
        float e[3];
        quatRotate(qi, d, e);
        float P[16];
        fovProjection(eye.fov, P);
        clip[0] = P[0] * e[0] + P[8] * e[2];
        clip[1] = P[5] * e[1] + P[9] * e[2];
        clip[3] = -e[2];
        clip[2] = clip[3];
    }

    namespace
    {
        std::mutex g_markMutex;
        float g_marks[8][3];
        int g_markCount = 0;
    }
    void setDebugMarks(const float *xyz, int count)
    {
        std::lock_guard<std::mutex> lock(g_markMutex);
        g_markCount = std::clamp(count, 0, 8);
        std::memcpy(g_marks, xyz, sizeof(float) * 3u * static_cast<size_t>(g_markCount));
    }
    int debugMarks(float out[8][3])
    {
        std::lock_guard<std::mutex> lock(g_markMutex);
        std::memcpy(out, g_marks, sizeof(g_marks));
        return g_markCount;
    }

    namespace
    {
        float g_aimMark[3];
        double g_aimMarkAt = -10.0;
    }
    void setAimMark(const float *p)
    {
        std::lock_guard<std::mutex> lock(g_markMutex);
        if (p)
            std::memcpy(g_aimMark, p, sizeof(g_aimMark));
        g_aimMarkAt = p ? clockSeconds() : -10.0;
    }
    bool aimMark(float p[3])
    {
        std::lock_guard<std::mutex> lock(g_markMutex);
        std::memcpy(p, g_aimMark, sizeof(g_aimMark));
        return clockSeconds() - g_aimMarkAt < 0.25;
    }
    // (always the same size to the eye, 0.8 degrees across its half, and upright to the head)
    void aimMarkCorners(const View &head, const float p[3], float out[4][3])
    {
        const float ex[3] = {1, 0, 0}, ey[3] = {0, 1, 0};
        float r[3], u[3];
        quatRotate(head.quat, ex, r), quatRotate(head.quat, ey, u);
        const float d[3] = {p[0] - head.pos[0], p[1] - head.pos[1], p[2] - head.pos[2]};
        const float h = 0.014f * std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        for (int k = 0; k < 4; ++k)
            for (int i = 0; i < 3; ++i)
                out[k][i] = p[i] + r[i] * (k & 1 ? h : -h) + u[i] * (k & 2 ? -h : h);
    }

    float headYaw(const View &v) { return yawOf(v.quat); }

    void cinemaCorners(float yaw, float height, float aspect, float out[4][3])
    {
        const Settings &s = settings();
        const float W = s.cinemaWidth, H = s.cinemaWidth * aspect, D = s.cinemaDistance;
        const float f[3] = {-std::sin(yaw), 0.0f, -std::cos(yaw)}, r[3] = {std::cos(yaw), 0.0f, -std::sin(yaw)};
        const float c[3] = {f[0] * D, height, f[2] * D};
        for (int k = 0; k < 4; ++k)
        {
            const float sxk = (k & 1) ? 0.5f : -0.5f, syk = (k & 2) ? -0.5f : 0.5f;
            for (int i = 0; i < 3; ++i)
                out[k][i] = c[i] + r[i] * W * sxk + (i == 1 ? H * syk : 0.0f);
        }
    }

    void hudCorners(const View &head, float aspect, float out[4][3])
    {
        const Settings &s = settings();
        const float yaw = yawOf(head.quat), pitch = pitchOf(head.quat);
        const float f[3] = {-std::sin(yaw) * std::cos(pitch), std::sin(pitch), -std::cos(yaw) * std::cos(pitch)};
        const float r[3] = {std::cos(yaw), 0.0f, -std::sin(yaw)};
        const float u[3] = {r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]};
        const float D = s.hudDistance, H = 2.0f * D * std::tan(s.hudFovDeg * 0.5f * static_cast<float>(kPi) / 180.0f), W = H / aspect;
        for (int k = 0; k < 4; ++k)
        {
            const float sxk = (k & 1) ? 0.5f : -0.5f, syk = (k & 2) ? -0.5f : 0.5f;
            for (int i = 0; i < 3; ++i)
                out[k][i] = head.pos[i] + f[i] * D + r[i] * W * sxk + u[i] * H * syk;
        }
    }

    // ---------------------------------------------------------------- OpenXR
    namespace
    {
#define SVR_XR_FUNCS(X)                                                                                                     \
    X(xrDestroyInstance) X(xrGetInstanceProperties)                                                                         \
    X(xrGetSystem) X(xrGetSystemProperties) X(xrCreateSession) X(xrDestroySession) X(xrCreateReferenceSpace)                \
    X(xrDestroySpace) X(xrEnumerateSwapchainFormats) X(xrEnumerateViewConfigurationViews) X(xrCreateSwapchain)               \
    X(xrDestroySwapchain) X(xrEnumerateSwapchainImages) X(xrAcquireSwapchainImage) X(xrWaitSwapchainImage)                   \
    X(xrReleaseSwapchainImage) X(xrPollEvent) X(xrBeginSession) X(xrEndSession) X(xrRequestExitSession) X(xrWaitFrame)       \
    X(xrBeginFrame) X(xrEndFrame) X(xrLocateViews) X(xrResultToString) X(xrStringToPath) X(xrPathToString)                   \
    X(xrCreateActionSet) X(xrDestroyActionSet) X(xrCreateAction) X(xrSuggestInteractionProfileBindings)                     \
    X(xrAttachSessionActionSets) X(xrSyncActions) X(xrGetActionStateBoolean) X(xrGetActionStateFloat)                       \
    X(xrGetActionStateVector2f) X(xrApplyHapticFeedback) X(xrGetCurrentInteractionProfile) X(xrCreateActionSpace) X(xrLocateSpace)

        struct Api
        {
            PFN_xrGetInstanceProcAddr gipa = nullptr;
            PFN_xrEnumerateInstanceExtensionProperties xrEnumerateInstanceExtensionProperties = nullptr;
            PFN_xrCreateInstance xrCreateInstance = nullptr;
#define X(name) PFN_##name name = nullptr;
            SVR_XR_FUNCS(X)
#undef X
            PFN_xrGetOpenGLGraphicsRequirementsKHR glReq = nullptr;
            PFN_xrEnumerateDisplayRefreshRatesFB enumRates = nullptr;
            PFN_xrGetDisplayRefreshRateFB getRate = nullptr;
            PFN_xrRequestDisplayRefreshRateFB requestRate = nullptr;
        } a;

        struct Chain
        {
            XrSwapchain chain = XR_NULL_HANDLE;
            std::vector<uint32_t> images;
            uint32_t index = 0;
            bool acquired = false;
        };

        struct Actions
        {
            XrActionSet set = XR_NULL_HANDLE;
            XrPath hands[2] = {XR_NULL_PATH, XR_NULL_PATH};
            XrAction stick = XR_NULL_HANDLE, stickClick = XR_NULL_HANDLE, grip = XR_NULL_HANDLE, trigger = XR_NULL_HANDLE, haptic = XR_NULL_HANDLE;
            XrAction a = XR_NULL_HANDLE, b = XR_NULL_HANDLE, x = XR_NULL_HANDLE, y = XR_NULL_HANDLE, menu = XR_NULL_HANDLE;
            XrAction pose = XR_NULL_HANDLE; // the grip poses: Wander's hands (milestone 3)
            XrSpace handSpace[2] = {XR_NULL_HANDLE, XR_NULL_HANDLE};
            bool attached = false;
            double attachedAt = -1;
            bool profilesLogged = false;
        } g_act;

        struct Host
        {
            XrInstance instance = XR_NULL_HANDLE;
            XrSystemId system = XR_NULL_SYSTEM_ID;
            XrSession session = XR_NULL_HANDLE;
            XrSpace local = XR_NULL_HANDLE;
            XrSpace stage = XR_NULL_HANDLE; // the room's floor, when the runtime has one: the player's height
            std::atomic<int> state{XR_SESSION_STATE_UNKNOWN};
            std::atomic<bool> running{false}, quit{false}, exists{false};
            bool fake = false; // a forced run without a headset: no OpenXR at all
            bool hasRefresh = false;
            Chain eyes[2];
            uint32_t w = 0, h = 0;
            int64_t format = 0;
            // recentre: the play space = yaw(-yaw0) (local - origin)
            float yaw0 = 0, origin[3] = {0, 0, 0};
            // (the runtime's own recentre: the head's local pose of the last frame, to see the space change under it)
            bool prevHave = false, systemPending = false;
            float prevYaw = 0, prevP[3] = {0, 0, 0};
            double prevAt = -1, systemAt = -1, jumpAt = -1;
            unsigned jumps = 0;
            // (HEAD_LOCK lean)
            double leashSince = -1, leashLast = -1, leashGlideLeft = 0, leashFar = 0, leashFarKept = 0;
            unsigned long long leashBacks = 0, leashLeans = 0;
            bool leashOut = false;
            bool recentrePending = true;
            std::atomic<bool> recentreRequest{false};
            double focusedSince = -1;
            bool focused = false;
            uint64_t index = 0;
            double t0 = -1, nextFake = 0;
            // [vr-perf]
            double perfSince = 0;
            uint64_t frames = 0, missed = 0, submitted = 0, fresh = 0, gpuN = 0, draws = 0, culled = 0, reused = 0;
            uint32_t drawnW = 0, drawnH = 0, meshes = 0, textures = 0;
            double flatS = 0, hudS = 0, eyesS = 0, finishS = 0;
            double waitS = 0, gpuS = 0, eyeCpuS = 0, eyeCpuMax = 0;
            double periodMs = 0;
            int64_t lastDisplay = 0;
            uint64_t scenes[3] = {};
            bool safety = false;
        } x;

        bool ok(XrResult r, const char *what)
        {
            if (XR_SUCCEEDED(r))
                return true;
            char name[XR_MAX_RESULT_STRING_SIZE] = {};
            if (!x.instance || !a.xrResultToString || XR_FAILED(a.xrResultToString(x.instance, r, name)))
                std::snprintf(name, sizeof(name), "%d", static_cast<int>(r));
            std::fprintf(stderr, "[openxr] %s failed: %s\n", what, name);
            return false;
        }

        bool loadRuntime()
        {
            std::string how;
            a.gipa = xr_loader::load(how);
            std::fprintf(stderr, "[openxr] %s\n", how.c_str());
            if (!a.gipa)
                return false;
            a.gipa(XR_NULL_HANDLE, "xrEnumerateInstanceExtensionProperties", reinterpret_cast<PFN_xrVoidFunction *>(&a.xrEnumerateInstanceExtensionProperties));
            a.gipa(XR_NULL_HANDLE, "xrCreateInstance", reinterpret_cast<PFN_xrVoidFunction *>(&a.xrCreateInstance));
            return a.xrEnumerateInstanceExtensionProperties && a.xrCreateInstance;
        }

        bool loadFunctions()
        {
            bool all = true;
#define X(name) all &= XR_SUCCEEDED(a.gipa(x.instance, #name, reinterpret_cast<PFN_xrVoidFunction *>(&a.name))) && a.name != nullptr;
            SVR_XR_FUNCS(X)
#undef X
            a.gipa(x.instance, "xrGetOpenGLGraphicsRequirementsKHR", reinterpret_cast<PFN_xrVoidFunction *>(&a.glReq));
            if (x.hasRefresh)
            {
                a.gipa(x.instance, "xrEnumerateDisplayRefreshRatesFB", reinterpret_cast<PFN_xrVoidFunction *>(&a.enumRates));
                a.gipa(x.instance, "xrGetDisplayRefreshRateFB", reinterpret_cast<PFN_xrVoidFunction *>(&a.getRate));
                a.gipa(x.instance, "xrRequestDisplayRefreshRateFB", reinterpret_cast<PFN_xrVoidFunction *>(&a.requestRate));
            }
            return all && a.glReq;
        }

        XrPath toPath(const char *s)
        {
            XrPath p = XR_NULL_PATH;
            a.xrStringToPath(x.instance, s, &p);
            return p;
        }

        bool makeAction(XrAction &out, const char *name, const char *loc, XrActionType type, bool hands)
        {
            XrActionCreateInfo ci{XR_TYPE_ACTION_CREATE_INFO};
            ci.actionType = type;
            std::snprintf(ci.actionName, sizeof(ci.actionName), "%s", name);
            std::snprintf(ci.localizedActionName, sizeof(ci.localizedActionName), "%s", loc);
            if (hands)
            {
                ci.countSubactionPaths = 2;
                ci.subactionPaths = g_act.hands;
            }
            return ok(a.xrCreateAction(g_act.set, &ci, &out), name);
        }

        // The Touch controllers as a PS2 pad, for milestone 1 only (milestones 3 to 6 replace buttons with hands):
        //   right A, B = Cross, Circle; left X, Y = Square, Triangle; grips = L1, R1 (R1 is the game's grab);
        //   triggers = L2, R2; sticks = sticks; stick clicks = D-pad left (left) and right (right): the weapon switch;
        //   left Menu, short press = Start; held 1 s = recentre.
        bool makeActions()
        {
            XrActionSetCreateInfo si{XR_TYPE_ACTION_SET_CREATE_INFO};
            std::snprintf(si.actionSetName, sizeof(si.actionSetName), "gamepad");
            std::snprintf(si.localizedActionSetName, sizeof(si.localizedActionSetName), "Gamepad");
            if (!ok(a.xrCreateActionSet(x.instance, &si, &g_act.set), "xrCreateActionSet"))
                return false;
            g_act.hands[0] = toPath("/user/hand/left");
            g_act.hands[1] = toPath("/user/hand/right");
            const XrActionType B = XR_ACTION_TYPE_BOOLEAN_INPUT, F = XR_ACTION_TYPE_FLOAT_INPUT, V = XR_ACTION_TYPE_VECTOR2F_INPUT;
            const bool made = makeAction(g_act.stick, "stick", "Sticks", V, true) && makeAction(g_act.stickClick, "stick_click", "Stick Clicks (Weapon Switch)", B, true) &&
                              makeAction(g_act.grip, "grip", "Grips (L1, R1)", F, true) && makeAction(g_act.trigger, "trigger", "Triggers (L2, R2)", F, true) &&
                              makeAction(g_act.haptic, "rumble", "Rumble", XR_ACTION_TYPE_VIBRATION_OUTPUT, true) &&
                              makeAction(g_act.a, "cross", "Cross", B, false) && makeAction(g_act.b, "circle", "Circle", B, false) &&
                              makeAction(g_act.x, "square", "Square", B, false) && makeAction(g_act.y, "triangle", "Triangle", B, false) &&
                              makeAction(g_act.menu, "start", "Start (Hold to Recentre)", B, false) &&
                              makeAction(g_act.pose, "grip_pose", "Hand Poses", XR_ACTION_TYPE_POSE_INPUT, true);
            if (!made)
            {
                std::fprintf(stderr, "[openxr] controller actions unavailable (an action wasn't made)\n");
                return false;
            }
            const std::vector<std::pair<XrAction, const char *>> binds = {
                {g_act.stick, "/user/hand/left/input/thumbstick"},            {g_act.stick, "/user/hand/right/input/thumbstick"},
                {g_act.stickClick, "/user/hand/left/input/thumbstick/click"}, {g_act.stickClick, "/user/hand/right/input/thumbstick/click"},
                {g_act.grip, "/user/hand/left/input/squeeze/value"},          {g_act.grip, "/user/hand/right/input/squeeze/value"},
                {g_act.trigger, "/user/hand/left/input/trigger/value"},       {g_act.trigger, "/user/hand/right/input/trigger/value"},
                {g_act.haptic, "/user/hand/left/output/haptic"},              {g_act.haptic, "/user/hand/right/output/haptic"},
                {g_act.a, "/user/hand/right/input/a/click"},                  {g_act.b, "/user/hand/right/input/b/click"},
                {g_act.x, "/user/hand/left/input/x/click"},                   {g_act.y, "/user/hand/left/input/y/click"},
                {g_act.menu, "/user/hand/left/input/menu/click"},
                {g_act.pose, "/user/hand/left/input/grip/pose"},              {g_act.pose, "/user/hand/right/input/grip/pose"},
            };
            std::vector<XrActionSuggestedBinding> list;
            for (const auto &[act, path] : binds)
                list.push_back({act, toPath(path)});
            XrInteractionProfileSuggestedBinding s{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
            s.interactionProfile = toPath("/interaction_profiles/oculus/touch_controller");
            s.suggestedBindings = list.data();
            s.countSuggestedBindings = static_cast<uint32_t>(list.size());
            if (!ok(a.xrSuggestInteractionProfileBindings(x.instance, &s), "suggesting the Touch controller bindings"))
            {
                std::fprintf(stderr, "[openxr] controller actions unavailable (the Touch profile was refused)\n");
                return false;
            }
            std::fprintf(stderr, "[openxr] Touch controller bindings suggested (%zu)\n", list.size());
            for (int h = 0; h < 2; ++h)
            {
                XrActionSpaceCreateInfo ci{XR_TYPE_ACTION_SPACE_CREATE_INFO};
                ci.action = g_act.pose;
                ci.subactionPath = g_act.hands[h];
                ci.poseInActionSpace.orientation.w = 1.0f;
                if (!ok(a.xrCreateActionSpace(x.session, &ci, &g_act.handSpace[h]), "xrCreateActionSpace (a hand)"))
                    g_act.handSpace[h] = XR_NULL_HANDLE;
            }
            return true;
        }

        void logProfiles(const char *why)
        {
            if (!g_act.attached)
                return;
            std::string line;
            for (int h = 0; h < 2; ++h)
            {
                XrInteractionProfileState st{XR_TYPE_INTERACTION_PROFILE_STATE};
                char name[XR_MAX_PATH_LENGTH] = "none";
                uint32_t n = 0;
                const XrResult r = a.xrGetCurrentInteractionProfile(x.session, g_act.hands[h], &st);
                if (XR_FAILED(r))
                    std::snprintf(name, sizeof(name), "error %d", static_cast<int>(r));
                else if (st.interactionProfile != XR_NULL_PATH)
                    a.xrPathToString(x.instance, st.interactionProfile, sizeof(name), &n, name);
                line += h == 0 ? " left " : ", right ";
                line += name;
            }
            std::fprintf(stderr, "[openxr] active interaction profile (%s):%s\n", why, line.c_str());
        }

        // ---- the pad (eye thread writes, input thread reads) ----
        std::mutex g_padMutex;
        uint32_t g_padButtons = 0;
        float g_padAxes[4] = {};
        bool g_padLive = false;
        struct PadLoop
        {
            bool live = false;
            uint32_t armed = 0;
            uint32_t last = 0;
            int logged = 0;
            double menuSince = -1, startUntil = -1;
            bool menuFired = false;
            bool triggers[2] = {}, grips[2] = {};
            float trigger[2] = {};
            float grip[2] = {}; // the squeezes as read (for the hands)
        } g_pl;
        Hand g_handsNow[2]; // eye thread: this frame's hands and head, for the holsters
        View g_headNow;

        // (vr_menu.inc, further down)
        bool menuIsOpen();
        bool menuFailed();
        void menuSet(bool open, const char *why);
        void menuPad(uint32_t &b, float axes[4], bool aBtn, bool bBtn, double now);
        void haptic(int hand, float amplitude, double seconds)
        {
            if (!g_act.attached || !g_act.haptic)
                return;
            XrHapticVibration v{XR_TYPE_HAPTIC_VIBRATION};
            v.amplitude = amplitude;
            v.duration = static_cast<XrDuration>(seconds * 1e9);
            v.frequency = XR_FREQUENCY_UNSPECIFIED;
            XrHapticActionInfo hi{XR_TYPE_HAPTIC_ACTION_INFO};
            hi.action = g_act.haptic;
            hi.subactionPath = g_act.hands[hand];
            a.xrApplyHapticFeedback(x.session, &hi, reinterpret_cast<const XrHapticBaseHeader *>(&v));
        }

        // ---- holsters (eye thread) ----
        // Two places on his body under the head: behind either shoulder (the sword: reach over your shoulder, squeeze,
        // pull it out) and at the left hip (the bow). A hand that comes into one gets a short buzz; a squeeze of its
        // grip that starts there is handed to the game thread (takeHolsterGrab) and is not the game's grab (R1) until
        // it is let go. A grip that came in already squeezed does nothing (counted as refused): the user minds
        // gestures that fire by accident. The zones hang on the body's turn (setBodyYaw), not the head's: looking down
        // at the hip does not move it. A controller the headset loses sight of behind the head keeps its place there
        // for 0.8 s. After Disonomouss/RDRVR's holsters (MIT; src/interaction/holster.cpp: zones with an entry buzz,
        // press 0.6, release 0.4, 3 cm of hysteresis), dariulone/cyberpunk-vr-port's (MIT: a back zone that must beat
        // the hips, a cooldown, an untracked hand never fires on old data) and Vivecraft's backpack (LGPL, the idea
        // only: behind the head's plane, near its height). No code is copied.
        struct Holsters
        {
            int zone[2] = {0, 0}; // 0 none, 1 the left hip, 2 behind a shoulder
            bool armed[2] = {false, false}, taken[2] = {false, false};
            double lastSeen[2] = {-10, -10}, lastGrab = -10;
            bool down[2] = {false, false};
            int toldFree = 0;
            uint64_t toldClimb = 0; // (hands in a holster's place while he held on: no weapon)
            bool climbIn[2] = {false, false};
            uint64_t entered = 0, grabs = 0, refused = 0, told = 0;
        } g_hol;
        void holsterStep(const View &head, const Hand hands[2], const float grip[2], double now)
        {
            const Settings &s = settings();
            const bool on = s.holsters && s.hands && g_fpActive.load(std::memory_order_relaxed);
            const float yaw = g_bodyYawSet.load(std::memory_order_relaxed) ? g_bodyYaw.load(std::memory_order_relaxed) : yawOf(head.quat);
            const float c = std::cos(yaw), sn = std::sin(yaw);
            for (int h = 0; h < 2; ++h)
            {
                int zone = 0;
                if (on && hands[h].valid)
                {
                    g_hol.lastSeen[h] = now;
                    // the hand from the head, in the body's own level frame: right, up, back
                    const float d[3] = {hands[h].pos[0] - head.pos[0], hands[h].pos[1] - head.pos[1], hands[h].pos[2] - head.pos[2]};
                    const float lx = d[0] * c - d[2] * sn, ly = d[1], lz = d[0] * sn + d[2] * c, k = s.holsterSize;
                    const float in = g_hol.zone[h] == 2 ? 0.03f : 0.0f, hip = (0.19f * k + (g_hol.zone[h] == 1 ? 0.03f : 0.0f));
                    // behind a shoulder: behind the head itself (the eyes are some 9 cm ahead of its middle: a hand beside
                    // an ear, where one reaches up to hold on, is not there), from the shoulders' height to a little over the head
                    const bool back = lz > 0.11f / k - in && lz < 0.50f * k + in && std::fabs(lx) < 0.33f * k + in && ly > -0.25f * k - in && ly < 0.28f * k + in;
                    const float e[3] = {lx + 0.22f, ly + 0.62f, lz - 0.02f};
                    zone = back ? 2 : e[0] * e[0] + e[1] * e[1] + e[2] * e[2] < hip * hip ? 1 : 0;
                }
                else if (on && g_hol.zone[h] == 2 && now - g_hol.lastSeen[h] < 0.8)
                    zone = 2; // lost from sight behind the head: still there for a moment
                if (g_handTaken[h].load(std::memory_order_relaxed))
                    zone = 0; // (the string hand at the bow: its squeeze is the string's)
                // (CLIMB_LOW: a hand reached down near the floor - to the fur at his feet - is not at the hip, though the
                // hip zone hangs from the head and comes down with it when the player squats)
                if (zone == 1 && s.climbHands && s.climbLow > 0.0f)
                    if (const float fl = handOverFloor(h); fl >= 0.0f && fl < s.climbLow)
                    {
                        static uint64_t toldLow = 0;
                        if (g_hol.zone[h] != 0 && ++toldLow <= 40u)
                            std::fprintf(stderr, "[vr-hands] %s hand reached down %.2f m over the floor: no bow from the hip there (%llu such)\n", h ? "right" : "left", fl,
                                         static_cast<unsigned long long>(toldLow));
                        zone = 0;
                    }
                if (s.holstersClimbOff && zone == 1 && g_holdingOn.load(std::memory_order_relaxed))
                {
                    // (holding on: a squeeze by the hip is a grab, never the bow. The sword behind the shoulder stays: in
                    // play on 2026-12-20 it was drawn while he held on, to stab, at game frame 11528)
                    if (!g_hol.climbIn[h] && ++g_hol.toldClimb <= 40u)
                        std::fprintf(stderr, "[vr-hands] %s hand at the hip while he holds on: no bow from it (%llu such)\n", h ? "right" : "left",
                                     static_cast<unsigned long long>(g_hol.toldClimb));
                    g_hol.climbIn[h] = true;
                    zone = 0;
                }
                else
                    g_hol.climbIn[h] = false;
                if (zone != g_hol.zone[h])
                {
                    g_hol.zone[h] = zone;
                    if (zone)
                    {
                        ++g_hol.entered;
                        haptic(h, 0.35f, 0.03);
                        g_hol.armed[h] = grip[h] < 0.4f;
                        if (!g_hol.armed[h])
                            ++g_hol.refused; // it came in squeezed
                    }
                }
                g_inHolster[h].store(zone != 0, std::memory_order_relaxed);
                if (zone)
                {
                    if (grip[h] < 0.4f)
                        g_hol.armed[h] = true;
                    else if (g_hol.armed[h] && grip[h] > 0.6f && !g_hol.taken[h] && now - g_hol.lastGrab > 0.6)
                    {
                        g_hol.armed[h] = false;
                        g_hol.taken[h] = true;
                        g_hol.lastGrab = now;
                        ++g_hol.grabs;
                        g_holsterGrab.store(zone + 16 * h);
                        haptic(h, 0.7f, 0.06);
                        if (g_hol.told < 60 && ++g_hol.told)
                            std::fprintf(stderr, "[vr-hands] %s hand squeezed %s (hands in a zone %llu times, squeezes taken %llu, refused %llu)\n",
                                         h ? "right" : "left", zone == 1 ? "at the left hip" : "behind the shoulder", static_cast<unsigned long long>(g_hol.entered),
                                         static_cast<unsigned long long>(g_hol.grabs), static_cast<unsigned long long>(g_hol.refused));
                    }
                }
                if (g_hol.taken[h] && grip[h] < 0.35f)
                    g_hol.taken[h] = false;
                // (for tuning the zones from one session: where a squeeze began that was at no holster)
                const bool down = grip[h] > 0.6f;
                if (on && hands[h].valid && down && !g_hol.down[h] && zone == 0 && g_hol.toldFree < 80 && ++g_hol.toldFree)
                {
                    const float d[3] = {hands[h].pos[0] - head.pos[0], hands[h].pos[1] - head.pos[1], hands[h].pos[2] - head.pos[2]};
                    std::fprintf(stderr, "[vr-hands] %s grip squeezed at no holster: the hand is %.2f right, %.2f up, %.2f behind the head (the body's own frame); the back zone "
                                         "begins %.2f behind, the hip zone is around -0.22 -0.62 0.02\n",
                                 h ? "right" : "left", d[0] * c - d[2] * sn, d[1], d[0] * sn + d[2] * c, 0.11f / s.holsterSize);
                }
                g_hol.down[h] = down;
            }
        }

        // The scripted controllers (FAKE_HANDS, a session without a headset). "<x>,<y>,<z>": the right hand held there
        // (metres from the play space's origin: right, up, back), the left one mirrored. "swing": the sword's gestures,
        // a 14 s round (see below). Anything else: a 24 s round: both ahead; the right one up before the face; both out
        // to the sides; the right one behind its shoulder, where it squeezes; the right one across to the left hip,
        // where it squeezes; then the left one to the left hip, squeezing as it arrives (a squeeze that must be
        // refused) and again once it is there.
        // FAKE_HANDS_YAW=<degrees>: the scripted hands turned that far to the left about the play space's origin, as
        // those of a player who turned on the spot (with DIAG_YAW the same: head, body and hands turned together).
        void fakeTurn(Hand hands[2])
        {
            // SOTC_VR_FAKE_JITTER=<m>: a real hand's tremble on both scripted hands (three sines, 2.3 to 4.1 Hz)
            static const float jitter = envF("SOTC_VR_FAKE_JITTER", 0.0f);
            if (jitter > 0.0f)
            {
                const double t = nowS();
                for (int i = 0; i < 2; ++i)
                {
                    hands[i].pos[0] += jitter * static_cast<float>(std::sin(t * 14.5 + i * 1.7));
                    hands[i].pos[1] += jitter * static_cast<float>(std::sin(t * 19.9 + i * 0.6));
                    hands[i].pos[2] += jitter * static_cast<float>(std::sin(t * 25.8 + i * 2.9));
                }
            }
            const float yaw = envF("SOTC_VR_FAKE_HANDS_YAW", 0.0f) * static_cast<float>(kPi / 180.0);
            if (yaw == 0.0f)
                return;
            const float c = std::cos(yaw), s = std::sin(yaw), h = std::sin(yaw * 0.5f), w = std::cos(yaw * 0.5f);
            for (int i = 0; i < 2; ++i)
            {
                const float x = hands[i].pos[0], z = hands[i].pos[2], *q = hands[i].quat;
                hands[i].pos[0] = x * c + z * s, hands[i].pos[2] = -x * s + z * c;
                const float r[4] = {w * q[0] + h * q[2], w * q[1] + h * q[3], w * q[2] - h * q[0], w * q[3] - h * q[1]};
                std::memcpy(hands[i].quat, r, sizeof(r));
            }
        }
        void fakeHands(double t, Hand hands[2], float grip[2])
        {
            static const float key[6][2][3] = {{{-0.20f, -0.30f, -0.35f}, {0.20f, -0.30f, -0.35f}}, {{-0.20f, -0.30f, -0.35f}, {0.10f, -0.02f, -0.42f}},
                                               {{-0.50f, -0.12f, -0.12f}, {0.50f, -0.12f, -0.12f}}, {{-0.20f, -0.30f, -0.35f}, {0.16f, -0.06f, 0.16f}},
                                               {{-0.20f, -0.30f, -0.35f}, {-0.20f, -0.60f, 0.00f}}, {{-0.22f, -0.62f, 0.02f}, {0.20f, -0.30f, -0.35f}}};
            float fixed[3];
            const char *v = env("SOTC_VR_FAKE_HANDS");
            const bool still = v && std::sscanf(v, "%f,%f,%f", &fixed[0], &fixed[1], &fixed[2]) == 3;
            for (int h = 0; h < 2; ++h)
            {
                hands[h] = Hand{};
                hands[h].valid = true;
                hands[h].quat[0] = hands[h].quat[3] = 0.70710678f; // held as a handle stands in a hand: the hand points ahead
                grip[h] = 0.0f;
                // SOTC_VR_FAKE_ROLL=<degrees>: both wrists turned that far palm up (mirrored), or "sweep": -150 to 150 and back in 4 s
                static const char *const rollText = env("SOTC_VR_FAKE_ROLL");
                if (rollText)
                {
                    const double u = std::fabs(std::fmod(std::max(0.0, t), 4.0) - 2.0) / 2.0;
                    const double deg = std::strcmp(rollText, "sweep") == 0 ? 150.0 - 300.0 * u : std::atof(rollText);
                    const float r = static_cast<float>(deg * kPi / 360.0) * (h ? 1.0f : -1.0f), c = std::cos(r), s = std::sin(r), k = 0.70710678f;
                    // (the turn about the hand's own way, local -y, after the standing pose: q * (0 -s 0 c))
                    hands[h].quat[0] = k * c, hands[h].quat[1] = -k * s, hands[h].quat[2] = -k * s, hands[h].quat[3] = k * c;
                }
            }
            if (v && std::strcmp(v, "swing") == 0)
            {
                // The right hand, by the clock of a 14 s round:
                //   2.00 a slash down and across in 0.12 s (4 m/s)          -> one attack
                //   4.0  raised slowly before the head, held until 7.0      -> the sword raised (Circle held), then let go
                //   8.0  the left grip squeezed until 11.0 (holding on)
                //   8.5  raised (0.6 s)                                      -> the stab's charge (one Square)
                //   10.0 plunged in 0.12 s                                   -> the stab (one Square)
                //   11.6 a fast reach behind the shoulder in 0.15 s         -> no attack (a reach for the holster)
                //   12.4 back ahead, slowly                                 -> no attack
                struct Key { double at; float p[3]; };
                static const Key path[] = {{0.0, {0.20f, -0.30f, -0.35f}},  {2.0, {0.20f, -0.30f, -0.35f}},  {2.12, {-0.25f, -0.45f, -0.45f}}, {3.0, {-0.25f, -0.45f, -0.45f}},
                                           {3.6, {0.20f, -0.30f, -0.35f}},  {4.0, {0.20f, -0.30f, -0.35f}},  {4.6, {0.20f, 0.12f, -0.30f}},    {7.0, {0.20f, 0.12f, -0.30f}},
                                           {7.6, {0.20f, -0.30f, -0.35f}},  {8.5, {0.20f, -0.30f, -0.35f}},  {9.1, {0.20f, 0.12f, -0.30f}},    {10.0, {0.20f, 0.12f, -0.30f}},
                                           {10.12, {0.20f, -0.40f, -0.35f}}, {10.8, {0.20f, -0.40f, -0.35f}}, {11.2, {0.20f, -0.30f, -0.35f}},  {11.6, {0.20f, -0.30f, -0.35f}},
                                           {11.75, {0.16f, -0.06f, 0.16f}}, {12.4, {0.16f, -0.06f, 0.16f}},  {13.2, {0.20f, -0.30f, -0.35f}}, {14.0, {0.20f, -0.30f, -0.35f}}};
                const double c = std::fmod(std::max(0.0, t), 14.0);
                size_t k = 0;
                while (k + 2 < sizeof(path) / sizeof(path[0]) && c >= path[k + 1].at)
                    ++k;
                const float u = static_cast<float>(std::clamp((c - path[k].at) / (path[k + 1].at - path[k].at), 0.0, 1.0));
                for (int i = 0; i < 3; ++i)
                {
                    hands[1].pos[i] = path[k].p[i] + (path[k + 1].p[i] - path[k].p[i]) * u;
                    hands[0].pos[i] = key[0][0][i];
                }
                grip[0] = c >= 8.0 && c < 11.0 ? 1.0f : 0.0f;
                hands[0].grip = grip[0];
                fakeTurn(hands);
                return;
            }
            if (v && std::strcmp(v, "light") == 0)
            {
                // The sword held up over the eyes from 4 s on, its blade ahead (SOTC_VR_FAKE_BLADE=<degrees up>), sweeping
                // from 90 degrees left to 90 right and back in 10 s.
                static const float up = envF("SOTC_VR_FAKE_BLADE", 10.0f) * static_cast<float>(kPi / 360.0);
                // (SOTC_VR_FAKE_LIGHT_LOW=1: the hand stays low and the left trigger, the action button, is held instead)
                static const bool low = env("SOTC_VR_FAKE_LIGHT_LOW") != nullptr;
                const float at[3] = {0.20f, t > 4.0 && !low ? 0.12f : -0.30f, -0.35f};
                hands[0].trigger = low && t > 4.0 ? 1.0f : 0.0f;
                const double u = std::fabs(std::fmod(std::max(0.0, t - 4.0), 10.0) - 5.0) / 5.0;
                const float y = static_cast<float>((2.0 * u - 1.0) * kPi * 0.25), sy = std::sin(y), cy = std::cos(y), sp = std::sin(up), cp = std::cos(up);
                const float q[4] = {cy * sp, sy * cp, -sy * sp, cy * cp};
                for (int i = 0; i < 3; ++i)
                    hands[1].pos[i] = at[i], hands[0].pos[i] = key[0][0][i];
                std::memcpy(hands[1].quat, q, sizeof(q));
                return;
            }
            if (v && std::strcmp(v, "climb") == 0)
            {
                // Hand over hand, a 4 s round, each hand in turn (the right one 2 s after the left): up and out ahead,
                // the grip squeezed there, pulled down 35 cm in 0.6 s, held, let go once the other hand has taken hold.
                // SOTC_VR_FAKE_CLIMB=<x>,<y>: the pull's way (0,-1 down: the default; 1,0 to the right; 0,1 up).
                // SOTC_VR_FAKE_CLIMB_Z: toward the body (1) or away (-1) as well; SOTC_VR_FAKE_CLIMB_ALT=<s>: the way turned
                // round every so many seconds (he goes out and comes back, and meets no edge).
                static const float way0[3] = {envF("SOTC_VR_FAKE_CLIMB_X", 0.0f), envF("SOTC_VR_FAKE_CLIMB_Y", -1.0f), envF("SOTC_VR_FAKE_CLIMB_Z", 0.0f)};
                static const float alt = envF("SOTC_VR_FAKE_CLIMB_ALT", 0.0f);
                const float turn = alt > 0.0f && static_cast<long long>(std::max(0.0, t) / alt) % 2 == 1 ? -1.0f : 1.0f;
                const float way[3] = {way0[0] * turn, way0[1] * turn, way0[2] * turn};
                for (int h = 0; h < 2; ++h)
                {
                    const double c = std::fmod(std::max(0.0, t) + (h == 0 ? 0.0 : 2.0), 4.0);
                    // SOTC_VR_FAKE_CLIMB_GAP=<s>: each hand lets go that long BEFORE the other closes (a sloppy swap),
                    // and starts back up as it opens. Without it the hands overlap by 0.4 s.
                    static const float gap = envF("SOTC_VR_FAKE_CLIMB_GAP", -0.4f);
                    // SOTC_VR_FAKE_CLIMB_QUICK=1: held to 3.6 s, then up in 0.25 s and closed 0.35 s after that, as players reach
                    static const bool quick = env("SOTC_VR_FAKE_CLIMB_QUICK") != nullptr;
                    const double end = quick ? 3.6 : 2.2 - gap, back = quick ? 3.6 : gap > -0.4f ? end : 2.4, rise = quick ? 0.25 : 0.6;
                    const float u = static_cast<float>(c < 0.6 ? 0.0 : c < 1.2 ? (c - 0.6) / 0.6 : c < back ? 1.0 : c < back + rise ? 1.0 - (c - back) / rise : 0.0);
                    hands[h].pos[0] = (h == 0 ? -0.20f : 0.20f) + way[0] * 0.35f * u;
                    hands[h].pos[1] = 0.05f + way[1] * 0.35f * u;
                    hands[h].pos[2] = -0.40f + way[2] * 0.35f * u;
                    grip[h] = c >= 0.2 && c < end ? 1.0f : 0.0f;
                    hands[h].grip = grip[h];
                }
                fakeTurn(hands);
                return;
            }
            if (v && std::strcmp(v, "touch") == 0)
            {
                // Both hands held up ahead, open; closed FAKE_LATE_GAP seconds after he touches the colossus, for 3 s (a gap of 9: never)
                static const double gap = envF("SOTC_VR_FAKE_LATE_GAP", 0.1f);
                const double since = nowS() - g_testTouchAt.load();
                for (int h = 0; h < 2; ++h)
                {
                    hands[h].pos[0] = h ? 0.2f : -0.2f, hands[h].pos[1] = 0.2f, hands[h].pos[2] = -0.45f;
                    grip[h] = hands[h].grip = g_testTouchAt.load() > 0.0 && gap < 5.0 && since >= gap && since < gap + 3.0 ? 1.0f : 0.0f;
                }
                fakeTurn(hands);
                return;
            }
            if (v && std::strcmp(v, "late") == 0)
            {
                // Both hands held up ahead, closed; from FAKE_LATE_FROM on opened for FAKE_LATE_GAP seconds every 5 s
                static const double from = envF("SOTC_VR_FAKE_LATE_FROM", 4.0f), gap = envF("SOTC_VR_FAKE_LATE_GAP", 0.5f);
                for (int h = 0; h < 2; ++h)
                {
                    hands[h].pos[0] = h ? 0.2f : -0.2f, hands[h].pos[1] = 0.2f, hands[h].pos[2] = -0.45f;
                    grip[h] = hands[h].grip = t >= from && std::fmod(t - from, 5.0) < gap ? 0.0f : 1.0f;
                }
                fakeTurn(hands);
                return;
            }
            if (v && std::strcmp(v, "holster") == 0)
            {
                // (tests: reaches for the holsters, open, then squeezed there: an 8 s round - the left hand to the left
                // hip at 1 s, the right hand behind the right shoulder at 5 s; each goes in open in 0.5 s, is squeezed
                // 0.5 s, comes back in 0.5 s)
                const double c = std::fmod(std::max(0.0, t), 8.0);
                static const float rest[2][3] = {{-0.20f, -0.30f, -0.35f}, {0.20f, -0.30f, -0.35f}}, at[2][3] = {{-0.22f, -0.60f, 0.02f}, {0.15f, 0.10f, 0.25f}};
                for (int h = 0; h < 2; ++h)
                {
                    const double s0 = h == 0 ? 1.0 : 5.0, r = c - s0;
                    const float u = static_cast<float>(r < 0.0 ? 0.0 : r < 0.5 ? r / 0.5 : r < 1.0 ? 1.0 : r < 1.5 ? 1.0 - (r - 1.0) / 0.5 : 0.0);
                    for (int i = 0; i < 3; ++i)
                        hands[h].pos[i] = rest[h][i] + (at[h][i] - rest[h][i]) * u;
                    grip[h] = r >= 0.5 && r < 1.0 ? 1.0f : 0.0f;
                    hands[h].grip = grip[h];
                }
                fakeTurn(hands);
                return;
            }
            if (v && std::strcmp(v, "stab") == 0)
            {
                // The left hand holds on (out ahead, squeezed all the time). The right hand, a 6 s round: raised in
                // 0.5 s at 1.0, held up, plunged 45 cm in 0.12 s at 3.5, back to rest.
                struct Key { double at; float p[3]; };
                static const Key path[] = {{0.0, {0.20f, -0.30f, -0.35f}}, {1.0, {0.20f, -0.30f, -0.35f}}, {1.5, {0.20f, 0.12f, -0.30f}}, {3.5, {0.20f, 0.12f, -0.30f}},
                                           {3.62, {0.20f, -0.35f, -0.35f}}, {4.4, {0.20f, -0.35f, -0.35f}}, {5.0, {0.20f, -0.30f, -0.35f}}, {6.0, {0.20f, -0.30f, -0.35f}}};
                // (SOTC_VR_FAKE_STAB_UP=<s>: held up that long and not 2 s)
                double c = std::fmod(std::max(0.0, t), 6.0);
                if (const double up = std::clamp(static_cast<double>(envF("SOTC_VR_FAKE_STAB_UP", 2.0f)), 0.0, 2.0); c > 1.5 + up)
                    c = std::min(5.999, c + 2.0 - up);
                size_t k = 0;
                while (k + 2 < sizeof(path) / sizeof(path[0]) && c >= path[k + 1].at)
                    ++k;
                const float u = static_cast<float>(std::clamp((c - path[k].at) / (path[k + 1].at - path[k].at), 0.0, 1.0));
                for (int i = 0; i < 3; ++i)
                    hands[1].pos[i] = path[k].p[i] + (path[k + 1].p[i] - path[k].p[i]) * u;
                hands[0].pos[0] = -0.20f, hands[0].pos[1] = 0.05f, hands[0].pos[2] = -0.40f;
                grip[0] = 1.0f, hands[0].grip = 1.0f;
                // (the trigger held from before the raise to after the plunge; SOTC_VR_FAKE_STAB_TRIGGER=0: never)
                hands[1].trigger = envF("SOTC_VR_FAKE_STAB_TRIGGER", 1.0f) != 0.0f && c >= 0.8 && c < 4.2 ? 1.0f : 0.0f;
                fakeTurn(hands);
                return;
            }
            if (v && std::strcmp(v, "stabsmall") == 0)
            {
                // The left hand holds on. The right stays 22 cm under the eyes, a 3 s round (STAB_EASY): the trigger squeezed at 0.8,
                // and at 2.0 by turns a jab 17 cm down in 0.15 s, one 17 cm forward, or nothing; the trigger let go at 2.5.
                const double round = std::fmod(std::max(0.0, t), 9.0), c = std::fmod(round, 3.0);
                const int kind = static_cast<int>(round / 3.0);
                const float u = static_cast<float>(std::clamp((c - 2.0) / 0.15, 0.0, 1.0) - std::clamp((c - 2.6) / 0.3, 0.0, 1.0)) * 0.17f;
                hands[1].pos[0] = 0.22f, hands[1].pos[1] = -0.22f - (kind == 0 ? u : 0.0f), hands[1].pos[2] = -0.32f - (kind == 1 ? u : 0.0f);
                hands[0].pos[0] = -0.20f, hands[0].pos[1] = 0.05f, hands[0].pos[2] = -0.40f;
                grip[0] = 1.0f, hands[0].grip = 1.0f;
                hands[1].trigger = c >= 0.8 && c < 2.5 ? 1.0f : 0.0f;
                // (SOTC_VR_FAKE_STAB_GRAB=<s>: the grip closes that long after the trigger, a whole hand taking hold: no stab)
                if (const float grab = envF("SOTC_VR_FAKE_STAB_GRAB", 0.0f); grab > 0.0f && c >= 0.8 + grab && c < 2.5)
                    grip[1] = 1.0f, hands[1].grip = 1.0f;
                fakeTurn(hands);
                return;
            }
            if (v && std::strcmp(v, "stabsag") == 0)
            {
                // The left hand holds on. The right, a 6 s round with the trigger held from 0.8 to 5.0: up 42 cm in 0.4 s at 1.0, sinks
                // 18 cm in 0.28 s at 1.9 (a raise that went too high), stays there, and is plunged 40 cm in 0.15 s at 4.2: one stab, at 4.2.
                struct Key { double at; float y; };
                static const Key path[] = {{0.0, -0.30f}, {1.0, -0.30f}, {1.4, 0.12f}, {1.9, 0.12f}, {2.18, -0.06f}, {4.2, -0.06f}, {4.35, -0.46f}, {5.0, -0.46f}, {5.5, -0.30f}, {6.0, -0.30f}};
                const double c = std::fmod(std::max(0.0, t), 6.0);
                size_t k = 0;
                while (k + 2 < sizeof(path) / sizeof(path[0]) && c >= path[k + 1].at)
                    ++k;
                const float u = static_cast<float>(std::clamp((c - path[k].at) / (path[k + 1].at - path[k].at), 0.0, 1.0));
                hands[1].pos[0] = 0.20f, hands[1].pos[1] = path[k].y + (path[k + 1].y - path[k].y) * u, hands[1].pos[2] = -0.33f;
                hands[0].pos[0] = -0.20f, hands[0].pos[1] = 0.05f, hands[0].pos[2] = -0.40f;
                grip[0] = 1.0f, hands[0].grip = 1.0f;
                hands[1].trigger = c >= 0.8 && c < 5.0 ? 1.0f : 0.0f;
                fakeTurn(hands);
                return;
            }
            if (v && std::strcmp(v, "stabfast") == 0)
            {
                // The left hand holds on. The right stabs without end as a player did at the fourth colossus: up in 0.25 s, held
                // 0.75 s, down 0.45 m in 0.2 s, 0.6 s below: a round of 1.8 s, against the colossus's own shakes.
                const double c = std::fmod(std::max(0.0, t), 1.8);
                const double u = c < 0.25 ? c / 0.25 : c < 1.0 ? 1.0 : c < 1.2 ? 1.0 - (c - 1.0) / 0.2 : 0.0;
                hands[1].pos[0] = 0.20f, hands[1].pos[1] = static_cast<float>(-0.33 + 0.45 * u), hands[1].pos[2] = -0.35f;
                hands[0].pos[0] = -0.20f, hands[0].pos[1] = 0.05f, hands[0].pos[2] = -0.40f;
                grip[0] = 1.0f, hands[0].grip = 1.0f;
                hands[1].trigger = envF("SOTC_VR_FAKE_STAB_TRIGGER", 1.0f) != 0.0f ? 1.0f : 0.0f;
                fakeTurn(hands);
                return;
            }
            if (v && (std::strcmp(v, "thrust") == 0 || std::strcmp(v, "thrusthip") == 0))
            {
                // The left hand holds on. The right, a 6 s round: pulled straight back in 0.5 s at 1.0, held there, thrust
                // forward in 0.15 s at 3.5. "thrusthip": it lies beside the hip already as the trigger is squeezed at 1.6.
                struct Key { double at; float p[3]; };
                static const bool hip = std::strcmp(v, "thrusthip") == 0;
                static const Key chest[] = {{0.0, {0.20f, -0.25f, -0.40f}}, {1.0, {0.20f, -0.25f, -0.40f}}, {1.5, {0.25f, -0.28f, -0.02f}}, {3.5, {0.25f, -0.28f, -0.02f}},
                                            {3.65, {0.15f, -0.22f, -0.50f}}, {4.4, {0.15f, -0.22f, -0.50f}}, {5.0, {0.20f, -0.25f, -0.40f}}, {6.0, {0.20f, -0.25f, -0.40f}}},
                                 low[] = {{0.0, {0.20f, -0.50f, -0.35f}}, {0.8, {0.20f, -0.50f, -0.35f}}, {1.2, {0.24f, -0.58f, 0.05f}}, {3.5, {0.24f, -0.58f, 0.05f}},
                                          {3.65, {0.15f, -0.45f, -0.45f}}, {4.4, {0.15f, -0.45f, -0.45f}}, {5.0, {0.20f, -0.50f, -0.35f}}, {6.0, {0.20f, -0.50f, -0.35f}}};
                const Key *path = hip ? low : chest;
                const double c = std::fmod(std::max(0.0, t), 6.0);
                size_t k = 0;
                while (k + 2 < 8u && c >= path[k + 1].at)
                    ++k;
                const float u = static_cast<float>(std::clamp((c - path[k].at) / (path[k + 1].at - path[k].at), 0.0, 1.0));
                for (int i = 0; i < 3; ++i)
                    hands[1].pos[i] = path[k].p[i] + (path[k + 1].p[i] - path[k].p[i]) * u;
                hands[0].pos[0] = -0.20f, hands[0].pos[1] = 0.05f, hands[0].pos[2] = -0.40f;
                grip[0] = 1.0f, hands[0].grip = 1.0f;
                // (SOTC_VR_FAKE_STAB_TRIGGER=0: never squeezed; 2: let go again with the hand still back)
                const float trigger = envF("SOTC_VR_FAKE_STAB_TRIGGER", 1.0f);
                hands[1].trigger = trigger != 0.0f && c >= (hip ? 1.6 : 0.8) && c < (trigger == 2.0f ? 3.0 : 4.2) ? 1.0f : 0.0f;
                fakeTurn(hands);
                return;
            }
            if (v && std::strcmp(v, "wave") == 0)
            {
                // The burning stick waved to and fro before him: 3 s at rest, then 3 s of waving, 0.6 s to and fro, again and again
                const double c = std::fmod(std::max(0.0, t), 6.0);
                const float a = c < 3.0 ? 0.0f : static_cast<float>(std::sin((c - 3.0) * 2.0 * kPi / 0.6));
                hands[1].pos[0] = 0.10f + 0.40f * a, hands[1].pos[1] = -0.25f, hands[1].pos[2] = -0.45f;
                for (int i = 0; i < 3; ++i)
                    hands[0].pos[i] = key[0][0][i];
                fakeTurn(hands);
                return;
            }
            if (v && std::strcmp(v, "bigswing") == 0)
            {
                // Real arm swings, by the clock of an 8 s round (the right hand; the left rests):
                //   1.00 a wind-up over the shoulder in 0.20 s, and with no pause the stroke down and across in 0.25 s -> one attack, at the stroke
                //   4.00 the wind-up alone, held 1.2 s, the hand brought back slowly                                   -> no attack
                //   6.50 a rising cut from low on the left to high ahead on the right in 0.20 s                         -> one attack
                struct Key { double at; float p[3]; };
                static const Key path[] = {{0.0, {0.20f, -0.30f, -0.35f}},  {1.0, {0.20f, -0.30f, -0.35f}},  {1.2, {0.25f, 0.15f, 0.10f}},    {1.45, {-0.15f, -0.45f, -0.50f}},
                                           {2.0, {-0.15f, -0.45f, -0.50f}}, {2.8, {0.20f, -0.30f, -0.35f}},  {4.0, {0.20f, -0.30f, -0.35f}},  {4.2, {0.25f, 0.15f, 0.10f}},
                                           {5.4, {0.25f, 0.15f, 0.10f}},    {5.9, {-0.25f, -0.50f, -0.35f}}, {6.5, {-0.25f, -0.50f, -0.35f}}, {6.7, {0.30f, 0.05f, -0.55f}},
                                           {7.2, {0.30f, 0.05f, -0.55f}},   {8.0, {0.20f, -0.30f, -0.35f}}};
                const double c = std::fmod(std::max(0.0, t), 8.0);
                size_t k = 0;
                while (k + 2 < sizeof(path) / sizeof(path[0]) && c >= path[k + 1].at)
                    ++k;
                const float u = static_cast<float>(std::clamp((c - path[k].at) / (path[k + 1].at - path[k].at), 0.0, 1.0));
                for (int i = 0; i < 3; ++i)
                {
                    hands[1].pos[i] = path[k].p[i] + (path[k + 1].p[i] - path[k].p[i]) * u;
                    hands[0].pos[i] = key[0][0][i];
                }
                fakeTurn(hands);
                return;
            }
            if (v && std::strcmp(v, "bow") == 0)
            {
                // A 10 s round. The left hand holds the bow out ahead (every other round 15 cm higher). The right hand:
                //   1.5  to the bow hand (9 cm from it), the trigger squeezed at 2.2    -> the string taken (Square held)
                //   2.4  drawn back to the cheek in 0.6 s, held                          -> the game aims along the hands
                //   5.0  the trigger let go                                              -> the arrow
                //   6.5  the trigger squeezed for 0.5 s with the hand back at rest       -> refused: too far from the bow
                //   8.0  the grip squeezed at the bow hand, let go at 8.6                -> a second, quick arrow
                struct Key { double at; float p[3]; };
                static const Key path[] = {{0.0, {0.20f, -0.30f, -0.35f}},  {1.5, {0.20f, -0.30f, -0.35f}},  {2.0, {-0.10f, -0.15f, -0.42f}}, {2.4, {-0.10f, -0.15f, -0.42f}},
                                           {3.0, {0.05f, -0.12f, -0.05f}},  {5.2, {0.05f, -0.12f, -0.05f}},  {6.0, {0.20f, -0.30f, -0.35f}},  {7.2, {0.20f, -0.30f, -0.35f}},
                                           {7.8, {-0.10f, -0.15f, -0.42f}}, {8.1, {-0.10f, -0.15f, -0.42f}}, {8.5, {0.00f, -0.13f, -0.20f}},  {8.8, {0.00f, -0.13f, -0.20f}},
                                           {9.5, {0.20f, -0.30f, -0.35f}},  {10.0, {0.20f, -0.30f, -0.35f}}};
                // (FAKE_BOW_DRAW: from the second round on the draw is held)
                static const bool holdDraw = env("SOTC_VR_FAKE_BOW_DRAW") != nullptr;
                const double c = holdDraw && t > 14.0 ? 4.5 : std::fmod(std::max(0.0, t), 10.0);
                const bool high = !holdDraw && static_cast<int>(std::max(0.0, t) / 10.0) % 2 == 1;
                size_t k = 0;
                while (k + 2 < sizeof(path) / sizeof(path[0]) && c >= path[k + 1].at)
                    ++k;
                const float u = static_cast<float>(std::clamp((c - path[k].at) / (path[k + 1].at - path[k].at), 0.0, 1.0));
                const float bowHand[3] = {-0.15f, high ? 0.00f : -0.15f, -0.50f};
                const auto atBow = [&](size_t key) { return high && (key == 2 || key == 3 || key == 8 || key == 9) ? 0.15f : 0.0f; }; // (to the raised bow hand)
                for (int i = 0; i < 3; ++i)
                {
                    const float p0 = path[k].p[i] + (i == 1 ? atBow(k) : 0.0f), p1 = path[k + 1].p[i] + (i == 1 ? atBow(k + 1) : 0.0f);
                    hands[1].pos[i] = p0 + (p1 - p0) * u;
                    hands[0].pos[i] = bowHand[i];
                }
                // SOTC_VR_FAKE_BOW_DRAW=<x>,<y>,<z>: the string drawn back to there instead of the cheek, the bow hand 10 cm further right (so that the arrow is in view)
                static float drawTo[3];
                static const bool drawSet = env("SOTC_VR_FAKE_BOW_DRAW") && std::sscanf(env("SOTC_VR_FAKE_BOW_DRAW"), "%f,%f,%f", &drawTo[0], &drawTo[1], &drawTo[2]) == 3;
                if (drawSet)
                {
                    hands[0].pos[0] += 0.10f;
                    if (c >= 2.4 && c < 5.2)
                        for (int i = 0; i < 3; ++i)
                            hands[1].pos[i] = path[3].p[i] + (drawTo[i] - path[3].p[i]) * static_cast<float>(std::clamp((c - 2.4) / 0.6, 0.0, 1.0));
                }
                static const float letGo = envF("SOTC_VR_FAKE_BOW_LET", 5.0f); // (the string let go then: a shorter draw)
                hands[1].trigger = (c >= 2.2 && c < letGo) || (c >= 6.5 && c < 7.0) ? 1.0f : 0.0f;
                grip[1] = c >= 8.0 && c < 8.6 ? 1.0f : 0.0f;
                hands[1].grip = grip[1];
                fakeTurn(hands);
                return;
            }
            const double cycle = std::fmod(std::max(0.0, t), 24.0);
            const int phase = static_cast<int>(cycle / 4.0) % 6, prev = (phase + 5) % 6;
            const double in = cycle - phase * 4.0;
            const float u = static_cast<float>(std::clamp(in / 1.2, 0.0, 1.0)), e = u * u * (3.0f - 2.0f * u);
            for (int h = 0; h < 2; ++h)
                for (int i = 0; i < 3; ++i)
                    hands[h].pos[i] = still ? (i == 0 && h == 0 ? -fixed[i] : fixed[i]) : key[prev][h][i] + (key[phase][h][i] - key[prev][h][i]) * e;
            if (!still)
            {
                if ((phase == 3 || phase == 4) && in > 2.0 && in < 3.0)
                    grip[1] = 1.0f;
                if (phase == 5 && (in < 1.6 || (in > 2.4 && in < 3.2)))
                    grip[0] = 1.0f;
            }
            else if (const char *sq = env("SOTC_VR_FAKE_SQUEEZE"); sq && (std::strcmp(sq, "long") == 0 ? std::fmod(std::max(0.0, t), 9.0) > 1.0 : std::fmod(std::max(0.0, t), 3.0) > 2.0)) // ("long": 8 s in every 9)
                grip[0] = grip[1] = 1.0f; // (held where they are, both squeeze for 1 s in every 3)
            if (still && env("SOTC_VR_FAKE_TRIGGER") && std::fmod(std::max(0.0, t), 4.0) > 3.5)
                hands[std::strcmp(env("SOTC_VR_FAKE_TRIGGER"), "left") == 0 ? 0 : 1].trigger = 1.0f; // (held where it is, the right trigger, or with "left" the left, squeezed for 0.5 s in every 4)
            hands[0].grip = grip[0], hands[1].grip = grip[1];
            fakeTurn(hands);
        }

        // ---- the player's height (eye thread) ----
        // For 1.5 s after each recentre (the start, Menu held 1 s, the system's own) the eyes' height over the room's
        // floor is read; the middle value / 0.936 is the player's height when it is a standing person's (1.40 to
        // 2.20 m), and the world's scale becomes height / 1.25 (Wander's height): he is as tall as the player. A lower
        // reading is a seated player or a floor level that was never set: the scale stays. HEIGHT or WORLD_SCALE
        // given: nothing is measured. (After dariulone/cyberpunk-vr-port, MIT: eye height over the STAGE floor / 0.936,
        // accepted from 1.40 to 2.20 m; no code is copied.)
        struct HeightRead
        {
            double from = -1;
            std::vector<float> eyes;
            int reads = 0;
        } g_heightRead;
        void heightStep(double now, float headY, XrTime time, bool recentred)
        {
            const Settings &s = settings();
            HeightRead &h = g_heightRead;
            if (s.worldScaleSet || s.playerHeight > 0.0f || !x.stage)
                return;
            if (recentred)
                h.from = now + 0.3, h.eyes.clear();
            if (h.from < 0 || now < h.from)
                return;
            XrSpaceLocation loc{XR_TYPE_SPACE_LOCATION};
            if (XR_SUCCEEDED(a.xrLocateSpace(x.local, x.stage, time, &loc)) && (loc.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT))
                h.eyes.push_back(loc.pose.position.y + headY);
            if (now - h.from < 1.5)
                return;
            h.from = -1;
            ++h.reads;
            if (h.eyes.size() < 20u)
            {
                std::fprintf(stderr, "[vr-height] read %d: the runtime gave no floor level (%zu readings in 1.5 s); the world's scale stays %.3f\n", h.reads, h.eyes.size(),
                             worldScale());
                return;
            }
            std::nth_element(h.eyes.begin(), h.eyes.begin() + h.eyes.size() / 2, h.eyes.end());
            const float eye = h.eyes[h.eyes.size() / 2], height = eye / 0.936f;
            g_floorStanding.store(height >= 1.40f && height <= 2.20f, std::memory_order_relaxed);
            if (height >= 1.40f && height <= 2.20f)
            {
                // (his eyes on the player's: the ground under him where the player's floor is)
                const float scale = eye / eyeUnits();
                g_worldScale.store(scale, std::memory_order_relaxed);
                std::fprintf(stderr, "[vr-height] read %d: eyes %.3f m over the floor (the player about %.2f m tall); his eyes are %.3f units over his feet: the world's scale is now "
                                     "%.3f (was %.3f), times the menu's world size %.2f; his arm reaches %.2f m\n",
                             h.reads, eye, height, eyeUnits(), scale, s.worldScale, static_cast<double>(s.worldSize), 0.387f * s.armScale * scale * s.worldSize);
            }
            else
                std::fprintf(stderr, "[vr-height] read %d: eyes %.3f m over the floor: not a standing person's height (seated, or the floor level is not set); the world's scale stays "
                                     "%.3f. Stand up and hold Menu 1 s to measure again, or set SOTC_VR_HEIGHT\n",
                             h.reads, eye, worldScale());
        }

        void readPad(bool live, double now)
        {
            uint32_t b = 0;
            float axes[4] = {};
            bool menu = false, padA = false, padB = false, xyMenu = false;
            if (g_act.attached)
            {
                XrActiveActionSet as{g_act.set, XR_NULL_PATH};
                XrActionsSyncInfo si{XR_TYPE_ACTIONS_SYNC_INFO};
                si.countActiveActionSets = 1;
                si.activeActionSets = &as;
                a.xrSyncActions(x.session, &si);
                XrActionStateGetInfo gi{XR_TYPE_ACTION_STATE_GET_INFO};
                const auto boolean = [&](XrAction act, int hand)
                {
                    gi.action = act;
                    gi.subactionPath = hand >= 0 ? g_act.hands[hand] : XR_NULL_PATH;
                    XrActionStateBoolean s{XR_TYPE_ACTION_STATE_BOOLEAN};
                    return XR_SUCCEEDED(a.xrGetActionStateBoolean(x.session, &gi, &s)) && s.isActive && s.currentState;
                };
                const auto scalar = [&](XrAction act, int hand)
                {
                    gi.action = act;
                    gi.subactionPath = g_act.hands[hand];
                    XrActionStateFloat s{XR_TYPE_ACTION_STATE_FLOAT};
                    return XR_SUCCEEDED(a.xrGetActionStateFloat(x.session, &gi, &s)) && s.isActive ? s.currentState : 0.0f;
                };
                const auto vec = [&](int hand, float &vx, float &vy)
                {
                    gi.action = g_act.stick;
                    gi.subactionPath = g_act.hands[hand];
                    XrActionStateVector2f s{XR_TYPE_ACTION_STATE_VECTOR2F};
                    vx = vy = 0.0f;
                    if (XR_SUCCEEDED(a.xrGetActionStateVector2f(x.session, &gi, &s)) && s.isActive)
                        vx = s.currentState.x, vy = s.currentState.y;
                };
                {
                    // In play (first person): A the grab and crouch, B the jump (and on and off the horse), X the
                    // attack, Y the call and the spur. In a menu, a cutscene or the third-person view: A yes, B back.
                    // RIDE_A_SPUR: on Agro, A spurs him (the game's Cross, as Y does) instead of holding on (R1).
                    // XY_MENU: X and Y pressed together are a second Menu button (a tap is Start, held 1 s the VR
                    // menu), for controllers whose Menu doesn't reach the game: on PS VR2 through SteamVR the Touch
                    // Menu becomes the right Options button as a click that is only sent once it is let go, so a hold
                    // is never seen. While the two are together, and until both are let go, neither reaches the game.
                    // (the step itself: vr_face_buttons.h)
                    const Settings &st = settings();
                    vr_face::In in;
                    in.a = boolean(g_act.a, -1), in.b = boolean(g_act.b, -1), in.x = boolean(g_act.x, -1), in.y = boolean(g_act.y, -1);
                    in.fresh = st.buttonsNew, in.play = g_fpActive.load(std::memory_order_relaxed);
                    in.onAgro = st.rideASpur && g_stickYawOn.load(std::memory_order_relaxed);
                    in.xyMenu = st.xyMenu;
                    static bool xyLatched = false;
                    const vr_face::Out o = vr_face::step(in, xyLatched);
                    if (o.xyStarted)
                        std::fprintf(stderr, "[vr-pad] X and Y together: the second Menu button\n");
                    xyMenu = o.menu;
                    b |= (o.r1 ? kR1 : 0u) | (o.cross ? kCross : 0u) | (o.circle ? kCircle : 0u) | (o.square ? kSquare : 0u) | (o.triangle ? kTriangle : 0u);
                }
                // A stick pushed in is the D-pad's left or right (the game's weapon change), sent for 0.12 s once it is
                // let go; both held in for 0.6 s change the view instead (first person <-> third person).
                {
                    static double since[2] = {-1, -1}, until[2] = {-1, -1}, bothSince = -1;
                    static bool both[2] = {false, false}, fired = false;
                    const bool in[2] = {boolean(g_act.stickClick, 0), boolean(g_act.stickClick, 1)};
                    if (in[0] && in[1])
                    {
                        if (bothSince < 0)
                            bothSince = now;
                        if (!fired && now - bothSince >= 0.6)
                        {
                            fired = true;
                            g_viewToggle = true;
                            haptic(0, 0.6f, 0.08);
                            haptic(1, 0.6f, 0.08);
                            std::fprintf(stderr, "[vr] view change asked for: both sticks held in\n");
                        }
                    }
                    else
                    {
                        bothSince = -1;
                        if (!in[0] && !in[1])
                            fired = false;
                    }
                    for (int h = 0; h < 2; ++h)
                    {
                        if (in[h])
                        {
                            if (since[h] < 0)
                                since[h] = now;
                            both[h] = both[h] || (in[0] && in[1]);
                        }
                        else
                        {
                            if (since[h] >= 0 && !both[h] && now - since[h] < 0.5)
                                until[h] = now + 0.12;
                            since[h] = -1, both[h] = false;
                        }
                    }
                    if (now < until[0]) b |= kLeft;
                    if (now < until[1]) b |= kRight;
                }
                menu = boolean(g_act.menu, -1) || xyMenu;
                padA = boolean(g_act.a, -1), padB = boolean(g_act.b, -1);
                g_pl.grip[0] = scalar(g_act.grip, 0), g_pl.grip[1] = scalar(g_act.grip, 1);
                holsterStep(g_headNow, g_handsNow, g_pl.grip, now); // (a squeeze at a holster is not the game's grab)
                for (int h = 0; h < 2; ++h)
                {
                    // (buzzes the game thread asked for)
                    const float amp = g_pulseAmp[h].exchange(0.0f, std::memory_order_relaxed);
                    if (amp > 0.0f)
                        haptic(h, amp, g_pulseFor[h].load(std::memory_order_relaxed));
                }
                for (int h = 0; h < 2; ++h)
                {
                    // with a little hysteresis, as buttons
                    const float t = scalar(g_act.trigger, h), g = g_pl.grip[h];
                    g_pl.triggers[h] = g_pl.triggers[h] ? t > 0.35f : t > 0.55f;
                    g_pl.grips[h] = g_pl.grips[h] ? g > 0.35f : g > 0.60f;
                    g_pl.trigger[h] = t;
                    const bool taken = g_handTaken[h].load(std::memory_order_relaxed); // (the bow's string, a whistle: not the game's)
                    if (g_pl.triggers[h] && !taken)
                        b |= h == 0 ? kL2 : kR2;
                    // In first person both grips are the game's grab (R1): either hand holds on. (L1 turns the game's
                    // camera to the colossus, which the head does itself there.)
                    const bool held = g_pl.grips[h] && !g_hol.taken[h] && !taken;
                    g_gripHeld[h].store(held, std::memory_order_relaxed);
                    // (CLIMB_HANDS: in first person a grip is the grab only when the game thread finds the hand taking
                    // hold: see climbFrame in vr_body.cpp, which holds R1 itself)
                    if (held && !(settings().climbHands && g_fpActive.load(std::memory_order_relaxed)))
                        b |= h == 0 && !g_fpActive.load(std::memory_order_relaxed) ? kL1 : kR1;
                }
                float lx, ly, rx, ry;
                vec(0, lx, ly);
                vec(1, rx, ry);
                axes[0] = lx, axes[1] = -ly, axes[2] = rx, axes[3] = -ry; // OpenXR's y up -> the pad's y down
                // (the game's save questions: the left stick pushed well over is the D-pad too, in case they read only it)
                if (g_gameDialog.load(std::memory_order_relaxed))
                {
                    if (ly > 0.6f) b |= kUp;
                    if (ly < -0.6f) b |= kDown;
                    if (lx < -0.6f) b |= kLeft;
                    if (lx > 0.6f) b |= kRight;
                }
                if (!g_act.profilesLogged && now - g_act.attachedAt > 2.0)
                {
                    g_act.profilesLogged = true;
                    logProfiles("2 s after attaching");
                }
            }
            // Menu: a short press is Start (sent for 0.12 s once it's let go); held 1 s it recentres instead.
            if (menu)
            {
                if (g_pl.menuSince < 0)
                    g_pl.menuSince = now;
                if (!g_pl.menuFired && now - g_pl.menuSince >= 1.0)
                {
                    g_pl.menuFired = true;
                    haptic(0, 0.6f, 0.08);
                    haptic(1, 0.6f, 0.08);
                    // (held 1 s: the VR menu, whose first row is the recentre; with MENU=0 the recentre itself, as before)
                    if (settings().vrMenu && !menuFailed())
                        menuSet(!menuIsOpen(), "Menu held 1 s");
                    else
                    {
                        x.recentreRequest = true;
                        std::fprintf(stderr, "[vr] recentre: Menu held 1 s\n");
                    }
                }
            }
            else
            {
                if (g_pl.menuSince >= 0 && !g_pl.menuFired)
                {
                    if (menuIsOpen())
                        menuSet(false, "Menu pressed"); // (a short press closes the VR menu; it is not the game's Start then)
                    else
                        g_pl.startUntil = now + 0.12;
                }
                g_pl.menuSince = -1, g_pl.menuFired = false;
            }
            if (now < g_pl.startUntil)
                b |= kStart;
            // Live input: a control acts only once it's been seen released since input went live.
            if (!live)
            {
                g_pl.live = false;
                g_pl.armed = 0;
            }
            else
            {
                if (!g_pl.live)
                {
                    g_pl.live = true;
                    g_pl.armed = 0;
                }
                g_pl.armed |= ~b;
                b &= g_pl.armed;
            }
            if (live)
                menuPad(b, axes, padA, padB, now);
            if (b != g_pl.last && g_pl.logged < 60)
            {
                ++g_pl.logged;
                std::fprintf(stderr, "[vr-pad] buttons %04x axes %+.2f %+.2f %+.2f %+.2f%s\n", b, axes[0], axes[1], axes[2], axes[3], live ? "" : " (not live)");
            }
            g_pl.last = b;
            std::lock_guard<std::mutex> lock(g_padMutex);
            g_padButtons = live ? b : 0u;
            for (int i = 0; i < 4; ++i)
                g_padAxes[i] = live ? axes[i] : 0.0f;
            g_padLive = live;
        }

#include "vr_menu.inc"

        // ---- the scripted head (forced runs) ----
        // 30 s cycle: 4 s still; 12 s smooth (yaw 40 degrees either way every 4 s, pitch 12 every 5.3 s); 12 s of
        // sharp turns (50 to 80 degrees in 0.3 s, held 1.2 s between); 2 s still.
        void headPath(double t, double &yaw, double &pitch)
        {
            const double c = std::fmod(std::max(0.0, t), 30.0);
            yaw = pitch = 0;
            if (c >= 4.0 && c < 16.0)
            {
                const double u = c - 4.0;
                yaw = 40.0 * std::sin(2.0 * kPi * u / 4.0);
                pitch = 12.0 * std::sin(2.0 * kPi * u / 5.3);
            }
            else if (c >= 16.0 && c < 28.0)
            {
                static const double stops[] = {0, 50, -30, 40, -40, 20, -30, 30, 0};
                const double u = c - 16.0;
                const int k = std::min(7, static_cast<int>(u / 1.5));
                const double v = std::clamp((u - 1.5 * k) / 0.3, 0.0, 1.0);
                const double s = v * v * v * (10.0 - 15.0 * v + 6.0 * v * v);
                yaw = stops[k] + (stops[k + 1] - stops[k]) * s;
            }
        }
        // A synthetic head in the local space: a neck pivot 1.5 m up, the eyes 11 cm above and 8 cm in front of it.
        void syntheticHead(double t, float q[4], float pos[3])
        {
            const Settings &s = settings();
            double yaw = s.diagYaw, pitch = s.diagPitch;
            if (const char *list = env("SOTC_VR_DIAG_YAW_LIST")) // "<yaw>[/<pitch>],<yaw>[/<pitch>],...[:<seconds each>]", degrees
            {
                std::vector<double> yaws, pitches;
                double each = 6.0;
                const char *p = list;
                while (*p && *p != ':')
                {
                    yaws.push_back(std::atof(p));
                    pitches.push_back(0.0);
                    while (*p && *p != ',' && *p != ':' && *p != '/')
                        ++p;
                    if (*p == '/')
                        pitches.back() = std::atof(p + 1);
                    while (*p && *p != ',' && *p != ':')
                        ++p;
                    if (*p == ',')
                        ++p;
                }
                if (*p == ':')
                    each = std::max(0.5, std::atof(p + 1));
                if (!yaws.empty())
                {
                    const size_t at = static_cast<size_t>(std::max(0.0, t) / each) % yaws.size();
                    yaw += yaws[at], pitch += pitches[at];
                }
            }
            if (s.headPath)
            {
                double hy, hp;
                headPath(t, hy, hp);
                yaw += hy, pitch += hp;
            }
            const double y = yaw * kPi / 180.0, p = pitch * kPi / 180.0;
            const double cy = std::cos(y / 2), sy = std::sin(y / 2), cp = std::cos(p / 2), sp = std::sin(p / 2);
            q[0] = static_cast<float>(cy * sp), q[1] = static_cast<float>(sy * cp), q[2] = static_cast<float>(-sy * sp), q[3] = static_cast<float>(cy * cp);
            const float neck[3] = {0.0f, 0.11f, -0.08f};
            float off[3];
            quatRotate(q, neck, off);
            pos[0] = off[0], pos[1] = 1.5f + off[1], pos[2] = off[2];
            // Test only (SOTC_VR_DIAG_HEAD_WALK=1): the head moved about the room, by the clock of a 16 s round:
            //   2.0 a slow lean 0.25 m to the right, back by 4.0                      -> inside the leash: nothing
            //   5.0 a quick lean 0.45 m to the right, back by 5.4                     -> past it for 0.3 s: left alone
            //   7.0 a step 0.50 m to the right, staying                               -> brought back after the wait
            //   10.0 a duck 0.45 m down, up again by 11.0                             -> inside the leash down: nothing
            //   12.0 a jump of 0.70 m forward in 0.1 s, staying                       -> 1.75 times past: at once
            // (after each bring-back the place stood on is the new middle; the round ends 0.50 right and 0.70 forward
            // of where it began and the next one goes on from there)
            static const bool walk = env("SOTC_VR_DIAG_HEAD_WALK") != nullptr;
            if (walk)
            {
                struct Key { double at; float p[3]; };
                static const Key path[] = {{0.0, {0, 0, 0}},     {2.0, {0, 0, 0}},     {3.0, {0.25f, 0, 0}},  {4.0, {0, 0, 0}},     {5.0, {0, 0, 0}},      {5.2, {0.45f, 0, 0}},
                                           {5.4, {0, 0, 0}},     {7.0, {0, 0, 0}},     {7.3, {0.5f, 0, 0}},   {10.0, {0.5f, 0, 0}}, {10.4, {0.5f, -0.45f, 0}}, {11.0, {0.5f, 0, 0}},
                                           {12.0, {0.5f, 0, 0}}, {12.1, {0.5f, 0, -0.7f}}, {16.0, {0.5f, 0, -0.7f}}};
                const double round = std::floor(std::max(0.0, t) / 16.0), c = std::max(0.0, t) - round * 16.0;
                size_t k = 0;
                while (k + 2 < sizeof(path) / sizeof(path[0]) && c >= path[k + 1].at)
                    ++k;
                const float u = static_cast<float>(std::clamp((c - path[k].at) / (path[k + 1].at - path[k].at), 0.0, 1.0));
                const float base[3] = {0.5f * static_cast<float>(round), 0.0f, -0.7f * static_cast<float>(round)};
                for (int i = 0; i < 3; ++i)
                    pos[i] += base[i] + path[k].p[i] + (path[k + 1].p[i] - path[k].p[i]) * u;
            }
        }

        void tripSafety(int state)
        {
            if (x.safety)
                return;
            x.safety = true;
            for (int i = 0; i < 3; ++i)
                std::fprintf(stderr, "[vr] SAFETY: session state %d (someone may be wearing the headset) during a test run: the run stops now\n", state);
            std::fflush(stderr);
            if (x.session)
                a.xrRequestExitSession(x.session);
            x.quit = true;
        }

        void pollEvents()
        {
            XrEventDataBuffer ev{XR_TYPE_EVENT_DATA_BUFFER};
            while (a.xrPollEvent(x.instance, &ev) == XR_SUCCESS)
            {
                if (ev.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED)
                {
                    const auto *sc = reinterpret_cast<const XrEventDataSessionStateChanged *>(&ev);
                    x.state = sc->state;
                    static const char *names[] = {"unknown", "idle", "ready", "synchronized", "visible", "focused", "stopping", "loss pending", "exiting"};
                    std::fprintf(stderr, "[vr] session state: %s\n", sc->state >= 0 && sc->state <= 8 ? names[sc->state] : "?");
                    if (sc->state == XR_SESSION_STATE_READY)
                    {
                        XrSessionBeginInfo bi{XR_TYPE_SESSION_BEGIN_INFO};
                        bi.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                        if (ok(a.xrBeginSession(x.session, &bi), "xrBeginSession"))
                            x.running = true;
                    }
                    else if (sc->state == XR_SESSION_STATE_STOPPING)
                    {
                        a.xrEndSession(x.session);
                        x.running = false;
                    }
                    else if (sc->state == XR_SESSION_STATE_EXITING || sc->state == XR_SESSION_STATE_LOSS_PENDING)
                    {
                        x.running = false;
                        x.quit = true;
                    }
                    if ((sc->state == XR_SESSION_STATE_VISIBLE || sc->state == XR_SESSION_STATE_FOCUSED) && testRun())
                        tripSafety(static_cast<int>(sc->state));
                    x.focusedSince = sc->state == XR_SESSION_STATE_FOCUSED ? nowS() : -1.0;
                }
                else if (ev.type == XR_TYPE_EVENT_DATA_INTERACTION_PROFILE_CHANGED)
                    logProfiles("changed");
                else if (ev.type == XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING)
                {
                    // a system recentre: taken when the head's pose shows it (below). Only the local space's: the
                    // stage's (the room's bounds redrawn) moves no pose the mod uses.
                    XrEventDataReferenceSpaceChangePending rc;
                    std::memcpy(&rc, &ev, sizeof(rc));
                    std::fprintf(stderr, "[vr] the runtime tells of a reference space change: space type %d (1 view, 2 local, 3 stage), in %.0f ms, the pose in the old space %s (%.2f %.2f %.2f)\n",
                                 static_cast<int>(rc.referenceSpaceType), static_cast<double>(rc.changeTime - x.lastDisplay) / 1e6, rc.poseValid ? "given" : "not given",
                                 rc.poseInPreviousSpace.position.x, rc.poseInPreviousSpace.position.y, rc.poseInPreviousSpace.position.z);
                    if (rc.referenceSpaceType == XR_REFERENCE_SPACE_TYPE_LOCAL)
                        x.systemPending = true, x.systemAt = nowS();
                }
                else if (ev.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING)
                    x.quit = true;
                ev = {XR_TYPE_EVENT_DATA_BUFFER};
            }
        }

        // The head's local pose into the recentred play space.
        void toPlay(const float qIn[4], const float pIn[3], float qOut[4], float pOut[3])
        {
            float qy[4];
            quatYaw(-x.yaw0, qy);
            quatMul(qy, qIn, qOut);
            const float d[3] = {pIn[0] - x.origin[0], pIn[1] - x.origin[1], pIn[2] - x.origin[2]};
            quatRotate(qy, d, pOut);
        }

        void perfLine(double now)
        {
            const double span = now - x.perfSince;
            if (x.perfSince <= 0 || span < 10.0)
                return;
            const double n = std::max<double>(1.0, static_cast<double>(x.frames));
            const uint64_t gameN = g_gameFrames.exchange(0), gameUs = g_gameSumUs.exchange(0), gameMaxUs = g_gameMaxUs.exchange(0);
            const double drawnPlay = static_cast<double>(x.scenes[0] > x.reused ? x.scenes[0] - x.reused : 0u);
            // game frame: from one finished game frame to the next, its own 60 Hz wait included (longest: a hitch).
            // cpu: the eye loop's own thread time per display frame. gpu: that frame's timestamps (the first eye's
            // start to the last copy's end), read 3 frames later. wait: inside xrWaitFrame.
            if (settings().headLock == 3 && (x.leashBacks || x.leashLeans || x.leashFarKept > 0.02))
                std::fprintf(stderr, "[vr-lock] so far: the view brought back onto his body %llu times, %llu leans past the leash left alone; the farthest the head went inside the leash: %.2f m\n",
                             x.leashBacks, x.leashLeans, x.leashFarKept);
            std::fprintf(stderr,
                         "[vr-perf] eye frames %.1f/s, missed %llu, renderer busy %.2f ms (max %.2f), gpu %.2f ms, wait %.2f ms, eyes %ux%u, period %.2f ms, "
                         "new game frames %.1f/s, game frame %.2f ms (longest %.2f), submitted %llu, draws per eye pass %.0f (left out %.0f), "
                         "scenes: play %llu screen %llu none %llu, pictures sent again %llu, render thread per frame: flat %.2f hud %.2f eyes %.2f finish %.2f ms\n",
                         x.frames / span, static_cast<unsigned long long>(x.missed), x.eyeCpuS / n * 1e3, x.eyeCpuMax * 1e3,
                         x.gpuN ? x.gpuS / static_cast<double>(x.gpuN) * 1e3 : 0.0, x.waitS / n * 1e3, x.w, x.h, x.periodMs, x.fresh / span,
                         gameN ? static_cast<double>(gameUs) / static_cast<double>(gameN) / 1e3 : 0.0, static_cast<double>(gameMaxUs) / 1e3,
                         static_cast<unsigned long long>(x.submitted), drawnPlay > 0 ? static_cast<double>(x.draws) / drawnPlay : 0.0,
                         drawnPlay > 0 ? static_cast<double>(x.culled) / drawnPlay : 0.0,
                         static_cast<unsigned long long>(x.scenes[0]), static_cast<unsigned long long>(x.scenes[1]), static_cast<unsigned long long>(x.scenes[2]),
                         static_cast<unsigned long long>(x.reused), x.flatS / n * 1e3, x.hudS / n * 1e3, x.eyesS / n * 1e3, x.finishS / n * 1e3);
            // What a draw call costs the eye thread. In every session longer than some 8 minutes on Virtual Desktop's
            // runtime (eye frame 33 400 to 33 800 on seven builds), and at eye frame 96 000 in a player's on SteamVR's,
            // it went from about 1.1 us to 4 or 5 and stayed there; a run without a headset passes both counts with
            // nothing happening. Logged with what could tell why: the process's handles, the caches, the frame count.
            {
                static uint64_t eyeFrames = 0;
                static double best = 0.0;
                static int high = 0;
                static bool told = false;
                eyeFrames += x.frames;
                const double us = x.draws > 0 && x.eyesS > 0 ? x.eyesS * 1e6 / (2.0 * static_cast<double>(x.draws)) : 0.0;
                DWORD handles = 0;
                GetProcessHandleCount(GetCurrentProcess(), &handles);
                std::fprintf(stderr, "[vr-cost] a draw call %.2f us (over %.0f draws an eye), eyes drawn at %ux%u, eye frames so far %llu, handles %lu, models %u, textures %u\n", us,
                             drawnPlay > 0 ? static_cast<double>(x.draws) / drawnPlay : 0.0, x.drawnW, x.drawnH, static_cast<unsigned long long>(eyeFrames), static_cast<unsigned long>(handles),
                             x.meshes, x.textures);
                if (us > 0.0 && drawnPlay > 100.0 && static_cast<double>(x.draws) / drawnPlay > 500.0)
                {
                    best = best > 0.0 ? std::min(best, us) : us;
                    high = us > best * 2.2 ? high + 1 : 0;
                    if (high == 2 && !told)
                    {
                        told = true;
                        std::fprintf(stderr, "[vr-cost] THE STEP: a draw call costs %.2f us now, %.2f at best before; eye frame %llu, %.0f s in\n", us, best, static_cast<unsigned long long>(eyeFrames), now);
                    }
                }
            }
            x.perfSince = now;
            x.frames = x.missed = x.submitted = x.fresh = x.gpuN = x.draws = x.culled = x.reused = 0;
            x.waitS = x.gpuS = x.eyeCpuS = x.eyeCpuMax = x.flatS = x.hudS = x.eyesS = x.finishS = 0;
            x.scenes[0] = x.scenes[1] = x.scenes[2] = 0;
        }

        void logSettings()
        {
            const Settings &s = settings();
            std::fprintf(stderr, "[vr] settings: world_scale %.2f head_translation %.2f level_pitch %d hud %.2f m / %.0f deg, screen %.1f m wide at %.1f m "
                                 "(cutscenes %s), eye %s, mirror %s, redraw %s, eye cull %d, hud reuse %d, far detail %.2f, cull margin %.0f deg, view %s (turn %s %.0f deg, %.0f deg/s; eyes %.2f up %.2f ahead; "
                                 "head smoothing %.2f s; head %s; hands %s)%s%s\n",
                         s.worldScale, s.headTranslation, s.levelPitch ? 1 : 0, s.hudDistance, s.hudFovDeg, s.cinemaWidth, s.cinemaDistance,
                         s.cinema ? "on the screen" : "in 3D", s.eyeMode == EyeMode::Identity ? "identity" : "gameplay",
                         s.mirror ? "flat" : s.mirrorEye ? "eye" : "off", s.redraw == 0 ? "always" : s.redraw == 1 ? "fresh" : "auto", s.eyeCull ? 1 : 0,
                         s.hudReuse ? 1 : 0, s.farDetail, s.cullMarginDeg, s.firstPerson ? "first person" : "third person",
                         s.turn == 2 ? "smooth" : s.turn == 1 ? "snap" : "off", s.snapDeg, s.turnSpeed, s.eyeUp, s.eyeForward, s.headSmooth, s.hideHead ? "hidden" : "drawn",
                         s.hands ? "on" : "off", s.forceRender ? ", forced render" : "", s.headPath ? ", scripted head" : "");
            if (testRun())
                std::fprintf(stderr, "[vr] test run: it stops if a session goes visible or focused (someone may be wearing the headset)\n");
        }

        // A forced run with no headset: the eye loop on its own clock, no OpenXR.
        bool startFake(uint32_t &eyeW, uint32_t &eyeH, const char *why)
        {
            const Settings &s = settings();
            x.fake = true;
            x.exists = true;
            x.running = true;
            const uint32_t base = s.eyeWidth ? s.eyeWidth : 2064u; // near a Quest 3S's recommended size
            x.w = std::clamp(static_cast<uint32_t>(base * s.eyeScale + 0.5f), 256u, 4096u);
            x.h = std::clamp(static_cast<uint32_t>(x.w * 1.06f + 0.5f), 256u, 4096u);
            eyeW = x.w, eyeH = x.h;
            x.perfSince = nowS();
            x.periodMs = 1000.0 / s.forceHz;
            std::fprintf(stderr, "[vr] FAKE SESSION (%s): no headset is used; the eye loop runs on its own clock at %.0f Hz with a scripted head, eyes %ux%u\n", why,
                         s.forceHz, x.w, x.h);
            logSettings();
            return true;
        }
    }

    bool fake() { return x.fake; }

    bool start(uint32_t &eyeW, uint32_t &eyeH)
    {
        if (!enabled())
            return false;
        const Settings &s = settings();
        std::fprintf(stderr, "[vr] %s\n", kBuild);
        if (env("SOTC_VR_FAKE"))
            return startFake(eyeW, eyeH, "SOTC_VR_FAKE");
        const auto flat = [&](const char *why)
        {
            if (s.forceRender)
                return startFake(eyeW, eyeH, why);
            std::fprintf(stderr, "[vr] %s: the game runs flat\n", why);
            return false;
        };
        if (!loadRuntime())
            return flat("no OpenXR runtime");
        uint32_t n = 0;
        if (XR_FAILED(a.xrEnumerateInstanceExtensionProperties(nullptr, 0, &n, nullptr)))
            return flat("the OpenXR runtime does not answer");
        std::vector<XrExtensionProperties> ext(n, {XR_TYPE_EXTENSION_PROPERTIES});
        a.xrEnumerateInstanceExtensionProperties(nullptr, n, &n, ext.data());
        const auto offered = [&](const char *name)
        {
            for (const auto &e : ext)
                if (!std::strcmp(e.extensionName, name))
                    return true;
            return false;
        };
        if (!offered("XR_KHR_opengl_enable"))
            return flat("the OpenXR runtime has no OpenGL support (XR_KHR_opengl_enable)");
        std::vector<const char *> on{"XR_KHR_opengl_enable"};
        x.hasRefresh = offered("XR_FB_display_refresh_rate");
        if (x.hasRefresh)
            on.push_back("XR_FB_display_refresh_rate");
        XrInstanceCreateInfo ci{XR_TYPE_INSTANCE_CREATE_INFO};
        std::snprintf(ci.applicationInfo.applicationName, XR_MAX_APPLICATION_NAME_SIZE, "Shadow of the Colossus VR");
        std::snprintf(ci.applicationInfo.engineName, XR_MAX_ENGINE_NAME_SIZE, "celosia");
        ci.applicationInfo.applicationVersion = 1;
        ci.applicationInfo.apiVersion = XR_API_VERSION_1_0;
        ci.enabledExtensionCount = static_cast<uint32_t>(on.size());
        ci.enabledExtensionNames = on.data();
        if (!ok(a.xrCreateInstance(&ci, &x.instance), "xrCreateInstance"))
            return flat("no OpenXR instance");
        if (!loadFunctions())
        {
            a.xrDestroyInstance ? a.xrDestroyInstance(x.instance) : XR_SUCCESS;
            x.instance = XR_NULL_HANDLE;
            return flat("the OpenXR runtime is missing a function this build uses");
        }
        XrInstanceProperties props{XR_TYPE_INSTANCE_PROPERTIES};
        a.xrGetInstanceProperties(x.instance, &props);
        std::fprintf(stderr, "[openxr] runtime %s %u.%u.%u, %u extensions offered\n", props.runtimeName, static_cast<unsigned>(XR_VERSION_MAJOR(props.runtimeVersion)),
                     static_cast<unsigned>(XR_VERSION_MINOR(props.runtimeVersion)), static_cast<unsigned>(XR_VERSION_PATCH(props.runtimeVersion)), n);
        const auto drop = [&](const char *why)
        {
            if (x.session)
                a.xrDestroySession(x.session), x.session = XR_NULL_HANDLE;
            a.xrDestroyInstance(x.instance);
            x.instance = XR_NULL_HANDLE;
            x.exists = false;
            return flat(why);
        };
        XrSystemGetInfo si{XR_TYPE_SYSTEM_GET_INFO};
        si.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
        const XrResult found = a.xrGetSystem(x.instance, &si, &x.system);
        if (found == XR_ERROR_FORM_FACTOR_UNAVAILABLE)
            return drop("no headset is connected to the OpenXR runtime");
        if (!ok(found, "xrGetSystem"))
            return drop("no OpenXR system");
        XrSystemProperties sp{XR_TYPE_SYSTEM_PROPERTIES};
        if (XR_SUCCEEDED(a.xrGetSystemProperties(x.instance, x.system, &sp)))
            std::fprintf(stderr, "[openxr] headset: %s\n", sp.systemName);
        XrGraphicsRequirementsOpenGLKHR req{XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_KHR};
        if (!ok(a.glReq(x.instance, x.system, &req), "xrGetOpenGLGraphicsRequirementsKHR"))
            return drop("the OpenGL requirements could not be read");
        {
            // (opengl32's own entry point: the context is current on this thread)
            GLint major = 0, minor = 0;
            glGetIntegerv(0x821B /* GL_MAJOR_VERSION */, &major);
            glGetIntegerv(0x821C /* GL_MINOR_VERSION */, &minor);
            const unsigned minMajor = static_cast<unsigned>(XR_VERSION_MAJOR(req.minApiVersionSupported)),
                           minMinor = static_cast<unsigned>(XR_VERSION_MINOR(req.minApiVersionSupported));
            std::fprintf(stderr, "[openxr] the runtime takes OpenGL %u.%u to %u.%u; the renderer's context is OpenGL %d.%d\n", minMajor, minMinor,
                         static_cast<unsigned>(XR_VERSION_MAJOR(req.maxApiVersionSupported)), static_cast<unsigned>(XR_VERSION_MINOR(req.maxApiVersionSupported)),
                         major, minor);
            // Not a reason to give up: VirtualDesktopXR 1.1.0 states 4.0 as its minimum and still makes a working session
            // and swapchains on the renderer's 3.3 context (tools/xr_probe.cpp, 2026-12-17). xrCreateSession decides.
            if (static_cast<unsigned>(major) < minMajor || (static_cast<unsigned>(major) == minMajor && static_cast<unsigned>(minor) < minMinor))
                std::fprintf(stderr, "[openxr] the context is older than the runtime's stated minimum: trying the session anyway\n");
        }
        // The render thread's own context (GLFW's WGL context is current here).
        XrGraphicsBindingOpenGLWin32KHR binding{XR_TYPE_GRAPHICS_BINDING_OPENGL_WIN32_KHR};
        binding.hDC = wglGetCurrentDC();
        binding.hGLRC = wglGetCurrentContext();
        if (!binding.hDC || !binding.hGLRC)
            return drop("the render thread has no WGL context for the session");
        XrSessionCreateInfo sci{XR_TYPE_SESSION_CREATE_INFO};
        sci.next = &binding;
        sci.systemId = x.system;
        if (!ok(a.xrCreateSession(x.instance, &sci, &x.session), "xrCreateSession"))
            return drop("the OpenXR runtime refused a session on the renderer's OpenGL context");
        x.exists = true;
        std::fprintf(stderr, "[openxr] session on the native renderer's GL context\n");
        XrReferenceSpaceCreateInfo rs{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
        rs.poseInReferenceSpace.orientation.w = 1.0f;
        rs.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
        if (!ok(a.xrCreateReferenceSpace(x.session, &rs, &x.local), "LOCAL space"))
            return drop("no local reference space");
        rs.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_STAGE;
        if (!XR_SUCCEEDED(a.xrCreateReferenceSpace(x.session, &rs, &x.stage)))
        {
            x.stage = XR_NULL_HANDLE;
            std::fprintf(stderr, "[vr-height] the runtime has no floor level (STAGE space): the player's height cannot be measured; SOTC_VR_HEIGHT sets it\n");
        }
        uint32_t vc = 0;
        a.xrEnumerateViewConfigurationViews(x.instance, x.system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0, &vc, nullptr);
        std::vector<XrViewConfigurationView> views(vc, {XR_TYPE_VIEW_CONFIGURATION_VIEW});
        a.xrEnumerateViewConfigurationViews(x.instance, x.system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, vc, &vc, views.data());
        if (vc < 2)
            return drop("the runtime gives fewer than two views");
        // Eye size: the runtime's recommended size (Virtual Desktop sets it from its quality setting) x eye_scale, or
        // eye_width with the same shape.
        const float shape = static_cast<float>(views[0].recommendedImageRectHeight) / static_cast<float>(std::max(1u, views[0].recommendedImageRectWidth));
        const float wantW = (s.eyeWidth ? static_cast<float>(s.eyeWidth) : static_cast<float>(views[0].recommendedImageRectWidth)) * s.eyeScale;
        x.w = std::clamp(static_cast<uint32_t>(wantW + 0.5f), 256u, views[0].maxImageRectWidth);
        x.h = std::clamp(static_cast<uint32_t>(static_cast<float>(x.w) * shape + 0.5f), 256u, views[0].maxImageRectHeight);
        std::fprintf(stderr, "[openxr] eyes: recommended %ux%u, max %ux%u; drawing %ux%u\n", views[0].recommendedImageRectWidth, views[0].recommendedImageRectHeight,
                     views[0].maxImageRectWidth, views[0].maxImageRectHeight, x.w, x.h);
        uint32_t fc = 0;
        a.xrEnumerateSwapchainFormats(x.session, 0, &fc, nullptr);
        std::vector<int64_t> formats(fc);
        a.xrEnumerateSwapchainFormats(x.session, fc, &fc, formats.data());
        std::string list;
        for (int64_t f : formats)
            list += " 0x" + [&] { char b[16]; std::snprintf(b, sizeof b, "%llx", static_cast<long long>(f)); return std::string(b); }();
        const int64_t srgb = 0x8C43, rgba8 = 0x8058;
        x.format = std::find(formats.begin(), formats.end(), srgb) != formats.end() ? srgb : std::find(formats.begin(), formats.end(), rgba8) != formats.end() ? rgba8 : (fc ? formats[0] : 0);
        std::fprintf(stderr, "[openxr] swapchain formats:%s; using 0x%llx%s\n", list.c_str(), static_cast<long long>(x.format),
                     x.format == srgb ? " (sRGB: the pictures are gamma-encoded and copied raw)" : " (NOT sRGB: brightness may be off)");
        for (int e = 0; e < 2; ++e)
        {
            XrSwapchainCreateInfo sc{XR_TYPE_SWAPCHAIN_CREATE_INFO};
            sc.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
            sc.format = x.format;
            sc.sampleCount = 1;
            sc.width = x.w;
            sc.height = x.h;
            sc.faceCount = 1;
            sc.arraySize = 1;
            sc.mipCount = 1;
            if (!ok(a.xrCreateSwapchain(x.session, &sc, &x.eyes[e].chain), "xrCreateSwapchain"))
                return drop("no eye swapchain");
            uint32_t ic = 0;
            a.xrEnumerateSwapchainImages(x.eyes[e].chain, 0, &ic, nullptr);
            std::vector<XrSwapchainImageOpenGLKHR> imgs(ic, {XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR});
            a.xrEnumerateSwapchainImages(x.eyes[e].chain, ic, &ic, reinterpret_cast<XrSwapchainImageBaseHeader *>(imgs.data()));
            for (const XrSwapchainImageOpenGLKHR &im : imgs)
                x.eyes[e].images.push_back(im.image);
        }
        std::fprintf(stderr, "[openxr] two eye swapchains, %zu images each\n", x.eyes[0].images.size());
        if (makeActions())
        {
            XrSessionActionSetsAttachInfo ai{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
            ai.countActionSets = 1;
            ai.actionSets = &g_act.set;
            if (ok(a.xrAttachSessionActionSets(x.session, &ai), "xrAttachSessionActionSets"))
            {
                g_act.attached = true;
                g_act.attachedAt = nowS();
                std::fprintf(stderr, "[openxr] controller actions attached\n");
            }
        }
        if (x.hasRefresh && a.getRate)
        {
            float rate = 0;
            std::string rates;
            if (a.enumRates)
            {
                uint32_t rc = 0;
                a.enumRates(x.session, 0, &rc, nullptr);
                std::vector<float> all(rc);
                a.enumRates(x.session, rc, &rc, all.data());
                for (const float r : all)
                    rates += " " + std::to_string(static_cast<int>(r + 0.5f));
            }
            if (s.refresh > 0 && a.requestRate)
                ok(a.requestRate(x.session, s.refresh), "xrRequestDisplayRefreshRateFB");
            if (XR_SUCCEEDED(a.getRate(x.session, &rate)))
                std::fprintf(stderr, "[openxr] display refresh %.1f Hz (offered:%s)%s\n", rate, rates.c_str(), s.refresh > 0 ? ", asked for by SOTC_VR_REFRESH" : "");
        }
        logSettings();
        eyeW = x.w;
        eyeH = x.h;
        x.perfSince = nowS();
        return true;
    }

    bool quit() { return x.quit.load(); }

    bool beginFrame(Frame &f)
    {
        f = Frame{};
        if (!x.exists)
            return false;
        const Settings &s = settings();
        if (!x.fake)
        {
            pollEvents();
            if (x.quit)
                return false;
        }
        double now = nowS();
        f.now = now;
        if (!x.running)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            return false;
        }
        perfLine(now);
        if (x.fake)
        {
            const double period = 1.0 / s.forceHz;
            if (x.nextFake > now)
            {
                std::this_thread::sleep_for(std::chrono::duration<double>(x.nextFake - now));
                x.waitS += nowS() - now;
            }
            x.nextFake = std::max(x.nextFake + period, nowS() - period);
            now = f.now = nowS();
            f.render = true;
            f.period = static_cast<int64_t>(period * 1e9);
            f.displayTime = static_cast<int64_t>(now * 1e9);
        }
        else
        {
            XrFrameWaitInfo wi{XR_TYPE_FRAME_WAIT_INFO};
            XrFrameState fs{XR_TYPE_FRAME_STATE};
            const double waitStart = nowS();
            if (!ok(a.xrWaitFrame(x.session, &wi, &fs), "xrWaitFrame"))
                return false;
            x.waitS += nowS() - waitStart;
            XrFrameBeginInfo bi{XR_TYPE_FRAME_BEGIN_INFO};
            if (!ok(a.xrBeginFrame(x.session, &bi), "xrBeginFrame"))
                return false;
            now = f.now = nowS();
            f.submit = true;
            f.displayTime = fs.predictedDisplayTime;
            f.period = fs.predictedDisplayPeriod;
            f.render = fs.shouldRender || s.forceRender;
            x.periodMs = fs.predictedDisplayPeriod / 1e6;
            if (x.lastDisplay && fs.predictedDisplayPeriod > 0)
            {
                const double steps = static_cast<double>(fs.predictedDisplayTime - x.lastDisplay) / static_cast<double>(fs.predictedDisplayPeriod);
                if (steps > 1.5)
                    x.missed += static_cast<uint64_t>(steps - 0.5);
            }
            x.lastDisplay = fs.predictedDisplayTime;
        }
        const int state = x.state.load();
        x.focused = !x.fake && state == XR_SESSION_STATE_FOCUSED;
        f.focused = x.focused;
        // The head.
        float headQ[4] = {0, 0, 0, 1}, headP[3] = {0, 1.5f, 0};
        XrView views[2] = {{XR_TYPE_VIEW}, {XR_TYPE_VIEW}};
        bool located = false;
        if (f.submit && !s.forceRender)
        {
            XrViewLocateInfo li{XR_TYPE_VIEW_LOCATE_INFO};
            li.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
            li.displayTime = f.displayTime;
            li.space = x.local;
            XrViewState vs{XR_TYPE_VIEW_STATE};
            uint32_t vn = 0;
            if (XR_SUCCEEDED(a.xrLocateViews(x.session, &li, &vs, 2, &vn, views)) && vn == 2 && (vs.viewStateFlags & XR_VIEW_STATE_ORIENTATION_VALID_BIT) &&
                (vs.viewStateFlags & XR_VIEW_STATE_POSITION_VALID_BIT))
            {
                located = true;
                // the head: the eyes' middle, their orientation
                for (int i = 0; i < 3; ++i)
                    headP[i] = 0.5f * ((&views[0].pose.position.x)[i] + (&views[1].pose.position.x)[i]);
                std::memcpy(headQ, &views[0].pose.orientation, sizeof(headQ));
                static bool fovLogged = false;
                if (!fovLogged)
                {
                    fovLogged = true;
                    for (int e = 0; e < 2; ++e)
                        std::fprintf(stderr, "[vr] eye %d fov L %.1f R %.1f U %.1f D %.1f deg, at %.4f %.4f %.4f\n", e, views[e].fov.angleLeft * 57.29578,
                                     views[e].fov.angleRight * 57.29578, views[e].fov.angleUp * 57.29578, views[e].fov.angleDown * 57.29578, views[e].pose.position.x,
                                     views[e].pose.position.y, views[e].pose.position.z);
                    const float d[3] = {views[1].pose.position.x - views[0].pose.position.x, views[1].pose.position.y - views[0].pose.position.y,
                                        views[1].pose.position.z - views[0].pose.position.z};
                    std::fprintf(stderr, "[vr] eye separation %.1f mm\n", std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) * 1000.0);
                }
            }
        }
        if (s.forceRender || x.fake)
        {
            if (x.t0 < 0)
                x.t0 = now;
            syntheticHead(now - x.t0, headQ, headP);
            menuTest(now - x.t0);
            for (int e = 0; e < 2; ++e)
            {
                const float off[3] = {e == 0 ? -0.032f : 0.032f, 0, 0};
                float o[3];
                quatRotate(headQ, off, o);
                std::memcpy(&views[e].pose.orientation, headQ, sizeof(headQ));
                views[e].pose.position = {headP[0] + o[0], headP[1] + o[1], headP[2] + o[2]};
                float fov[4];
                syntheticFov(e, fov);
                views[e].fov = {fov[0], fov[1], fov[2], fov[3]};
            }
            located = true;
        }
        // (tests: the runtime's space changed under the scripted head: SOTC_VR_TEST_SPACE_JUMP=<s>:<yaw deg>:<dx>:<dz>[:<event s>],
        // the event told <event s> after the change, before it if negative)
        if ((s.forceRender || x.fake) && located)
        {
            static const char *spec = std::getenv("SOTC_VR_TEST_SPACE_JUMP");
            static float at = -1, yaw = 0, dx = 0, dz = 0, ev = 0;
            static int parsed = 0, told = 0;
            if (spec && !parsed && ++parsed)
                std::sscanf(spec, "%f:%f:%f:%f:%f", &at, &yaw, &dx, &dz, &ev);
            const double t = now - x.t0;
            if (at >= 0 && t >= at + ev && told == 0 && ++told)
                x.systemPending = true, x.systemAt = now;
            if (at >= 0 && t >= at)
            {
                float qy[4], q2[4], p2[3];
                quatYaw(-yaw * static_cast<float>(kPi / 180.0), qy);
                quatMul(qy, headQ, q2);
                const float d[3] = {headP[0] - dx, headP[1], headP[2] - dz};
                quatRotate(qy, d, p2);
                std::memcpy(headQ, q2, sizeof(q2)), std::memcpy(headP, p2, sizeof(p2));
                for (int e = 0; e < 2; ++e)
                {
                    const float off[3] = {e == 0 ? -0.032f : 0.032f, 0, 0};
                    float o[3];
                    quatRotate(headQ, off, o);
                    std::memcpy(&views[e].pose.orientation, headQ, sizeof(headQ));
                    views[e].pose.position = {headP[0] + o[0], headP[1] + o[1], headP[2] + o[2]};
                }
            }
        }
        // The runtime's own recentre (the headset's button): it moves and turns the local space itself, so the head's
        // pose jumps from one frame to the next. The play space is carried across the jump - the head keeps its place
        // and its turn in it, so nothing moves in the game - and the recentre below then runs from there. Before, the
        // recentre took the new pose against the old space's turn and the view came out turned by the space's own
        // turn (session of 2026-12-19: turned 63 degrees where the head had been 158 the other way).
        // The jump is told from a head's own move by its speed (over 10 m/s or 1500 degrees a second), or by any
        // change while the runtime's event is waiting; the event may come before the jump or after it.
        bool systemRecentre = false;
        if (located)
        {
            const float h = yawOf(headQ);
            // (not for a scripted head, whose turns are jumps of its own, unless the test asks for a space change)
            static const bool scripted = (s.forceRender || x.fake) && !std::getenv("SOTC_VR_TEST_SPACE_JUMP");
            // (not in the first second and a half of head poses: the first ones of a session come before the headset
            // has found itself, and the step from them to the real pose - 1.71 m in 17 ms at the start of the session
            // of 2026-12-19 - is no recentre)
            static unsigned posesSeen = 0;
            const bool settled = ++posesSeen > 130u || std::getenv("SOTC_VR_TEST_SPACE_JUMP") != nullptr;
            if (x.prevHave && !scripted && settled)
            {
                const double dt = std::clamp(now - x.prevAt, 0.004, 10.0);
                const float dy = std::remainder(h - x.prevYaw, static_cast<float>(2.0 * kPi));
                const double dist = std::sqrt(std::pow(headP[0] - x.prevP[0], 2.0) + std::pow(headP[1] - x.prevP[1], 2.0) + std::pow(headP[2] - x.prevP[2], 2.0));
                const bool fast = dt < 0.25 && ((dist > 0.12 && dist / dt > 10.0) || (std::fabs(dy) > 0.26 && std::fabs(dy) / dt > 26.0));
                const bool told = x.systemPending && (dist > 0.05 || std::fabs(dy) > 0.05);
                if (fast || told)
                {
                    // the play space carried over: the same turn and place for the head as the frame before
                    float qy[4], playPrev[3], back[3];
                    quatYaw(-x.yaw0, qy);
                    const float d[3] = {x.prevP[0] - x.origin[0], x.prevP[1] - x.origin[1], x.prevP[2] - x.origin[2]};
                    quatRotate(qy, d, playPrev);
                    x.yaw0 += dy;
                    quatYaw(x.yaw0, qy);
                    quatRotate(qy, playPrev, back);
                    for (int i = 0; i < 3; ++i)
                        x.origin[i] = headP[i] - back[i];
                    ++x.jumps;
                    std::fprintf(stderr, "[vr] the runtime's space changed under the head (%s): the head's pose jumped %.2f m and %.1f deg in %.0f ms; the play space is carried "
                                         "across it, so the view keeps its place and its way (%u such so far)\n",
                                 told ? "its recentre was announced" : "seen by the jump alone", dist, dy * 180.0 / kPi, dt * 1000.0, x.jumps);
                    x.jumpAt = now, x.systemPending = false;
                    x.recentrePending = true, systemRecentre = true;
                }
            }
            x.prevHave = true, x.prevYaw = h, x.prevAt = now;
            std::memcpy(x.prevP, headP, sizeof(x.prevP));
            if (x.systemPending && x.jumpAt >= 0 && x.systemAt - x.jumpAt < 1.0 && x.systemAt >= x.jumpAt)
                x.systemPending = false; // (the event of a jump already taken)
            if (x.systemPending && now - x.systemAt > 1.0)
                x.systemPending = false, x.recentrePending = true, systemRecentre = true; // (announced, and the pose did not change: a plain recentre)
        }
        // Recentre: once the app is really in view (0.4 s focused), on Menu held, on a system recentre; forced runs at once.
        if (x.recentreRequest.exchange(false))
            x.recentrePending = true;
        const bool inView = s.forceRender || x.fake || (x.focused && x.focusedSince > 0 && now - x.focusedSince >= 0.4);
        if (located && x.recentrePending && inView)
        {
            x.recentrePending = false;
            // (first person keeps looking the same way in the world: the game thread turns the play space by this)
            g_recentreYaw.store(g_recentreYaw.load() + static_cast<float>(yawOf(headQ) - x.yaw0));
            x.yaw0 = yawOf(headQ);
            std::memcpy(x.origin, headP, sizeof(x.origin));
            f.recentred = true;
            f.recentredSystem = systemRecentre;
            g_recentres.fetch_add(1, std::memory_order_relaxed);
            std::fprintf(stderr, "[vr] recentred%s: yaw %.1f deg, head at %.3f %.3f %.3f\n", systemRecentre ? " (the runtime's own)" : "", x.yaw0 * 180.0 / kPi, headP[0], headP[1], headP[2]);
        }
        if (!located)
            f.render = false;
        menuLoad();
        if (located)
            menuHead(headP, headQ);
        if (located && !x.fake && !s.forceRender)
            heightStep(now, headP[1], f.displayTime, f.recentred && !f.recentredSystem); // (the height is measured at the start and at the menu's recentre, not at the headset's own: there the player may be mid-move)
        // HEAD_LOCK: the play space's origin goes with the real head, so the head stays at the origin (the view on his
        // head) and the hands keep their places from the head. The layer goes out with the real pose (endFrame puts
        // this frame's origin back).
        if (located && (s.headLock == 1 || s.headLock == 2))
        {
            x.origin[0] = headP[0], x.origin[2] = headP[2];
            if (s.headLock == 1)
                x.origin[1] = headP[1];
        }
        // HEAD_LOCK lean: the origin stays where it is while the head is near it, so a lean or a duck moves the view
        // as the head moves. Past the leash for HEAD_LEASH_WAIT seconds (a step, or sitting down), or 1.75 times past
        // it at any moment, the origin glides to the head: the view is back on his body and the lean starts again
        // from there. A lean that comes back within the wait moves nothing.
        if (located && s.headLock == 3 && !f.recentred)
        {
            const double dt = x.leashLast >= 0 ? std::clamp(now - x.leashLast, 0.0, 0.1) : 0.0;
            const double dx = headP[0] - x.origin[0], dy = headP[1] - x.origin[1], dz = headP[2] - x.origin[2];
            const double flat = std::hypot(dx, dz), over = std::max(flat / s.headLeash, std::fabs(dy) / s.headLeashDown);
            if (x.leashGlideLeft > 0.0)
            {
                // (the rest of the way in the time left: a straight glide that ends on the head wherever it has gone)
                const double k = dt >= x.leashGlideLeft ? 1.0 : dt / x.leashGlideLeft;
                x.origin[0] += static_cast<float>(dx * k), x.origin[1] += static_cast<float>(dy * k), x.origin[2] += static_cast<float>(dz * k);
                x.leashGlideLeft = k >= 1.0 ? 0.0 : x.leashGlideLeft - dt;
                x.leashSince = -1, x.leashOut = false, x.leashFar = 0;
            }
            else
            {
                x.leashFarKept = std::max(x.leashFarKept, over <= 1.0 ? flat : 0.0);
                if (over > 1.0)
                {
                    if (x.leashSince < 0)
                        x.leashSince = now, x.leashFar = 0;
                    x.leashOut = true;
                    x.leashFar = std::max(x.leashFar, flat);
                    if (over > 1.75 || now - x.leashSince >= s.headLeashWait)
                    {
                        ++x.leashBacks;
                        if (x.leashBacks <= 200)
                            std::fprintf(stderr, "[vr-lock] the head is %.2f m from his body along the floor and %.2f %s (free within %.2f and %.2f) %s: the view %s back onto his body "
                                                 "(%llu times so far)\n",
                                         flat, std::fabs(dy), dy < 0 ? "down" : "up", static_cast<double>(s.headLeash), static_cast<double>(s.headLeashDown),
                                         over > 1.75 ? "at once, 1.75 times past" : "and has been past for the wait", s.headLeashGlide > 0.0f ? "glides" : "is put", x.leashBacks);
                        if (s.headLeashGlide > 0.0f)
                            x.leashGlideLeft = s.headLeashGlide;
                        else
                            std::memcpy(x.origin, headP, sizeof(x.origin));
                        x.leashSince = -1, x.leashOut = false;
                    }
                }
                else if (x.leashOut)
                {
                    // (a lean past the leash that came back in time)
                    ++x.leashLeans;
                    if (x.leashLeans <= 200)
                        std::fprintf(stderr, "[vr-lock] a lean went %.2f m from his body and came back within %.2f s: the view was left alone (%llu such leans so far)\n", x.leashFar,
                                     now - x.leashSince, x.leashLeans);
                    x.leashSince = -1, x.leashOut = false;
                }
            }
        }
        x.leashLast = now;
        for (int e = 0; e < 2; ++e)
        {
            float q[4], p[3];
            toPlay(&views[e].pose.orientation.x, &views[e].pose.position.x, q, p);
            std::memcpy(f.eye[e].quat, q, sizeof(q));
            std::memcpy(f.eye[e].pos, p, sizeof(p));
            f.eye[e].fov[0] = views[e].fov.angleLeft, f.eye[e].fov[1] = views[e].fov.angleRight;
            f.eye[e].fov[2] = views[e].fov.angleUp, f.eye[e].fov[3] = views[e].fov.angleDown;
            if (!(f.eye[e].fov[1] > f.eye[e].fov[0]) || !(f.eye[e].fov[2] > f.eye[e].fov[3]))
                syntheticFov(e, f.eye[e].fov);
        }
        {
            float q[4], p[3];
            toPlay(headQ, headP, q, p);
            std::memcpy(f.head.quat, q, sizeof(q));
            std::memcpy(f.head.pos, p, sizeof(p));
        }
        if (located)
            publishCullView(f);
        // head_translation: the head centre's movement scaled, the eye offsets kept.
        if (s.headTranslation != 1.0f)
            for (int e = 0; e < 2; ++e)
                for (int i = 0; i < 3; ++i)
                    f.eye[e].pos[i] = f.head.pos[i] * s.headTranslation + (f.eye[e].pos[i] - f.head.pos[i]);
        // The hands: the controllers' grip poses (a scripted pair in a session without a headset, FAKE_HANDS).
        {
            Hand hands[2];
            float scripted[2] = {0, 0};
            if (f.submit && !s.forceRender && g_act.attached)
            {
                for (int h = 0; h < 2; ++h)
                {
                    XrSpaceLocation loc{XR_TYPE_SPACE_LOCATION};
                    if (g_act.handSpace[h] && XR_SUCCEEDED(a.xrLocateSpace(g_act.handSpace[h], x.local, f.displayTime, &loc)) &&
                        (loc.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT) && (loc.locationFlags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT))
                    {
                        toPlay(&loc.pose.orientation.x, &loc.pose.position.x, hands[h].quat, hands[h].pos);
                        hands[h].valid = true;
                        // (its height over the room's floor, for a reach down to the fur at his feet: CLIMB_LOW)
                        XrSpaceLocation fl{XR_TYPE_SPACE_LOCATION};
                        g_handFloor[h].store(x.stage && XR_SUCCEEDED(a.xrLocateSpace(g_act.handSpace[h], x.stage, f.displayTime, &fl)) &&
                                                     (fl.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT)
                                                 ? fl.pose.position.y
                                                 : -1.0f,
                                             std::memory_order_relaxed);
                        hands[h].grip = g_pl.grip[h];
                        hands[h].trigger = g_pl.trigger[h];
                    }
                }
            }
            else if ((s.forceRender || x.fake) && s.fakeHands)
                fakeHands(now - x.t0, hands, scripted);
            // GRIP_PITCH (the menu's Controller angle): each pose turned about the controller's own side axis (+x),
            // + tipping its top forward. The play space differs from the runtime's by a turn about the vertical alone
            // (toPlay), so a turn in the controller's own frame is a multiplication on the right here too.
            if (s.gripPitchDeg != 0.0f)
            {
                const float half = -s.gripPitchDeg * static_cast<float>(kPi / 360.0), r[4] = {std::sin(half), 0.0f, 0.0f, std::cos(half)};
                for (int h = 0; h < 2; ++h)
                    if (hands[h].valid)
                    {
                        float q[4];
                        quatMul(hands[h].quat, r, q);
                        std::memcpy(hands[h].quat, q, sizeof(q));
                    }
            }
            for (int h = 0; h < 2; ++h)
            {
                g_handsNow[h] = hands[h];
                static bool was[2] = {false, false};
                if (hands[h].valid != was[h])
                {
                    was[h] = hands[h].valid;
                    static int told = 0;
                    if (told < 12 && ++told)
                        std::fprintf(stderr, "[vr-hands] the %s controller is %s (at %.2f %.2f %.2f from the play space's origin)\n", h ? "right" : "left",
                                     hands[h].valid ? "tracked" : "not tracked", hands[h].pos[0], hands[h].pos[1], hands[h].pos[2]);
                }
            }
            g_headNow = f.head;
            {
                std::lock_guard<std::mutex> lock(g_cullMutex);
                g_hands[0] = hands[0], g_hands[1] = hands[1];
            }
            if (x.fake)
            {
                holsterStep(f.head, hands, scripted, now);
                for (int h = 0; h < 2; ++h)
                    g_gripHeld[h].store(scripted[h] > 0.6f && !g_hol.taken[h] && !g_handTaken[h].load(std::memory_order_relaxed), std::memory_order_relaxed);
            }
        }
        if (!x.fake)
            readPad(x.focused && !s.forceRender, now);
        f.index = x.index++;
        return true;
    }

    uint32_t acquire(int eye)
    {
        if (x.fake)
            return 0;
        Chain &c = x.eyes[eye];
        XrSwapchainImageAcquireInfo ai{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
        if (!ok(a.xrAcquireSwapchainImage(c.chain, &ai, &c.index), "xrAcquireSwapchainImage"))
            return 0;
        XrSwapchainImageWaitInfo wi{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
        wi.timeout = XR_INFINITE_DURATION;
        if (!ok(a.xrWaitSwapchainImage(c.chain, &wi), "xrWaitSwapchainImage"))
            return 0;
        c.acquired = true;
        return c.index < c.images.size() ? c.images[c.index] : 0;
    }

    void release(int eye)
    {
        if (x.fake)
            return;
        Chain &c = x.eyes[eye];
        if (!c.acquired)
            return;
        XrSwapchainImageReleaseInfo ri{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
        a.xrReleaseSwapchainImage(c.chain, &ri);
        c.acquired = false;
    }

    void endFrame(const Frame &f, bool drawn, uint32_t w, uint32_t h)
    {
        ++x.frames;
        if (!f.submit)
            return;
        XrCompositionLayerProjectionView pv[2] = {{XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW}, {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW}};
        XrCompositionLayerProjection layer{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
        XrCompositionLayerQuad panel{XR_TYPE_COMPOSITION_LAYER_QUAD};
        const XrCompositionLayerBaseHeader *layers[2] = {reinterpret_cast<const XrCompositionLayerBaseHeader *>(&layer), nullptr};
        XrFrameEndInfo ei{XR_TYPE_FRAME_END_INFO};
        ei.displayTime = f.displayTime;
        ei.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
        if (drawn)
        {
            // Each view with the pose it was drawn from, back in the local space (the recentre's inverse).
            float qy[4];
            quatYaw(x.yaw0, qy);
            const float k = settings().headTranslation;
            for (int e = 0; e < 2; ++e)
            {
                // (head_translation scaled the head centre: undo it, so the layer has the real eye)
                float pe[3];
                for (int i = 0; i < 3; ++i)
                    pe[i] = k != 1.0f && k > 0.0f ? f.head.pos[i] + (f.eye[e].pos[i] - f.head.pos[i] * k) : f.eye[e].pos[i];
                float q[4], p[3];
                quatMul(qy, f.eye[e].quat, q);
                quatRotate(qy, pe, p);
                pv[e].pose.orientation = {q[0], q[1], q[2], q[3]};
                pv[e].pose.position = {p[0] + x.origin[0], p[1] + x.origin[1], p[2] + x.origin[2]};
                pv[e].fov = {f.eye[e].fov[0], f.eye[e].fov[1], f.eye[e].fov[2], f.eye[e].fov[3]};
                pv[e].subImage.swapchain = x.eyes[e].chain;
                pv[e].subImage.imageRect = {{0, 0}, {static_cast<int32_t>(w), static_cast<int32_t>(h)}};
                pv[e].subImage.imageArrayIndex = 0;
            }
            layer.space = x.local;
            layer.viewCount = 2;
            layer.views = pv;
            ei.layerCount = 1;
            ei.layers = layers;
            ++x.submitted;
        }
        // (the VR menu's panel, over the game's picture; also when no game picture goes out this frame)
        if (g_menu.open && g_menu.ready && !x.fake)
        {
            panel.layerFlags = 0;
            panel.space = x.local;
            panel.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
            panel.subImage.swapchain = g_menu.chain;
            panel.subImage.imageRect = {{0, 0}, {static_cast<int32_t>(kMenuW), static_cast<int32_t>(kMenuH)}};
            panel.subImage.imageArrayIndex = 0;
            panel.pose = g_menu.pose;
            panel.size = {0.9f, 0.9f};
            layers[ei.layerCount] = reinterpret_cast<const XrCompositionLayerBaseHeader *>(&panel);
            ei.layers = layers + (ei.layerCount == 0 ? 1 : 0);
            if (ei.layerCount == 0)
                layers[1] = reinterpret_cast<const XrCompositionLayerBaseHeader *>(&panel);
            ++ei.layerCount;
        }
        const bool withPanel = g_menu.open && g_menu.ready && !x.fake;
        if (!ok(a.xrEndFrame(x.session, &ei), "xrEndFrame") && withPanel)
        {
            // (the headset refused the frame with the panel in it: the panel is given up, the menu closes itself
            // and Menu held is the recentre again)
            g_menu.failed = true;
            std::fprintf(stderr, "[vr-menu] the headset refused a frame with the panel: the menu is off for this session\n");
        }
    }

    bool menuAcquire(uint32_t &texture, const uint8_t *&pixels, uint32_t &w, uint32_t &h)
    {
        w = kMenuW, h = kMenuH;
        return menuAcquireInner(texture, pixels);
    }
    void menuReleased() { menuReleasedInner(); }

    namespace
    {
        std::atomic<const char *> g_gameWhere{"not seen yet"};
        std::atomic<unsigned long> g_gameThread{0};
        std::atomic<uint64_t> g_gameMarks{0};
        std::atomic<void (*)()> g_stallMore{nullptr};
        // (the game thread's call stack, read while it is held still: no printing and no lock is taken until it runs
        // again, since it may be the one that holds the log's)
        int threadStack(unsigned long tid, uint64_t *out, int most)
        {
            HANDLE th = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, tid);
            if (!th)
                return -1;
            int n = 0;
            if (SuspendThread(th) != static_cast<DWORD>(-1))
            {
                CONTEXT c;
                std::memset(&c, 0, sizeof c);
                c.ContextFlags = CONTEXT_FULL;
                if (GetThreadContext(th, &c))
                    while (n < most && c.Rip)
                    {
                        out[n++] = c.Rip;
                        DWORD64 base = 0;
                        PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(c.Rip, &base, nullptr);
                        if (!fn)
                        {
                            if (IsBadReadPtr(reinterpret_cast<const void *>(c.Rsp), 8))
                                break;
                            c.Rip = *reinterpret_cast<const DWORD64 *>(c.Rsp), c.Rsp += 8;
                        }
                        else
                        {
                            void *data = nullptr;
                            DWORD64 frame = 0;
                            RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, fn, &c, &data, &frame, nullptr);
                        }
                    }
                ResumeThread(th);
            }
            CloseHandle(th);
            return n;
        }
        void printStack(const char *tag, const uint64_t *at, int n)
        {
            for (int i = 0; i < n; ++i)
            {
                HMODULE mod = nullptr;
                char name[MAX_PATH] = "?";
                if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCSTR>(at[i]), &mod) && mod)
                    GetModuleFileNameA(mod, name, sizeof name);
                const char *base = std::strrchr(name, '\\');
                std::fprintf(stderr, "[vr-stall]   %s#%d %s+0x%llx\n", tag, i, base ? base + 1 : name, static_cast<unsigned long long>(at[i] - reinterpret_cast<uint64_t>(mod)));
            }
        }
        // Two reports for one stall: after 3 s (at most six a session: loads and held cuts may pause that long) and
        // after 15 s (always; with the first it tells stuck from slow). Each: the mod's last door on the game
        // thread, that thread's call stack, every other thread's, and the game's own threads from its scheduler.
        void stallReport(double gone, int stage)
        {
            const unsigned long tid = g_gameThread.load(std::memory_order_relaxed);
            uint64_t at[48];
            const int n = tid ? threadStack(tid, at, 48) : 0;
            std::fprintf(stderr, "[vr-stall] no new game frame for %.1f s (report %d of 2). The game thread's last door of the mod: \"%s\". Its call stack, innermost first:\n", gone, stage,
                         g_gameWhere.load(std::memory_order_relaxed));
            printStack("", at, n);
            if (n <= 0)
                std::fprintf(stderr, "[vr-stall]   (the stack could not be read: %s)\n", tid ? "the thread would not open or stop" : "the game thread has not passed a door yet");
            const DWORD me = GetCurrentThreadId(), pid = GetCurrentProcessId();
            HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
            if (snap != INVALID_HANDLE_VALUE)
            {
                THREADENTRY32 te;
                te.dwSize = sizeof te;
                int shown = 0;
                for (BOOL ok = Thread32First(snap, &te); ok && shown < 40; ok = Thread32Next(snap, &te))
                {
                    if (te.th32OwnerProcessID != pid || te.th32ThreadID == me || te.th32ThreadID == tid)
                        continue;
                    const int m = threadStack(te.th32ThreadID, at, 10);
                    char tag[40];
                    std::snprintf(tag, sizeof tag, "thread %lu ", static_cast<unsigned long>(te.th32ThreadID));
                    printStack(tag, at, std::max(0, m));
                    ++shown;
                }
                CloseHandle(snap);
            }
            if (void (*more)() = g_stallMore.load(std::memory_order_relaxed))
                more();
            std::fprintf(stderr, "[vr-stall] end of report %d\n", stage);
        }
        void stallWatch(bool fresh)
        {
            static double lastFresh = 0;
            static int stage = 0, early = 0, late = 0;
            const double now = clockSeconds();
            if (fresh || lastFresh == 0.0)
            {
                if (stage > 0)
                    std::fprintf(stderr, "[vr-stall] game frames again after %.1f s without one\n", now - lastFresh);
                lastFresh = now, stage = 0;
                return;
            }
            static const double limit = env("SOTC_VR_STALL_SECONDS") ? std::atof(env("SOTC_VR_STALL_SECONDS")) : 3.0;
            if (limit <= 0.0)
                return;
            if (stage == 0 && now - lastFresh >= limit)
            {
                stage = 1;
                if (early++ < 6)
                    stallReport(now - lastFresh, 1);
            }
            else if (stage == 1 && now - lastFresh >= 5.0 * limit)
            {
                stage = 2;
                if (late++ < 20)
                    stallReport(now - lastFresh, 2);
            }
        }
    }
    void setStallReporter(void (*more)()) { g_stallMore.store(more, std::memory_order_relaxed); }
    void gameThreadMark(const char *where)
    {
        if (!g_gameThread.load(std::memory_order_relaxed))
            g_gameThread.store(GetCurrentThreadId(), std::memory_order_relaxed);
        g_gameWhere.store(where, std::memory_order_relaxed);
        g_gameMarks.fetch_add(1, std::memory_order_relaxed);
    }

    void notePerf(const PerfNote &n)
    {
        stallWatch(n.fresh || n.handed); // (a frame held back while a cut loads is the game alive: no stall)
        x.eyeCpuS += n.busyMs / 1e3;
        x.eyeCpuMax = std::max(x.eyeCpuMax, n.busyMs / 1e3);
        if (n.gpuMs > 0)
            x.gpuS += n.gpuMs / 1e3, ++x.gpuN;
        if (n.w)
            x.drawnW = n.w, x.drawnH = n.h;
        x.meshes = n.meshes, x.textures = n.textures;
        x.fresh += n.fresh ? 1u : 0u;
        x.reused += n.reused ? 1u : 0u;
        x.draws += n.draws;
        x.culled += n.culled;
        x.flatS += n.flatMs / 1e3, x.hudS += n.hudMs / 1e3, x.eyesS += n.eyesMs / 1e3, x.finishS += n.finishMs / 1e3;
        if (n.scene)
            ++x.scenes[n.scene[0] == 'p' ? 0 : n.scene[0] == 's' ? 1 : 2];
    }

    void stop()
    {
        if (x.fake)
        {
            x.exists = x.running = false;
            std::fprintf(stderr, "[vr] fake session ended\n");
            return;
        }
        if (x.session && x.running)
        {
            a.xrRequestExitSession(x.session);
            // keep polling until it stops (a second at most)
            const double until = nowS() + 1.0;
            while (x.running && nowS() < until)
            {
                pollEvents();
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        }
        for (Chain &c : x.eyes)
            if (c.chain)
                a.xrDestroySwapchain(c.chain), c.chain = XR_NULL_HANDLE;
        for (int h = 0; h < 2; ++h)
            if (g_act.handSpace[h])
                a.xrDestroySpace(g_act.handSpace[h]);
        if (g_act.set)
            a.xrDestroyActionSet(g_act.set), g_act = Actions{};
        if (x.stage)
            a.xrDestroySpace(x.stage), x.stage = XR_NULL_HANDLE;
        if (x.local)
            a.xrDestroySpace(x.local), x.local = XR_NULL_HANDLE;
        if (x.session)
            a.xrDestroySession(x.session), x.session = XR_NULL_HANDLE;
        if (x.instance)
            a.xrDestroyInstance(x.instance), x.instance = XR_NULL_HANDLE;
        x.exists = false;
        x.running = false;
        std::lock_guard<std::mutex> lock(g_padMutex);
        g_padLive = false;
        g_padButtons = 0;
        std::fprintf(stderr, "[vr] OpenXR shut down%s\n", x.safety ? " (SAFETY stop)" : "");
    }

    double clockSeconds() { return nowS(); }

    void testStartDelay()
    {
        if (const int ms = settings().startDelayMs)
        {
            std::fprintf(stderr, "[vr] test: the render thread waits %d ms before its first frame (SOTC_VR_START_DELAY_MS)\n", ms);
            Sleep(static_cast<DWORD>(ms));
        }
    }

    void makeDir(const char *path)
    {
        if (path && *path)
            CreateDirectoryA(path, nullptr);
    }

    // ---------------------------------------------------------------- the game's side
    bool held()
    {
        if (!enabled() || !settings().hold || !x.exists || x.fake || settings().forceRender)
            return false;
        const int s = x.state.load();
        return s != XR_SESSION_STATE_FOCUSED && s != XR_SESSION_STATE_STOPPING && s != XR_SESSION_STATE_EXITING && s != XR_SESSION_STATE_LOSS_PENDING &&
               !x.quit.load();
    }

    void holdWhileUnfocused()
    {
        if (!held())
            return;
        std::fprintf(stderr, "[vr] not focused: the game holds\n");
        const double start = nowS();
        while (held())
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        std::fprintf(stderr, "[vr] headset focused: the game goes on (held %.1f s)\n", nowS() - start);
    }

    bool pad(uint32_t &buttons, float axes[4])
    {
        std::lock_guard<std::mutex> lock(g_padMutex);
        buttons = g_padButtons;
        for (int i = 0; i < 4; ++i)
            axes[i] = g_padAxes[i];
        // (tests, SOTC_VR_FAKE_B=<every, s>,<held, s>: B on the player's own controller)
        if (static const char *fb = std::getenv("SOTC_VR_FAKE_B"); fb && *fb)
        {
            static const double every = std::max(0.5, std::atof(fb)), held = std::strchr(fb, ',') ? std::atof(std::strchr(fb, ',') + 1) : 0.15;
            if (std::fmod(nowS(), every) < held)
                buttons |= kTriangle;
        }
        const bool asks = menuIsOpen() || g_gameDialog.load(std::memory_order_relaxed); // (a menu or a save question takes the player's own B)
        g_jumpAsked.store((buttons & kTriangle) != 0u && !asks, std::memory_order_relaxed);
        if (const double at = g_blockAt.load(std::memory_order_relaxed); at >= 0.0 && nowS() - at < 0.2 && !asks)
            buttons &= ~kTriangle;
        // (buttons the mod itself presses: a holster's weapon change)
        // (none of them while the VR menu is open: a swing or a squeeze made over the menu is not the game's; nor while
        // the game asks its save questions: a held string or sword would answer them)
        const bool own = menuIsOpen() || g_gameDialog.load(std::memory_order_relaxed);
        const uint32_t pressed = own ? 0u
                                              : (nowS() < g_virtualUntil.load(std::memory_order_relaxed) ? g_virtualButtons.load(std::memory_order_relaxed) : 0u) |
                                                    g_heldButtons.load(std::memory_order_relaxed);
        buttons |= pressed;
        // (tests: the left stick pushed by the mod itself, as a controller's: right, and forward where the head looks)
        const bool stick = g_stickOn.load(std::memory_order_relaxed);
        if (stick)
            axes[0] = g_stickX.load(std::memory_order_relaxed), axes[1] = -g_stickF.load(std::memory_order_relaxed);
        // (a pull of the hands while he hangs, on top of the player's own stick)
        const float cx = own ? 0.0f : g_climbX.load(std::memory_order_relaxed), cf = own ? 0.0f : g_climbF.load(std::memory_order_relaxed);
        const bool climb = cx != 0.0f || cf != 0.0f;
        g_ownX.store(axes[0], std::memory_order_relaxed), g_ownF.store(-axes[1], std::memory_order_relaxed);
        if (climb)
            axes[0] = std::clamp(axes[0] + cx, -1.0f, 1.0f), axes[1] = std::clamp(axes[1] - cf, -1.0f, 1.0f);
        // (JUMP_GAZE: while Triangle goes to the game, and 0.35 s after, the stick is the way the head looks and not
        // the player's own or a pull's. Only with an aim the game thread set within the last 0.2 s: none in a menu,
        // a cutscene, on the horse.)
        const double t = nowS();
        const bool tri = (buttons & kTriangle) != 0u && !menuIsOpen();
        const bool aimed = g_jumpValid.load(std::memory_order_relaxed) && t - g_jumpSetAt.load(std::memory_order_relaxed) < 0.2 && !menuIsOpen();
        static bool triWas = false; // (under the pad's lock)
        static double leadUntil = -1.0, pulseUntil = -1.0;
        if (const float lead = g_jumpLead.load(std::memory_order_relaxed); tri && !triWas && aimed && lead > 0.0f)
            leadUntil = t + lead, pulseUntil = t + lead + 0.12;
        triWas = tri;
        if (aimed && t < leadUntil)
            buttons &= ~kTriangle; // the stick turns him first
        else if (aimed && t < pulseUntil)
            buttons |= kTriangle; // (a tap shorter than the lead still jumps)
        if ((tri || t < pulseUntil) && aimed)
            g_jumpUntil.store(t + 0.35, std::memory_order_relaxed);
        g_jumpDown.store(tri || (aimed && t < pulseUntil), std::memory_order_relaxed);
        const bool jump = aimed && t < g_jumpUntil.load(std::memory_order_relaxed);
        if (jump)
            axes[0] = g_jumpX.load(std::memory_order_relaxed), axes[1] = -g_jumpF.load(std::memory_order_relaxed);
        // (while he pulls himself onto a top the stick is at rest: any push of it there drops him back, see vr_body)
        if (const double m = g_muteAt.load(std::memory_order_relaxed); m >= 0.0 && t - m < 0.2 && !menuIsOpen())
            axes[0] = axes[1] = 0.0f;
        return g_padLive || pressed != 0u || stick || climb || jump;
    }
}

#else // !PS2X_VR

namespace native_vr
{
    bool enabled() { return false; }
    void setCameraReader(CameraReader) {}
    FrameCamera takeFrameCamera() { return {}; }
    void holdWhileUnfocused() {}
    bool held() { return false; }
    bool pad(uint32_t &buttons, float axes[4])
    {
        buttons = 0;
        axes[0] = axes[1] = axes[2] = axes[3] = 0.0f;
        return false;
    }
}

#endif
