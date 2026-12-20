# OpenXR headers

`openxr.h`, `openxr_platform.h` and `openxr_platform_defines.h` from the Khronos OpenXR SDK, release 1.1.63
(`OpenXR-SDK-release-1.1.63.tar.gz`, SHA-256 5b8dac0608f49498fe8e95f562fe6bcf0bc781e561f137348a8c251d06a88b6f),
unchanged. Apache-2.0 (LICENSE).

Only the headers, taken from astromaddie/sotc-vr's `thirdparty/openxr`. The VR module (`src/vr/native_vr.cpp`) uses no
loader library: `src/vr/xr_loader.h` finds the active OpenXR runtime in the registry and loads its DLL directly
(`xrNegotiateLoaderRuntimeInterface`), and only when the game is started with `SOTC_VR=1`.
