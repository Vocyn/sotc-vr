// Milestone 0 probe: proves our own override module is linked in, applied and called,
// and measures the game's own step. It changes nothing the game sees.
//
//   [vr-probe] applied ...              once, when the port applies its overrides
//   [vr-probe] hook camera ...          the first 3 calls of iosgluGetCameraContext (a gamecore function)
//   [vr-probe] step ...                 every 300 game frames: how many VBlanks one game frame lasted
//
// Addresses are for the USA disc (SCUS-97472), port 1.2.38.
#include "ps2_runtime.h"
#include "ps2_runtime_macros.h"
#include "game_overrides.h"
#include "runtime/ps2_stats.h"

#include <cstdio>
#include <cstring>

namespace
{
    constexpr uint32_t kGetCameraContext = 0x0108F518u; // iosgluGetCameraContext (gamecore)
    constexpr uint32_t kFrameInit = 0x001C3628u;        // iosGPFrameInit (kernel): once per game frame
    constexpr uint32_t kTimeScaleRatio = 0x014657ECu;   // float read by GetGameTimeScaleRatio (0x01345D40)

    PS2Runtime::RecompiledFunction g_cameraOriginal = nullptr, g_frameInitOriginal = nullptr;
    uint64_t g_cameraCalls = 0;

    void cameraHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t caller = GPR_U32(ctx, 31);
        g_cameraOriginal(rdram, ctx, runtime);
        if (g_cameraCalls++ < 3)
            std::fprintf(stderr, "[vr-probe] hook camera call %llu from 0x%08x -> context 0x%08x (game frame %llu)\n",
                         static_cast<unsigned long long>(g_cameraCalls), caller, GPR_U32(ctx, 2),
                         static_cast<unsigned long long>(ps2_stats::vif1Chains.load(std::memory_order_relaxed)));
    }

    void frameInitHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        static uint64_t frames = 0, windowFrames = 0, windowVblank = 0, windowUs = 0, windowCamera = 0;
        static uint64_t lastVblank = 0, histogram[6] = {};
        const uint64_t vblank = ps2_stats::vblanks.load(std::memory_order_relaxed);
        const uint64_t now = ps2_stats::nowUs();
        if (frames == 0)
        {
            std::fprintf(stderr, "[vr-probe] hook frame-init first call at vblank %llu\n", static_cast<unsigned long long>(vblank));
            windowVblank = lastVblank = vblank;
            windowUs = now;
        }
        else
        {
            const uint64_t step = vblank - lastVblank;
            ++histogram[step < 5 ? step : 5];
            lastVblank = vblank;
        }
        ++frames;
        if (++windowFrames == 300)
        {
            const double vblanks = static_cast<double>(vblank - windowVblank);
            const double seconds = static_cast<double>(now - windowUs) / 1e6;
            // The gamecore module is loaded some time after boot; before that its data is not there.
            float scale = 0.0f;
            const bool gamecore = g_cameraCalls > 0;
            if (gamecore)
            {
                const uint32_t bits = READ32(kTimeScaleRatio);
                std::memcpy(&scale, &bits, sizeof(scale));
            }
            std::fprintf(stderr,
                         "[vr-probe] step frame=%llu vblank=%llu: %.3f vblanks/frame (%.2f ms of game time), "
                         "%.1f game frames/s, %.1f vblanks/s, frames lasting 0/1/2/3/4/5+ vblanks: %llu/%llu/%llu/%llu/%llu/%llu, "
                         "camera calls/frame %.1f, timeScale %s%.3f\n",
                         static_cast<unsigned long long>(frames), static_cast<unsigned long long>(vblank),
                         vblanks / 300.0, vblanks / 300.0 * 1000.0 / 59.94, 300.0 / seconds, vblanks / seconds,
                         static_cast<unsigned long long>(histogram[0]), static_cast<unsigned long long>(histogram[1]),
                         static_cast<unsigned long long>(histogram[2]), static_cast<unsigned long long>(histogram[3]),
                         static_cast<unsigned long long>(histogram[4]), static_cast<unsigned long long>(histogram[5]),
                         static_cast<double>(g_cameraCalls - windowCamera) / 300.0, gamecore ? "" : "(not loaded) ", scale);
            windowFrames = 0;
            windowVblank = vblank;
            windowUs = now;
            windowCamera = g_cameraCalls;
            std::memset(histogram, 0, sizeof(histogram));
        }
        g_frameInitOriginal(rdram, ctx, runtime);
    }

    bool hook(PS2Runtime &runtime, uint32_t address, const char *name,
              PS2Runtime::RecompiledFunction &original, PS2Runtime::RecompiledFunction replacement)
    {
        if (!runtime.hasFunction(address))
        {
            std::fprintf(stderr, "[vr-probe] MISSING %s at 0x%08x: hook not installed\n", name, address);
            return false;
        }
        original = runtime.lookupFunction(address);
        runtime.registerFunction(address, replacement);
        std::fprintf(stderr, "[vr-probe] installed %s at 0x%08x\n", name, address);
        return true;
    }

    void apply(PS2Runtime &runtime)
    {
        std::fprintf(stderr, "[vr-probe] applied (milestone 0 probe)\n");
        hook(runtime, kGetCameraContext, "iosgluGetCameraContext", g_cameraOriginal, cameraHook);
        hook(runtime, kFrameInit, "iosGPFrameInit", g_frameInitOriginal, frameInitHook);
    }
}

PS2_REGISTER_GAME_OVERRIDE("SotC VR probe", "SCUS_974.72", 0u, 0u, apply)
