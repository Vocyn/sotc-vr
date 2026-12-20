// Standalone OpenXR check for this PC (milestone 1, before any game code): does the active runtime take an OpenGL 3.3
// session on Windows, which swapchain formats and eye sizes does it offer, and at what rate does it run.
//
//   xr_probe.exe [seconds]      default 3: submits a slowly changing solid colour to both eyes for that long
//
// Prints one fact per line; exit code 0 = a session ran and frames were submitted, 2 = no headset, 1 = anything else.
// Part of the Shadow of the Colossus VR mod (GPL-3.0).
#include <windows.h>
#include <GL/gl.h>

#define XR_USE_PLATFORM_WIN32
#define XR_USE_GRAPHICS_API_OPENGL
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "../src/vr/xr_loader.h"

namespace
{
    PFN_xrGetInstanceProcAddr g_gipa = nullptr;
    XrInstance g_instance = XR_NULL_HANDLE;

    template <typename T>
    bool fn(const char *name, T &out)
    {
        PFN_xrVoidFunction f = nullptr;
        const XrResult r = g_gipa(g_instance, name, &f);
        out = reinterpret_cast<T>(f);
        if (XR_FAILED(r) || !f)
            std::printf("missing function %s (%d)\n", name, r);
        return f != nullptr;
    }
#define XRFN(name)        \
    PFN_##name name = nullptr; \
    fn(#name, name)

    bool ok(XrResult r, const char *what)
    {
        if (XR_SUCCEEDED(r))
            return true;
        std::printf("FAILED %s: %d\n", what, r);
        return false;
    }

    // GL past 1.1
    using GenFramebuffers = void(APIENTRY *)(GLsizei, GLuint *);
    using BindFramebuffer = void(APIENTRY *)(GLenum, GLuint);
    using FramebufferTexture2D = void(APIENTRY *)(GLenum, GLenum, GLenum, GLuint, GLint);
    using CheckFramebufferStatus = GLenum(APIENTRY *)(GLenum);
    using CreateContextAttribs = HGLRC(WINAPI *)(HDC, HGLRC, const int *);
    template <typename T>
    T glfn(const char *name) { return reinterpret_cast<T>(reinterpret_cast<void *>(wglGetProcAddress(name))); }

    const char *formatName(int64_t f)
    {
        switch (f)
        {
        case 0x8058: return "GL_RGBA8";
        case 0x8C43: return "GL_SRGB8_ALPHA8";
        case 0x881A: return "GL_RGBA16F";
        case 0x805B: return "GL_RGBA16";
        case 0x8059: return "GL_RGB10_A2";
        case 0x8C3A: return "GL_R11F_G11F_B10F";
        case 0x81A5: return "GL_DEPTH_COMPONENT16";
        case 0x81A6: return "GL_DEPTH_COMPONENT24";
        case 0x8CAC: return "GL_DEPTH_COMPONENT32F";
        case 0x88F0: return "GL_DEPTH24_STENCIL8";
        case 0x8CAD: return "GL_DEPTH32F_STENCIL8";
        default: return "?";
        }
    }
}

int main(int argc, char **argv)
{
    const double seconds = argc > 1 ? std::atof(argv[1]) : 3.0;
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    std::string how;
    g_gipa = xr_loader::load(how);
    std::printf("openxr: %s\n", how.c_str());
    if (!g_gipa)
        return 1;

    PFN_xrEnumerateInstanceExtensionProperties enumerateExtensions = nullptr;
    g_gipa(XR_NULL_HANDLE, "xrEnumerateInstanceExtensionProperties", reinterpret_cast<PFN_xrVoidFunction *>(&enumerateExtensions));
    PFN_xrCreateInstance createInstance = nullptr;
    g_gipa(XR_NULL_HANDLE, "xrCreateInstance", reinterpret_cast<PFN_xrVoidFunction *>(&createInstance));
    if (!enumerateExtensions || !createInstance)
    {
        std::printf("the runtime gives no xrCreateInstance\n");
        return 1;
    }
    uint32_t count = 0;
    enumerateExtensions(nullptr, 0, &count, nullptr);
    std::vector<XrExtensionProperties> extensions(count, {XR_TYPE_EXTENSION_PROPERTIES});
    enumerateExtensions(nullptr, count, &count, extensions.data());
    const auto has = [&](const char *name)
    {
        for (const auto &e : extensions)
            if (!std::strcmp(e.extensionName, name))
                return true;
        return false;
    };
    std::printf("extensions: %u\n", count);
    for (const char *name : {"XR_KHR_opengl_enable", "XR_KHR_vulkan_enable2", "XR_KHR_D3D11_enable", "XR_FB_display_refresh_rate",
                             "XR_KHR_composition_layer_depth", "XR_KHR_composition_layer_cylinder", "XR_KHR_win32_convert_performance_counter_time",
                             "XR_EXT_hand_tracking", "XR_KHR_visibility_mask"})
        std::printf("  %-48s %s\n", name, has(name) ? "yes" : "no");
    if (!has("XR_KHR_opengl_enable"))
    {
        std::printf("the runtime has no OpenGL binding\n");
        return 1;
    }

    std::vector<const char *> enabled = {"XR_KHR_opengl_enable"};
    if (has("XR_FB_display_refresh_rate"))
        enabled.push_back("XR_FB_display_refresh_rate");
    XrResult result = XR_ERROR_RUNTIME_FAILURE;
    for (const XrVersion version : {XR_API_VERSION_1_0, XR_CURRENT_API_VERSION})
    {
        XrInstanceCreateInfo info{XR_TYPE_INSTANCE_CREATE_INFO};
        std::strcpy(info.applicationInfo.applicationName, "sotc-vr-mod probe");
        info.applicationInfo.applicationVersion = 1;
        info.applicationInfo.apiVersion = version;
        info.enabledExtensionCount = static_cast<uint32_t>(enabled.size());
        info.enabledExtensionNames = enabled.data();
        result = createInstance(&info, &g_instance);
        std::printf("xrCreateInstance with API %u.%u: %d\n", static_cast<unsigned>(XR_VERSION_MAJOR(version)), static_cast<unsigned>(XR_VERSION_MINOR(version)), result);
        if (XR_SUCCEEDED(result))
            break;
    }
    if (XR_FAILED(result))
        return 1;

    XRFN(xrGetInstanceProperties);
    XRFN(xrGetSystem);
    XRFN(xrGetSystemProperties);
    XRFN(xrGetOpenGLGraphicsRequirementsKHR);
    XRFN(xrEnumerateViewConfigurationViews);
    XRFN(xrCreateSession);
    XRFN(xrDestroySession);
    XRFN(xrDestroyInstance);
    XRFN(xrEnumerateSwapchainFormats);
    XRFN(xrCreateSwapchain);
    XRFN(xrDestroySwapchain);
    XRFN(xrEnumerateSwapchainImages);
    XRFN(xrAcquireSwapchainImage);
    XRFN(xrWaitSwapchainImage);
    XRFN(xrReleaseSwapchainImage);
    XRFN(xrCreateReferenceSpace);
    XRFN(xrEnumerateReferenceSpaces);
    XRFN(xrPollEvent);
    XRFN(xrBeginSession);
    XRFN(xrEndSession);
    XRFN(xrRequestExitSession);
    XRFN(xrWaitFrame);
    XRFN(xrBeginFrame);
    XRFN(xrEndFrame);
    XRFN(xrLocateViews);
    PFN_xrEnumerateDisplayRefreshRatesFB xrEnumerateDisplayRefreshRatesFB = nullptr;
    PFN_xrGetDisplayRefreshRateFB xrGetDisplayRefreshRateFB = nullptr;
    if (has("XR_FB_display_refresh_rate"))
    {
        fn("xrEnumerateDisplayRefreshRatesFB", xrEnumerateDisplayRefreshRatesFB);
        fn("xrGetDisplayRefreshRateFB", xrGetDisplayRefreshRateFB);
    }

    XrInstanceProperties properties{XR_TYPE_INSTANCE_PROPERTIES};
    if (ok(xrGetInstanceProperties(g_instance, &properties), "xrGetInstanceProperties"))
        std::printf("runtime: %s %u.%u.%u\n", properties.runtimeName, static_cast<unsigned>(XR_VERSION_MAJOR(properties.runtimeVersion)),
                    static_cast<unsigned>(XR_VERSION_MINOR(properties.runtimeVersion)), static_cast<unsigned>(XR_VERSION_PATCH(properties.runtimeVersion)));

    XrSystemGetInfo systemInfo{XR_TYPE_SYSTEM_GET_INFO};
    systemInfo.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    XrSystemId system = XR_NULL_SYSTEM_ID;
    result = xrGetSystem(g_instance, &systemInfo, &system);
    if (result == XR_ERROR_FORM_FACTOR_UNAVAILABLE)
    {
        std::printf("NO HEADSET: the runtime is there but no headset is connected to it (XR_ERROR_FORM_FACTOR_UNAVAILABLE)\n");
        xrDestroyInstance(g_instance);
        return 2;
    }
    if (!ok(result, "xrGetSystem"))
        return 1;
    XrSystemProperties systemProperties{XR_TYPE_SYSTEM_PROPERTIES};
    if (ok(xrGetSystemProperties(g_instance, system, &systemProperties), "xrGetSystemProperties"))
        std::printf("headset: %s, largest swapchain %ux%u, %u layers\n", systemProperties.systemName, systemProperties.graphicsProperties.maxSwapchainImageWidth,
                    systemProperties.graphicsProperties.maxSwapchainImageHeight, systemProperties.graphicsProperties.maxLayerCount);

    XrGraphicsRequirementsOpenGLKHR requirements{XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_KHR};
    if (!ok(xrGetOpenGLGraphicsRequirementsKHR(g_instance, system, &requirements), "xrGetOpenGLGraphicsRequirementsKHR"))
        return 1;
    std::printf("OpenGL wanted: %u.%u to %u.%u\n", static_cast<unsigned>(XR_VERSION_MAJOR(requirements.minApiVersionSupported)),
                static_cast<unsigned>(XR_VERSION_MINOR(requirements.minApiVersionSupported)), static_cast<unsigned>(XR_VERSION_MAJOR(requirements.maxApiVersionSupported)),
                static_cast<unsigned>(XR_VERSION_MINOR(requirements.maxApiVersionSupported)));

    uint32_t viewCount = 0;
    xrEnumerateViewConfigurationViews(g_instance, system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0, &viewCount, nullptr);
    std::vector<XrViewConfigurationView> views(viewCount, {XR_TYPE_VIEW_CONFIGURATION_VIEW});
    xrEnumerateViewConfigurationViews(g_instance, system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, viewCount, &viewCount, views.data());
    for (uint32_t i = 0; i < viewCount; ++i)
        std::printf("eye %u: recommended %ux%u, largest %ux%u, samples %u\n", i, views[i].recommendedImageRectWidth, views[i].recommendedImageRectHeight,
                    views[i].maxImageRectWidth, views[i].maxImageRectHeight, views[i].recommendedSwapchainSampleCount);
    if (viewCount != 2)
        return 1;

    // A hidden window with a GL 3.3 core context, as the game's render thread has.
    WNDCLASSW windowClass{};
    windowClass.lpfnWndProc = DefWindowProcW;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.lpszClassName = L"sotc-vr-probe";
    windowClass.style = CS_OWNDC;
    RegisterClassW(&windowClass);
    const HWND window = CreateWindowW(windowClass.lpszClassName, L"probe", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, nullptr, nullptr, windowClass.hInstance, nullptr);
    const HDC dc = GetDC(window);
    PIXELFORMATDESCRIPTOR pfd{};
    pfd.nSize = sizeof pfd;
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cDepthBits = 24;
    SetPixelFormat(dc, ChoosePixelFormat(dc, &pfd), &pfd);
    HGLRC context = wglCreateContext(dc);
    wglMakeCurrent(dc, context);
    if (const auto createAttribs = glfn<CreateContextAttribs>("wglCreateContextAttribsARB"))
    {
        const int attribs[] = {0x2091, 3, 0x2092, 3, 0x9126, 0x00000001, 0}; // 3.3 core
        if (const HGLRC core = createAttribs(dc, nullptr, attribs))
        {
            wglMakeCurrent(dc, core);
            wglDeleteContext(context);
            context = core;
        }
    }
    std::printf("GL: %s | %s | %s\n", glGetString(GL_VERSION), glGetString(GL_RENDERER), glGetString(GL_VENDOR));
    const auto glGenFramebuffers = glfn<GenFramebuffers>("glGenFramebuffers");
    const auto glBindFramebuffer = glfn<BindFramebuffer>("glBindFramebuffer");
    const auto glFramebufferTexture2D = glfn<FramebufferTexture2D>("glFramebufferTexture2D");
    const auto glCheckFramebufferStatus = glfn<CheckFramebufferStatus>("glCheckFramebufferStatus");

    XrGraphicsBindingOpenGLWin32KHR binding{XR_TYPE_GRAPHICS_BINDING_OPENGL_WIN32_KHR};
    binding.hDC = dc;
    binding.hGLRC = context;
    XrSessionCreateInfo sessionInfo{XR_TYPE_SESSION_CREATE_INFO};
    sessionInfo.next = &binding;
    sessionInfo.systemId = system;
    XrSession session = XR_NULL_HANDLE;
    if (!ok(xrCreateSession(g_instance, &sessionInfo, &session), "xrCreateSession (OpenGL, Win32 binding)"))
        return 1;
    std::printf("session created on the OpenGL binding\n");

    uint32_t formatCount = 0;
    xrEnumerateSwapchainFormats(session, 0, &formatCount, nullptr);
    std::vector<int64_t> formats(formatCount);
    xrEnumerateSwapchainFormats(session, formatCount, &formatCount, formats.data());
    std::printf("swapchain formats, the runtime's order:");
    for (const int64_t f : formats)
        std::printf(" 0x%04llX(%s)", static_cast<long long>(f), formatName(f));
    std::printf("\n");
    int64_t format = 0;
    for (const int64_t want : {int64_t{0x8C43}, int64_t{0x8058}})
        for (const int64_t f : formats)
            if (!format && f == want)
                format = f;
    if (!format && !formats.empty())
        format = formats[0];

    uint32_t spaceCount = 0;
    xrEnumerateReferenceSpaces(session, 0, &spaceCount, nullptr);
    std::vector<XrReferenceSpaceType> spaces(spaceCount);
    xrEnumerateReferenceSpaces(session, spaceCount, &spaceCount, spaces.data());
    std::printf("reference spaces:");
    for (const auto s : spaces)
        std::printf(" %s", s == XR_REFERENCE_SPACE_TYPE_VIEW ? "view" : s == XR_REFERENCE_SPACE_TYPE_LOCAL ? "local" : s == XR_REFERENCE_SPACE_TYPE_STAGE ? "stage"
                                                                                                                : s == XR_REFERENCE_SPACE_TYPE_LOCAL_FLOOR ? "local_floor" : "other");
    std::printf("\n");
    if (xrEnumerateDisplayRefreshRatesFB)
    {
        uint32_t rateCount = 0;
        xrEnumerateDisplayRefreshRatesFB(session, 0, &rateCount, nullptr);
        std::vector<float> rates(rateCount);
        xrEnumerateDisplayRefreshRatesFB(session, rateCount, &rateCount, rates.data());
        float now = 0;
        xrGetDisplayRefreshRateFB(session, &now);
        std::printf("refresh rates:");
        for (const float r : rates)
            std::printf(" %.0f", r);
        std::printf(" (now %.0f)\n", now);
    }

    XrReferenceSpaceCreateInfo spaceInfo{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    spaceInfo.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
    spaceInfo.poseInReferenceSpace.orientation.w = 1.0f;
    XrSpace space = XR_NULL_HANDLE;
    if (!ok(xrCreateReferenceSpace(session, &spaceInfo, &space), "xrCreateReferenceSpace"))
        return 1;

    struct Eye
    {
        XrSwapchain chain = XR_NULL_HANDLE;
        std::vector<XrSwapchainImageOpenGLKHR> images;
        uint32_t width = 0, height = 0;
    } eyes[2];
    for (int e = 0; e < 2; ++e)
    {
        XrSwapchainCreateInfo info{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        info.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
        info.format = format;
        info.sampleCount = 1;
        info.width = eyes[e].width = views[e].recommendedImageRectWidth;
        info.height = eyes[e].height = views[e].recommendedImageRectHeight;
        info.faceCount = info.arraySize = info.mipCount = 1;
        if (!ok(xrCreateSwapchain(session, &info, &eyes[e].chain), "xrCreateSwapchain"))
            return 1;
        uint32_t n = 0;
        xrEnumerateSwapchainImages(eyes[e].chain, 0, &n, nullptr);
        eyes[e].images.assign(n, {XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR});
        xrEnumerateSwapchainImages(eyes[e].chain, n, &n, reinterpret_cast<XrSwapchainImageBaseHeader *>(eyes[e].images.data()));
        std::printf("eye %d swapchain: %ux%u %s, %u images\n", e, eyes[e].width, eyes[e].height, formatName(format), n);
    }
    GLuint fbo = 0;
    glGenFramebuffers(1, &fbo);

    bool running = false, exitAsked = false, done = false;
    XrSessionState state = XR_SESSION_STATE_UNKNOWN;
    uint64_t frames = 0, shouldRender = 0;
    double firstFrame = 0, lastFrame = 0;
    int64_t period = 0;
    const auto clock = [] { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
    const double start = clock();
    bool printedViews = false;
    while (!done && clock() - start < seconds + 10.0)
    {
        XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
        while (xrPollEvent(g_instance, &event) == XR_SUCCESS)
        {
            if (event.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED)
            {
                state = reinterpret_cast<XrEventDataSessionStateChanged *>(&event)->state;
                static const char *names[] = {"unknown", "idle", "ready", "synchronized", "visible", "focused", "stopping", "loss pending", "exiting"};
                std::printf("%.2f s: session state %s\n", clock() - start, state <= 8 ? names[state] : "?");
                if (state == XR_SESSION_STATE_READY)
                {
                    XrSessionBeginInfo begin{XR_TYPE_SESSION_BEGIN_INFO};
                    begin.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                    running = ok(xrBeginSession(session, &begin), "xrBeginSession");
                }
                else if (state == XR_SESSION_STATE_STOPPING)
                {
                    xrEndSession(session);
                    running = false;
                }
                else if (state == XR_SESSION_STATE_EXITING || state == XR_SESSION_STATE_LOSS_PENDING)
                    done = true;
            }
            event = {XR_TYPE_EVENT_DATA_BUFFER};
        }
        if (!running)
        {
            Sleep(20);
            if (clock() - start > seconds + 5.0 && frames == 0)
                break;
            continue;
        }
        XrFrameState frameState{XR_TYPE_FRAME_STATE};
        if (!ok(xrWaitFrame(session, nullptr, &frameState), "xrWaitFrame"))
            break;
        if (!ok(xrBeginFrame(session, nullptr), "xrBeginFrame"))
            break;
        period = frameState.predictedDisplayPeriod;
        XrView located[2] = {{XR_TYPE_VIEW}, {XR_TYPE_VIEW}};
        XrViewState viewState{XR_TYPE_VIEW_STATE};
        XrViewLocateInfo locate{XR_TYPE_VIEW_LOCATE_INFO};
        locate.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
        locate.displayTime = frameState.predictedDisplayTime;
        locate.space = space;
        uint32_t locatedCount = 0;
        const bool haveViews = XR_SUCCEEDED(xrLocateViews(session, &locate, &viewState, 2, &locatedCount, located)) && locatedCount == 2 &&
                               (viewState.viewStateFlags & XR_VIEW_STATE_ORIENTATION_VALID_BIT);
        if (haveViews && !printedViews)
        {
            printedViews = true;
            for (int e = 0; e < 2; ++e)
                std::printf("eye %d fov: left %.1f right %.1f up %.1f down %.1f degrees; at %.3f %.3f %.3f\n", e, located[e].fov.angleLeft * 57.29578,
                            located[e].fov.angleRight * 57.29578, located[e].fov.angleUp * 57.29578, located[e].fov.angleDown * 57.29578,
                            located[e].pose.position.x, located[e].pose.position.y, located[e].pose.position.z);
            const float dx = located[1].pose.position.x - located[0].pose.position.x, dy = located[1].pose.position.y - located[0].pose.position.y,
                        dz = located[1].pose.position.z - located[0].pose.position.z;
            std::printf("eye separation: %.1f mm\n", std::sqrt(dx * dx + dy * dy + dz * dz) * 1000.0);
        }
        XrCompositionLayerProjectionView projected[2] = {{XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW}, {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW}};
        bool drawn = false;
        if (frameState.shouldRender && haveViews)
        {
            ++shouldRender;
            drawn = true;
            const float t = static_cast<float>(clock() - start);
            for (int e = 0; e < 2; ++e)
            {
                uint32_t index = 0;
                XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
                wait.timeout = XR_INFINITE_DURATION;
                if (XR_FAILED(xrAcquireSwapchainImage(eyes[e].chain, nullptr, &index)) || XR_FAILED(xrWaitSwapchainImage(eyes[e].chain, &wait)))
                {
                    drawn = false;
                    continue;
                }
                glBindFramebuffer(0x8D40, fbo);
                glFramebufferTexture2D(0x8D40, 0x8CE0, GL_TEXTURE_2D, eyes[e].images[index].image, 0);
                if (frames == 0)
                    std::printf("eye %d framebuffer status: 0x%04X (0x8CD5 = complete)\n", e, glCheckFramebufferStatus(0x8D40));
                glViewport(0, 0, static_cast<GLsizei>(eyes[e].width), static_cast<GLsizei>(eyes[e].height));
                // left eye bluish, right eye greenish, both pulsing gently
                const float pulse = 0.10f + 0.05f * std::sin(t * 2.0f);
                glClearColor(0.02f, e ? pulse : 0.03f, e ? 0.03f : pulse, 1.0f);
                glClear(GL_COLOR_BUFFER_BIT);
                glBindFramebuffer(0x8D40, 0);
                xrReleaseSwapchainImage(eyes[e].chain, nullptr);
                projected[e].pose = located[e].pose;
                projected[e].fov = located[e].fov;
                projected[e].subImage.swapchain = eyes[e].chain;
                projected[e].subImage.imageRect.extent = {static_cast<int32_t>(eyes[e].width), static_cast<int32_t>(eyes[e].height)};
            }
            glFinish();
        }
        XrCompositionLayerProjection layer{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
        layer.space = space;
        layer.viewCount = 2;
        layer.views = projected;
        const XrCompositionLayerBaseHeader *layers[] = {reinterpret_cast<const XrCompositionLayerBaseHeader *>(&layer)};
        XrFrameEndInfo end{XR_TYPE_FRAME_END_INFO};
        end.displayTime = frameState.predictedDisplayTime;
        end.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
        end.layerCount = drawn ? 1 : 0;
        end.layers = drawn ? layers : nullptr;
        if (!ok(xrEndFrame(session, &end), "xrEndFrame"))
            break;
        const double now = clock();
        if (!frames)
            firstFrame = now;
        lastFrame = now;
        ++frames;
        if (!exitAsked && now - start >= seconds)
        {
            exitAsked = true;
            xrRequestExitSession(session);
        }
    }
    if (frames > 1)
        std::printf("frames: %llu submitted in %.2f s = %.1f a second; the runtime asked for a picture in %llu of them; display period %.2f ms (%.1f Hz)\n",
                    static_cast<unsigned long long>(frames), lastFrame - firstFrame, (frames - 1) / (lastFrame - firstFrame), static_cast<unsigned long long>(shouldRender),
                    period / 1e6, period ? 1e9 / period : 0.0);
    else
        std::printf("frames: %llu (the session never ran: last state %d)\n", static_cast<unsigned long long>(frames), state);
    for (auto &eye : eyes)
        if (eye.chain)
            xrDestroySwapchain(eye.chain);
    xrDestroySession(session);
    xrDestroyInstance(g_instance);
    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(context);
    DestroyWindow(window);
    std::printf("probe done\n");
    return frames > 1 ? 0 : 1;
}
