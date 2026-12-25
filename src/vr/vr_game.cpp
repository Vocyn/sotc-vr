// The VR mod's game-side hooks (milestone 1).
//
// 1. Hands each finished game frame's camera to the VR module. The camera context's address comes from our own hook
//    on iosgluGetCameraContext; the matrices are read when the renderer ends the frame (native_vr::takeFrameCamera,
//    called on the game thread from the GL backend's endFrame), which is the moment sotc-vr reads them too
//    (astromaddie/sotc-vr commit 256b05a, sotc_native.cpp).
// 2. Makes the game cull and draw for where the head looks (vrwide below), so nothing is missing at the eyes' edges.
//    Ported from astromaddie/sotc-vr (GPL-3.0) commits a497d3f and 4350186, game/overrides/sotc_native.cpp (vrwide).
//    Changed: sotc-vr calls it from its own early-camera override; this port has none, so it hangs on a hook of the
//    camera manager itself. The head view for depth keys and levels of detail (sotc-vr's vrHeadView) is not ported:
//    those routines are the game's own recompiled code here.
//
// Addresses are for the USA disc (SCUS-97472), port 1.2.38.
#include "ps2_runtime.h"
#include "ps2_runtime_macros.h"
#include "game_overrides.h"

#include "native_vr.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// vr_body.cpp: first person
void sotcVrBodyCameraBuilt(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, const native_vr::FrameCamera &cam, float bars);
const native_vr::Anchor &sotcVrBodyAnchor(bool *cut);
void sotcVrBodyFrameEnd();
bool sotcVrCutWas(PS2Runtime *runtime);
void sotcVrCutNote(PS2Runtime *runtime, int which, bool was);
bool sotcVrFinishManager(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t back, uint32_t sp);

namespace
{
    constexpr uint32_t kGetCameraContext = 0x0108F518u; // iosgluGetCameraContext (gamecore)
    constexpr uint32_t kCameraManager = 0x0141D280u;    // doit_cameraman_manager: builds the camera context each frame
    constexpr uint32_t kCameraBlur = 0x0108B188u;       // cameraBlur
    constexpr uint32_t kDepthOfField = 0x010874E8u;     // depthOfField
    constexpr uint32_t kCameraClip = 0x5A0u;            // camera context: projection x view (what the port's shadows read)
    constexpr uint32_t kCameraView = 0x1A0u;            // camera context: world to camera
    constexpr uint32_t kDemoBarFade = 0x01465A68u;      // float read by getDemoBarFade (0x01346300): 0 in play, up to 1 in cutscenes
    constexpr uint32_t kContextTable = 0x0122A8F0u;     // get_cur_camera_context: table[*kContextIndex]
    constexpr uint32_t kContextIndex = 0x0118FE4Cu;

    PS2Runtime::RecompiledFunction g_cameraOriginal = nullptr;
    PS2Runtime::RecompiledFunction g_managerOriginal = nullptr;
    uint8_t *g_ram = nullptr;
    uint32_t g_cameraContext = 0;
    uint64_t g_frame = 0;

    // What the hooks saw (the log's [vr-cull] line): proof that they fire, and where in the frame.
    struct HookStats
    {
        uint64_t manager = 0, managerUnfinished = 0; // the camera manager's calls; those that came back before its end
        uint64_t blur = 0, dof = 0, effectUnfinished = 0;
        uint64_t cameraCalls = 0, cameraCallsBeforeManager = 0; // iosgluGetCameraContext calls; those before the frame's manager call
        uint64_t framesWithoutManager = 0, framesManagerTwice = 0;
        uint32_t managerThisFrame = 0;
    } g_stats;

    float real(uint32_t address)
    {
        float v;
        std::memcpy(&v, g_ram + (address & 0x1FFFFFCu), 4);
        return v;
    }
    uint32_t raw32(uint32_t address)
    {
        uint32_t v;
        std::memcpy(&v, g_ram + (address & 0x1FFFFFCu), 4);
        return v;
    }

    // ---- The game culls and draws for where the head looks ----
    // The game culls every model, part, particle system and immediate primitive against its camera context's matrices,
    // and its camera is 50 x 41 degrees while the eyes see about 100 and turn anywhere. Right after the camera manager
    // builds the context, the context's display projections are turned to where the head looks now and widened to the
    // eyes' fov plus a margin: every projection-like matrix M (clip out) becomes Wm x M with Wm = D x P x B x P^-1
    // (P the game's projection +0x1E0, B the head's turn from the game camera in camera space, D the widening in clip
    // x and y), and the screen products are made again from them. The view (+0x1A0), the eye (+0x140), the lens factor
    // (+0xC) and +0x80 / +0xC0 stay the game's: they are what the game's logic reads. The frame's draws then carry the
    // wide camera's clip; the eye path maps them back with Wm^-1 (native_vr::intrinsics). Not while the cutscene bars
    // are up, in the identity test or with SOTC_VR_CULL=game.
    namespace vrwide
    {
        constexpr uint32_t kFields[] = {0x40u, 0x100u, 0x1E0u, 0x220u, 0x260u, 0x2A0u, 0x360u, 0x420u, 0x4A0u, 0x4E0u, 0x520u, 0x560u, 0x5A0u, 0x5E0u, 0x660u};
        constexpr int kN = static_cast<int>(sizeof(kFields) / sizeof(kFields[0]));
        enum : int { kF40, kF100, kF1E0, kF220, kF260, kF2A0, kF360, kF420, kF4A0, kF4E0, kF520, kF560, kF5A0, kF5E0, kF660 };
        struct State
        {
            uint32_t ctx = 0;
            bool wide = false;        // the context holds our matrices (written)
            bool ranThisFrame = false;
            float saved[kN][16] = {}; // the game's own, as the camera manager left them
            float written[16] = {};   // our +0x1E0 (to tell a context the game rebuilt from ours)
            float wideInv[16] = {};
            // First person: the head's camera is also moved to Wander's head, so it is a camera of its own: its view
            // (B x the game's) is handed to the eyes with the clip as written.
            bool own = false;
            float ownView[16] = {}, ownClip[16] = {};
            uint64_t applies = 0, wides = 0, owns = 0, rebuiltMiss = 0;
        };
        State g;
        bool on = false; // the hooks are in and SOTC_VR_CULL is not `game`
        inline void load(uint32_t a, float m[16]) { std::memcpy(m, g_ram + (a & 0x1FFFFFCu), 64); }
        inline void store(uint32_t a, const float m[16]) { std::memcpy(g_ram + (a & 0x1FFFFFCu), m, 64); }
        // 4 x 4, column-major as the PS2 keeps them (element r, c at [c * 4 + r])
        inline void mul(const double a[16], const double b[16], double o[16])
        {
            double t[16];
            for (int c = 0; c < 4; ++c)
                for (int r = 0; r < 4; ++r)
                    t[c * 4 + r] = a[r] * b[c * 4] + a[4 + r] * b[c * 4 + 1] + a[8 + r] * b[c * 4 + 2] + a[12 + r] * b[c * 4 + 3];
            std::memcpy(o, t, sizeof(t));
        }
        bool inv(const double m[16], double o[16])
        {
            double a[4][8];
            for (int r = 0; r < 4; ++r)
                for (int c = 0; c < 4; ++c)
                    a[r][c] = m[c * 4 + r], a[r][c + 4] = r == c ? 1.0 : 0.0;
            for (int c = 0; c < 4; ++c)
            {
                int p = c;
                for (int r = c + 1; r < 4; ++r)
                    if (std::fabs(a[r][c]) > std::fabs(a[p][c]))
                        p = r;
                if (std::fabs(a[p][c]) < 1e-12)
                    return false;
                if (p != c)
                    for (int k = 0; k < 8; ++k)
                        std::swap(a[p][k], a[c][k]);
                const double d = 1.0 / a[c][c];
                for (int k = 0; k < 8; ++k)
                    a[c][k] *= d;
                for (int r = 0; r < 4; ++r)
                    if (r != c)
                    {
                        const double f = a[r][c];
                        for (int k = 0; k < 8; ++k)
                            a[r][k] -= f * a[c][k];
                    }
            }
            for (int r = 0; r < 4; ++r)
                for (int c = 0; c < 4; ++c)
                    o[c * 4 + r] = a[r][c + 4];
            return true;
        }
        inline void toD(const float m[16], double o[16])
        {
            for (int i = 0; i < 16; ++i)
                o[i] = m[i];
        }
        inline void toF(const double m[16], float o[16])
        {
            for (int i = 0; i < 16; ++i)
                o[i] = static_cast<float>(m[i]);
        }

        // After the camera manager, and at a frame's end when it didn't run that frame.
        void apply()
        {
            g.ranThisFrame = true;
            const uint32_t cam = raw32(kContextTable + (raw32(kContextIndex) << 2)) & 0x1FFFFFFFu;
            if (!cam || (cam & 0xFu) != 0u || cam + 0x6A0u > PS2_RAM_SIZE)
            {
                g.wide = false;
                return;
            }
            float cur[16];
            load(cam + 0x1E0u, cur);
            if (g.wide && g.ctx == cam && std::memcmp(cur, g.written, 64) == 0)
            {
                // not built again since we wrote it: the game's own back first
                for (int i = 0; i < kN; ++i)
                    store(cam + kFields[i], g.saved[i]);
                ++g.rebuiltMiss;
            }
            g.wide = g.own = false;
            g.ctx = cam;
            for (int i = 0; i < kN; ++i)
                load(cam + kFields[i], g.saved[i]);
            ++g.applies;
            const float bars = real(kDemoBarFade);
            float q[4], t[4]; // the head; tangents left, right, up, down
            // (cutscenes on the flat screen keep the game's own camera; in 3D they are culled for the head like play)
            if ((bars > 0.0f && native_vr::settings().cinema) || !native_vr::cullView(q, t))
                return;
            native_vr::FrameCamera fc;
            std::memcpy(fc.clip, g.saved[kF5A0], 64);
            load(cam + kCameraView, fc.view);
            fc.valid = true;
            fc.anchor = sotcVrBodyAnchor(nullptr); // first person: the play space is at Wander's head, not on this camera
            for (int i = 0; i < 16; ++i)
                if (!std::isfinite(fc.clip[i]) || !std::isfinite(fc.view[i]))
                    return;
            const native_vr::Intrinsics in = native_vr::intrinsics(fc);
            if (!in.ok || !(std::fabs(in.fx) > 1e-3f) || !(std::fabs(in.fy) > 1e-3f))
                return;
            // The head's turn (play space, x right, y up, z back) from the levelled game camera: B maps a game camera
            // space point to where the same direction from the head lies in front of the game camera.
            const double x = q[0], y = q[1], z = q[2], w = q[3];
            const double R[9] = {1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w),
                                 2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w),
                                 2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)}; // rows: play from head
            double Bc[9]; // canonical (game camera, x right, y up, z back) -> the head's: R^T x level
            for (int r = 0; r < 3; ++r)
                for (int c = 0; c < 3; ++c)
                    Bc[r * 3 + c] = R[0 * 3 + r] * in.level[0 * 3 + c] + R[1 * 3 + r] * in.level[1 * 3 + c] + R[2 * 3 + r] * in.level[2 * 3 + c];
            double B[16] = {};
            for (int r = 0; r < 3; ++r)
                for (int c = 0; c < 3; ++c)
                    B[c * 4 + r] = in.sign[r] * Bc[r * 3 + c] * in.sign[c];
            B[15] = 1.0;
            const bool own = fc.anchor.valid;
            // First person, a switch that is OFF (CULL_BACK 0): the camera put behind the head's line (game units) and
            // above it (CULL_UP). With the camera at the eyes the game leaves his whole body out, hands and sword with
            // it, whenever the head looks level or up: his body is right under the eyes, not before the camera (runs
            // hand-a, hand-c, hand-d; the same in build 04446b75). A camera behind the head has all that the eyes see
            // inside its view while up is less than twice back, and his body before it: with 0.6 his hands are drawn
            // looking level and 30 degrees up, the eyes' pictures keep their place (the eyes are placed from this
            // camera's own view) and the per-eye culling check finds no pixel changed (351 checks, run cull-chk).
            // But the picture comes out a quarter darker, by the same amount for 0.15 back as for 1.0 (runs brd-0,
            // brd-new, brd-hi, brd-lo), and in the headset the light turned over as the head moved (session of
            // 2026-12-18). The cause was his shadow: it is built for this camera, and the stencil count turned over
            // with the eye inside the shadow's volume (runs sh-0, sh-0.6; cured for the eyes in the renderer, run
            // sc-fail). His body is kept in the picture another way now (KEEP_BODY, vr_body.cpp), so the switch stays
            // off. Moving only the two world-to-clip matrices (+0x5A0, +0x5E0) is wrong: the
            // world is drawn through +0x5A0 and stood apart from his body (build c4f5c5b0).
            double Bo[16];
            const double back = own ? native_vr::settings().cullBack : 0.0, up = back > 0.0 ? native_vr::settings().cullUp : 0.0;
            if (own)
            {
                // ... and moved to where the head is: head space (game units) = Bc (q - origin) - R^T head / scale
                float hp[3], hq[4];
                if (!native_vr::headPose(hp, hq))
                    hp[0] = hp[1] = hp[2] = 0.0f;
                const double k = 1.0 / native_vr::worldScale();
                std::memcpy(Bo, B, sizeof(B));
                for (int r = 0; r < 3; ++r)
                {
                    const double tc = -(Bc[r * 3] * in.origin[0] + Bc[r * 3 + 1] * in.origin[1] + Bc[r * 3 + 2] * in.origin[2]) -
                                      (R[0 * 3 + r] * hp[0] + R[1 * 3 + r] * hp[1] + R[2 * 3 + r] * hp[2]) * k;
                    B[12 + r] = in.sign[r] * tc;
                    Bo[12 + r] = in.sign[r] * (tc - (r == 2 ? back : r == 1 ? up : 0.0));
                }
                if (back > 0.0)
                    std::memcpy(B, Bo, sizeof(B));
            }
            // The eyes' own asymmetric reach: clip x' = (2 x / d - (tR - tL)) / (tL + tR) in the head's frame, the
            // game's clip x being |fx| x / d (centred, cx 0): x' = a / |fx| x_clip + b w, b = (tL - tR) / (tL + tR).
            double D[16] = {};
            D[0] = 2.0 / ((t[0] + t[1]) * std::fabs(in.fx));
            D[12] = (t[0] - t[1]) / (t[0] + t[1]);
            D[5] = 2.0 / ((t[2] + t[3]) * std::fabs(in.fy));
            D[13] = (t[3] - t[2]) / (t[2] + t[3]);
            D[10] = D[15] = 1.0;
            double P[16], Pi[16], Wm[16], Wi[16], tmp[16];
            toD(g.saved[kF1E0], P);
            if (!inv(P, Pi))
                return;
            mul(D, P, tmp);
            mul(tmp, B, tmp);
            mul(tmp, Pi, Wm);
            if (!inv(Wm, Wi))
                return;
            // clip-out matrices: W x M. Each with its own projection (they differ in their depth rows): M = Pm x A,
            // A the view or nothing, so W = D x Pm x B x Pm^-1 and W x M = D x Pm x B x A. For a head that only
            // turns any of the projections would do; one that is also moved (first person) needs the matrix's own.
            double Vd[16], Vi[16], Wf[kN][16], P5[16];
            toD(fc.view, Vd);
            const bool haveVi = inv(Vd, Vi);
            for (int i = 0; i < kN; ++i)
                std::memcpy(Wf[i], Wm, sizeof(Wm));
            std::memcpy(P5, P, sizeof(P));
            const auto perspective = [](const double m[16])
            {
                // rows x, y, w: no translation, w along z alone, x and y apart
                const double s = std::max({std::fabs(m[0]), std::fabs(m[5]), std::fabs(m[11])});
                const double e = std::max({std::fabs(m[12]), std::fabs(m[13]), std::fabs(m[15]), std::fabs(m[3]), std::fabs(m[7]), std::fabs(m[1]), std::fabs(m[4])});
                return s > 1e-9 && std::fabs(m[11]) > 1e-9 && e <= 0.02 * s;
            };
            int kind[kN] = {};
            float out[kN][16], eyesClip[16] = {};
            for (int i = 0; i < kN; ++i)
                std::memcpy(out[i], g.saved[i], 64);
            for (int i : {kF40, kF100, kF220, kF260, kF2A0, kF360, kF420, kF5A0, kF5E0})
            {
                double m[16], pm[16], pmi[16];
                toD(g.saved[i], m);
                if (own)
                {
                    bool found = false;
                    if (haveVi)
                    {
                        mul(m, Vi, pm);
                        found = perspective(pm) && inv(pm, pmi);
                        kind[i] = found ? 1 : 0;
                    }
                    if (!found && perspective(m) && inv(m, pmi))
                        std::memcpy(pm, m, sizeof(m)), found = true, kind[i] = 2;
                    if (found)
                    {
                        mul(D, pm, tmp);
                        mul(tmp, B, tmp);
                        mul(tmp, pmi, Wf[i]);
                        if (i == kF5A0)
                        {
                            // (the camera the frame's draws go through, for the eyes: from the head)
                            std::memcpy(P5, pm, sizeof(pm));
                            double e[16];
                            mul(Wf[i], m, e);
                            toF(e, eyesClip);
                        }
                    }
                }
                mul(Wf[i], m, m);
                toF(m, out[i]);
                if (i == kF5A0 && !(own && kind[i] != 0))
                    std::memcpy(eyesClip, out[i], 64);
            }
            // +0x1e0 itself is read only for a sphere's margin (its x row times (r, 0, 0, 1)) and by the solar flare:
            // the widened projection, not turned (a turned one would shrink the margin by the turn's cosine)
            {
                double m[16];
                mul(D, P, m);
                toF(m, out[kF1E0]);
            }
            // screen products: X = S x Y made again as S x Y' (S kept): X' = X x Y^-1 x Wm x Y
            const auto again = [&](int xi, int yi)
            {
                double X[16], Y[16], Yi[16], r[16];
                toD(g.saved[xi], X);
                toD(g.saved[yi], Y);
                if (!inv(Y, Yi))
                    return false;
                mul(X, Yi, r);
                mul(r, Wf[yi], r);
                mul(r, Y, r);
                toF(r, out[xi]);
                return true;
            };
            if (!again(kF4A0, kF1E0) || !again(kF4E0, kF1E0) || !again(kF520, kF1E0) || !again(kF560, kF420) || !again(kF660, kF5A0))
                return;
            for (int i = 0; i < kN; ++i)
                for (int k = 0; k < 16; ++k)
                    if (!std::isfinite(out[i][k]))
                        return;
            for (int i = 0; i < kN; ++i)
                store(cam + kFields[i], out[i]);
            std::memcpy(g.written, out[kF1E0], 64);
            toF(Wi, g.wideInv);
            g.wide = true;
            ++g.wides;
            g.own = own;
            if (own)
            {
                double BV[16], Bi[16], F[16];
                mul(B, Vd, BV);
                toF(BV, g.ownView);
                std::memcpy(g.ownClip, eyesClip, 64);
                // The way back for the flat picture, from the head's own camera space in the canonical sense
                // (FrameCamera::wideInv when `own`): the game's projection x B^-1 x sign.
                if (inv(B, Bi))
                {
                    mul(P5, Bi, F);
                    for (int c = 0; c < 3; ++c)
                        for (int r = 0; r < 4; ++r)
                            F[c * 4 + r] *= in.sign[c];
                    toF(F, g.wideInv);
                }
                static int told = 0;
                if (told < 2)
                {
                    ++told;
                    char kinds[kN * 12] = {};
                    for (int i : {kF40, kF100, kF220, kF260, kF2A0, kF360, kF420, kF5A0, kF5E0})
                        std::snprintf(kinds + std::strlen(kinds), sizeof(kinds) - std::strlen(kinds), " +0x%X:%s", kFields[i],
                                      kind[i] == 1 ? "view" : kind[i] == 2 ? "proj" : "?");
                    std::fprintf(stderr, "[vr-cull] first person: the game's camera is moved to the head (%.2f %.2f %.2f from the game camera, in its space); "
                                         "its matrices:%s\n", B[12], B[13], B[14], kinds);
                }
                ++g.owns;
            }
            static int logged = 0;
            if (logged < 2)
            {
                ++logged;
                const double deg = 180.0 / 3.14159265358979;
                std::fprintf(stderr,
                             "[vr-cull] the game culls for the head: left %.1f right %.1f up %.1f down %.1f deg (game camera %.1f x %.1f each way), "
                             "widening %.3f x %.3f, the head is %.1f deg from the game camera's line (camera pitch %.1f)\n",
                             std::atan(t[0]) * deg, std::atan(t[1]) * deg, std::atan(t[2]) * deg, std::atan(t[3]) * deg, std::atan(1.0 / std::fabs(in.fx)) * deg,
                             std::atan(1.0 / std::fabs(in.fy)) * deg, D[0], D[5], std::acos(std::clamp((Bc[0] + Bc[4] + Bc[8] - 1.0) * 0.5, -1.0, 1.0)) * deg,
                             in.pitchDeg);
            }
        }

        // The screen effects that measure the game camera's own motion and focus (cameraBlur: the radial blur from
        // the look-at point's move on screen; depthOfField: its focus), run with the game's matrices back in the
        // context for their call: through the head's camera they'd read a look-at point off the picture.
        PS2Runtime::RecompiledFunction g_cameraBlur = nullptr, g_depthOfField = nullptr;
        template <PS2Runtime::RecompiledFunction *Fn, uint64_t HookStats::*Count>
        void withGameCamera(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            g_ram = rdram;
            ++(g_stats.*Count);
            const uint32_t ra = GPR_U32(ctx, 31);
            const uint32_t cam = g.ctx;
            float cur[16];
            const bool swap = g.wide && cam && (load(cam + 0x1E0u, cur), std::memcmp(cur, g.written, 64) == 0);
            float mine[kN][16];
            if (swap)
                for (int i = 0; i < kN; ++i)
                    load(cam + kFields[i], mine[i]), store(cam + kFields[i], g.saved[i]);
            (*Fn)(rdram, ctx, runtime);
            if (ctx->pc != ra)
                ++g_stats.effectUnfinished;
            if (swap)
                for (int i = 0; i < kN; ++i)
                    store(cam + kFields[i], mine[i]);
        }

        // The frame's end (after its camera was read): if the camera manager didn't run this frame (a pause), the
        // context is turned again for the head now, for the next frame's culling.
        void frameEnd()
        {
            if (!g.ranThisFrame && g.wide)
                apply();
            g.ranThisFrame = false;
        }
    }

    // The camera the context holds right now, as the draws being recorded see it: the game's own clip and view, and
    // the way back from the wide camera if the context holds one.
    struct Snapshot
    {
        float clip[16] = {}, view[16] = {}, wideInv[16] = {};
        bool wide = false, own = false, valid = false;
    };
    Snapshot snapshot(uint32_t context)
    {
        Snapshot s;
        context &= 0x1FFFFFFFu;
        if (!g_ram || context == 0u || (context & 3u) != 0u || context > PS2_RAM_SIZE - 0x6A0u)
            return s;
        vrwide::load(context + kCameraClip, s.clip);
        vrwide::load(context + kCameraView, s.view);
        if (vrwide::g.wide && vrwide::g.ctx == context)
        {
            float cur[16];
            vrwide::load(context + 0x1E0u, cur);
            if (std::memcmp(cur, vrwide::g.written, 64) == 0)
            {
                std::memcpy(s.wideInv, vrwide::g.wideInv, 64);
                s.wide = true;
                if (vrwide::g.own)
                {
                    // the head's own camera, as the draws were made: its clip and its view
                    std::memcpy(s.clip, vrwide::g.ownClip, 64);
                    std::memcpy(s.view, vrwide::g.ownView, 64);
                    s.own = true;
                }
                else
                    std::memcpy(s.clip, vrwide::g.saved[vrwide::kF5A0], 64);
            }
        }
        s.valid = true;
        for (int i = 0; i < 16; ++i)
            s.valid &= std::isfinite(s.clip[i]) && std::isfinite(s.view[i]);
        return s;
    }
    uint32_t currentContext() { return raw32(kContextTable + (raw32(kContextIndex) << 2)) & 0x1FFFFFFFu; }
    Snapshot g_before; // what the context held when this frame's camera manager call began (the frame's earlier draws)
    bool g_haveBefore = false;

    void cameraHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        { const bool was = sotcVrCutWas(runtime); g_cameraOriginal(rdram, ctx, runtime); sotcVrCutNote(runtime, 6, was); }
        g_ram = rdram;
        g_cameraContext = GPR_U32(ctx, 2);
        ++g_stats.cameraCalls;
        if (g_stats.managerThisFrame == 0u)
            ++g_stats.cameraCallsBeforeManager;
    }

    uint32_t g_managerDone = 0; // this frame's camera manager calls that ran to their end

    void managerHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t ra = GPR_U32(ctx, 31);
        g_ram = rdram;
        if (g_stats.managerThisFrame == 0u)
        {
            // the frame's draws so far were made with what the context holds now
            g_before = snapshot(currentContext());
            g_haveBefore = true;
        }
        {
            const uint32_t back = GPR_U32(ctx, 31), sp = GPR_U32(ctx, 29), entry = ctx->pc;
            const bool was = sotcVrCutWas(runtime);
            g_managerOriginal(rdram, ctx, runtime);
            sotcVrCutNote(runtime, 7, was);
            // (cut short by the game's scheduler: the camera is half made. Run on to its end first.)
            if (sotcVrCutWas(runtime) && GPR_U32(ctx, 29) != sp || (sotcVrCutWas(runtime) && ctx->pc != back && ctx->pc != entry))
                sotcVrFinishManager(rdram, ctx, runtime, back, sp);
        }
        ++g_stats.manager;
        ++g_stats.managerThisFrame;
        if (ctx->pc != ra)
        {
            // it came back before its end (a thread switch inside): the context may be half built
            ++g_stats.managerUnfinished;
            return;
        }
        {
            // the game's own camera, fresh from the manager: where first person puts the play space this frame
            native_vr::FrameCamera own;
            const uint32_t cam = currentContext();
            if (cam && (cam & 0xFu) == 0u && cam + 0x6A0u <= PS2_RAM_SIZE)
            {
                vrwide::load(cam + kCameraClip, own.clip);
                vrwide::load(cam + kCameraView, own.view);
                own.valid = true;
                for (int i = 0; i < 16; ++i)
                    own.valid &= std::isfinite(own.clip[i]) && std::isfinite(own.view[i]);
            }
            sotcVrBodyCameraBuilt(rdram, ctx, runtime, own, real(kDemoBarFade));
        }
        if (vrwide::on)
            vrwide::apply();
        ++g_managerDone;
        native_vr::bumpCameraEpoch(); // the draws from here on are made with the new camera
    }

    // Game thread, at the end of each recorded frame.
    bool readCamera(native_vr::FrameCamera &out)
    {
        out.gameFrame = ++g_frame;
        const uint32_t context = g_cameraContext & 0x1FFFFFFFu;
        const bool have = g_ram && context != 0u && (context & 3u) == 0u && context <= PS2_RAM_SIZE - 0x6A0u;
        bool finite = have;
        if (have)
        {
            // What the context holds at the frame's end: the camera of the draws made since the camera manager ran
            // (of all the frame's draws if it did not run). Drawn through the head's wide camera: the game's own clip,
            // and the way back.
            const Snapshot now = snapshot(context);
            std::memcpy(out.clip, now.clip, 64);
            std::memcpy(out.view, now.view, 64);
            std::memcpy(out.wideInv, now.wideInv, 64);
            out.wide = now.wide;
            out.own = now.own;
            finite = now.valid;
            if (g_haveBefore && g_before.valid && g_managerDone == 0u)
            {
                // The camera manager was called but came back before its end (a thread switch inside it; the rest ran
                // later, outside our hook). No draw was told about a new camera, so all of this frame's draws are read
                // with one camera, and they were made with the context as it stood before that call: hand that one
                // over, not what the context holds now (the game's new, unwidened camera).
                static uint32_t logged = 0;
                if (logged < 12u && ++logged)
                    std::fprintf(stderr, "[vr-game] frame %llu: the camera manager came back early; the frame is drawn with the camera from "
                                         "before it (%s; the context now holds a %s camera, bars %.2f)\n",
                                 static_cast<unsigned long long>(g_frame), g_before.wide ? "head" : "game", now.wide ? "head" : "game",
                                 real(kDemoBarFade));
                std::memcpy(out.clip, g_before.clip, 64);
                std::memcpy(out.view, g_before.view, 64);
                std::memcpy(out.wideInv, g_before.wideInv, 64);
                out.wide = g_before.wide;
                out.own = g_before.own;
                finite = true;
            }
            else if (g_haveBefore && g_before.valid)
            {
                std::memcpy(out.beforeClip, g_before.clip, 64);
                std::memcpy(out.beforeView, g_before.view, 64);
                std::memcpy(out.beforeWideInv, g_before.wideInv, 64);
                out.beforeWide = g_before.wide;
                out.beforeOwn = g_before.own;
                out.beforeValid = true;
            }
            // first person: the play space's place in the world this frame (with a camera that is not the head's own,
            // the eyes still stand at the anchor: SOTC_VR_CULL=game, or a frame the manager did not finish)
            out.anchor = sotcVrBodyAnchor(&out.cut);
            if (vrwide::on)
                vrwide::frameEnd();
            out.bars = real(kDemoBarFade);
            if (!std::isfinite(out.bars))
                out.bars = 0.0f;
        }
        g_haveBefore = false;
        sotcVrBodyFrameEnd();
        if (g_stats.managerThisFrame == 0u)
            ++g_stats.framesWithoutManager;
        else if (g_stats.managerThisFrame > 1u)
            ++g_stats.framesManagerTwice;
        g_stats.managerThisFrame = 0;
        g_managerDone = 0;
        static uint64_t logged = 0;
        if (have && finite && (logged < 2 || g_frame % 3600u == 0u))
        {
            ++logged;
            std::fprintf(stderr, "[vr-game] frame %llu camera context 0x%08x: clip w row %.3f %.3f %.3f %.3f, bars %.3f, %s camera (before the manager: %s)\n",
                         static_cast<unsigned long long>(g_frame), g_cameraContext, out.clip[3], out.clip[7], out.clip[11], out.clip[15], out.bars,
                         out.own ? "head's own (first person)" : out.wide ? "head" : "game", !out.beforeValid ? "none" : out.beforeWide ? "head" : "game");
        }
        if (g_frame % 1800u == 0u)
            std::fprintf(stderr,
                         "[vr-cull] frame %llu: camera manager calls %llu (came back early %llu; frames without one %llu, with two or more %llu), "
                         "context turned %llu, wide %llu, not rebuilt %llu; blur calls %llu, depth of field calls %llu (came back early %llu); "
                         "camera context calls %llu, before the frame's manager call %llu\n",
                         static_cast<unsigned long long>(g_frame), static_cast<unsigned long long>(g_stats.manager),
                         static_cast<unsigned long long>(g_stats.managerUnfinished), static_cast<unsigned long long>(g_stats.framesWithoutManager),
                         static_cast<unsigned long long>(g_stats.framesManagerTwice), static_cast<unsigned long long>(vrwide::g.applies),
                         static_cast<unsigned long long>(vrwide::g.wides), static_cast<unsigned long long>(vrwide::g.rebuiltMiss),
                         static_cast<unsigned long long>(g_stats.blur), static_cast<unsigned long long>(g_stats.dof),
                         static_cast<unsigned long long>(g_stats.effectUnfinished), static_cast<unsigned long long>(g_stats.cameraCalls),
                         static_cast<unsigned long long>(g_stats.cameraCallsBeforeManager));
        return have && finite;
    }

    void apply(PS2Runtime &runtime)
    {
        if (!native_vr::enabled())
        {
            std::fprintf(stderr, "[vr-game] SOTC_VR is not set: no VR hooks, the game runs as the port does\n");
            return;
        }
        if (!runtime.hasFunction(kGetCameraContext))
        {
            std::fprintf(stderr, "[vr-game] MISSING iosgluGetCameraContext at 0x%08x: no camera for VR\n", kGetCameraContext);
            return;
        }
        g_cameraOriginal = runtime.lookupFunction(kGetCameraContext);
        runtime.registerFunction(kGetCameraContext, cameraHook);
        native_vr::setCameraReader(readCamera);
        std::fprintf(stderr, "[vr-game] applied: camera hook at 0x%08x\n", kGetCameraContext);
        if (!runtime.hasFunction(kCameraManager))
        {
            std::fprintf(stderr, "[vr-game] MISSING doit_cameraman_manager at 0x%08x: the game culls for its own camera, and a frame's early draws "
                                 "are shown with the wrong camera\n", kCameraManager);
            return;
        }
        g_managerOriginal = runtime.lookupFunction(kCameraManager);
        runtime.registerFunction(kCameraManager, managerHook);
        if (!native_vr::settings().cullHead)
        {
            std::fprintf(stderr, "[vr-game] applied: camera manager hook at 0x%08x. SOTC_VR_CULL=game: the game culls for its own camera\n", kCameraManager);
            return;
        }
        vrwide::on = true;
        using namespace vrwide;
        if (runtime.hasFunction(kCameraBlur))
            g_cameraBlur = runtime.lookupFunction(kCameraBlur), runtime.registerFunction(kCameraBlur, withGameCamera<&g_cameraBlur, &HookStats::blur>);
        if (runtime.hasFunction(kDepthOfField))
            g_depthOfField = runtime.lookupFunction(kDepthOfField),
            runtime.registerFunction(kDepthOfField, withGameCamera<&g_depthOfField, &HookStats::dof>);
        std::fprintf(stderr, "[vr-game] applied: head culling hooks at 0x%08x (camera manager), 0x%08x (blur)%s, 0x%08x (depth of field)%s\n", kCameraManager,
                     kCameraBlur, g_cameraBlur ? "" : " MISSING", kDepthOfField, g_depthOfField ? "" : " MISSING");
    }
}

// The game's own matrix at camera context + off while the context holds the head's wide camera (nullptr: read the
// context). For the mod's copy of the port's sotc_native.cpp: its depth conversions (zA / zB of +0x4A0) stay the
// game camera's.
const float *sotcVrGameMatrix(uint32_t context, uint32_t off)
{
    context &= 0x1FFFFFFFu;
    if (g_ram && vrwide::g.wide && context == vrwide::g.ctx)
        for (int i = 0; i < vrwide::kN; ++i)
            if (vrwide::kFields[i] == off)
            {
                float cur[16];
                vrwide::load(context + 0x1E0u, cur);
                return std::memcmp(cur, vrwide::g.written, 64) == 0 ? vrwide::g.saved[i] : nullptr;
            }
    return nullptr;
}

// First person: the context the game's camera stands in, and in the game's own form the head's view (world to camera)
// and the head's place in the world (vr_body.cpp's CULL_DEPTH). False: the context does not hold the head's camera now.
bool sotcVrHeadView(uint32_t &context, float view[16], float eye[4])
{
    using namespace vrwide;
    if (!g_ram || !g.wide || !g.own || !g.ctx)
        return false;
    float cur[16];
    load(g.ctx + 0x1E0u, cur);
    double V[16], Vi[16];
    toD(g.ownView, V);
    if (std::memcmp(cur, g.written, 64) != 0 || !inv(V, Vi))
        return false;
    context = g.ctx;
    std::memcpy(view, g.ownView, 64);
    for (int i = 0; i < 3; ++i)
        eye[i] = static_cast<float>(Vi[12 + i]);
    eye[3] = 1.0f;
    return true;
}

PS2_REGISTER_GAME_OVERRIDE("SotC VR", "SCUS_974.72", 0u, 0u, apply)
