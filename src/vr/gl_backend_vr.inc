// SotC VR mod: the eye loop. Included inside `class GlBackend` of the port's native_renderer_gl.cpp (the mod's copy
// under port/), only with PS2X_VR.
//
// With SOTC_VR=1 and an OpenXR session the render thread runs vrLoop() in place of the port's frame loop. Each
// display frame it waits on the headset (native_vr::beginFrame), takes the newest game frame if one was handed over
// (drawing the flat picture for the desktop window exactly as the port does), draws both eyes from the frame it
// holds with the head pose predicted for this display frame, and submits them. Head turns never wait on the game.
//
// The game thread's side (endFrame and the rest of the backend) is the port's own, unchanged: it hands a frame over
// when this thread is not using the renderer, which it is only from the pick-up to the end of the eye passes.
//
// Ported from astromaddie/sotc-vr (GPL-3.0), commit 256b05a (native_renderer_gl.cpp: vrLoop, vrGlInit, vrQuad,
// vrPanel, vrBindImage, vrDump). Changed: the port's own hand-over is kept (sotc-vr added a pending slot), the
// cutscene screen shows the flat picture (sotc-vr drew a stereo pair for it), a run without a headset draws into
// textures of its own, and the purity test compares the eyes with the flat picture too.

        std::atomic<bool> m_vr{false};
        uint32_t m_eyeW = 0, m_eyeH = 0;
        // Game thread (the recording): the camera epoch seen at the last draw, and how many of the frame's draws were
        // recorded before the game built this frame's camera.
        uint32_t m_vrEpoch = 0, m_vrSplit = 0;

        // The eye loop's own GL: a program drawing a textured quad from four clip-space corners (the eye copy, the
        // cutscene screen, the HUD plane, the HUD's alpha from its two pictures), a framebuffer for the swapchain
        // images, the HUD's picture, GPU timestamps.
        struct VrGl
        {
            GLuint program = 0, vao = 0, fbo = 0, sampler = 0;
            GLint uCorner = -1, uUV = -1, uMode = -1, uScale = -1, uTex = -1, uTex2 = -1, uVignette = -1;
            float vignette = 0.0f; // for the next quad drawn
            Target hud;        // the HUD's picture with its alpha (premultiplied)
            Target fakeEye[2]; // a run without a headset: the eye images
            Target mirror[2];  // the desktop window's picture of the left eye ([0]; the port's hand-over makes its own copy)
            GLuint queries[8] = {};
            bool queryUsed[4] = {};
        } m_vgl;

        bool vrGlInit()
        {
            static const char *vs = R"(
uniform vec4 uCorner[4];
uniform vec4 uUV[4];
out vec2 vUV;
void main()
{
    gl_Position = uCorner[gl_VertexID];
    vUV = uUV[gl_VertexID].xy;
}
)";
            static const char *fs = R"(
in vec2 vUV;
uniform sampler2D uTex;
uniform sampler2D uTex2;
uniform int uMode;
uniform float uScale;
uniform float uVignette; // 0 none; else how dark the picture's rim goes (the comfort option, while moving)
out vec4 oColor;
void main()
{
    if (uMode == 0) // a picture, opaque (the eye copy, the cutscene screen)
    {
        vec3 c = texture(uTex, vUV).rgb * uScale;
        if (uVignette > 0.0)
            c *= 1.0 - uVignette * smoothstep(0.50, 0.92, length(vUV - 0.5) * 2.0);
        oColor = vec4(c, 1.0);
    }
    else if (uMode == 1) // a premultiplied picture over what's there (the HUD plane)
        oColor = texture(uTex, vUV) * uScale;
    else if (uMode == 3) // the bow's mark: a ring and a dot, dark at their edges so that they show on anything
    {
        float r = length(vUV - 0.5) * 2.0, w = fwidth(r);
        float ring = abs(r - 0.70), body = 1.0 - smoothstep(0.09, 0.09 + w, ring), dot_ = 1.0 - smoothstep(0.12, 0.12 + w, r);
        float dark = max(1.0 - smoothstep(0.18, 0.18 + w, ring), 1.0 - smoothstep(0.21, 0.21 + w, r));
        float lit = max(body, dot_), a = max(lit, dark * 0.45) * uScale;
        oColor = vec4(vec3(1.0, 0.62, 0.16) * lit * uScale, a);
    }
    else // the HUD's colour and alpha from its picture over black (uTex) and over white (uTex2)
    {
        vec3 b = texture(uTex, vUV).rgb, w = texture(uTex2, vUV).rgb;
        float a = clamp(1.0 - dot(w - b, vec3(1.0 / 3.0)), 0.0, 1.0);
        oColor = vec4(b, a);
    }
}
)";
            m_vgl.program = Renderer::program(vs, fs, {});
            if (!m_vgl.program)
                return false;
            m_vgl.uCorner = glGetUniformLocation(m_vgl.program, "uCorner");
            m_vgl.uUV = glGetUniformLocation(m_vgl.program, "uUV");
            m_vgl.uMode = glGetUniformLocation(m_vgl.program, "uMode");
            m_vgl.uScale = glGetUniformLocation(m_vgl.program, "uScale");
            m_vgl.uVignette = glGetUniformLocation(m_vgl.program, "uVignette");
            m_vgl.uTex = glGetUniformLocation(m_vgl.program, "uTex");
            m_vgl.uTex2 = glGetUniformLocation(m_vgl.program, "uTex2");
            glGenVertexArrays(1, &m_vgl.vao);
            glGenFramebuffers(1, &m_vgl.fbo);
            glGenQueries(8, m_vgl.queries);
            glGenSamplers(1, &m_vgl.sampler);
            glSamplerParameteri(m_vgl.sampler, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glSamplerParameteri(m_vgl.sampler, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glSamplerParameteri(m_vgl.sampler, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glSamplerParameteri(m_vgl.sampler, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            return true;
        }
        // A quad: corners (top left, top right, bottom left, bottom right) in the target's clip space.
        void vrQuad(const float corners[4][4], int mode, float scale, GLuint tex, GLuint tex2 = 0, const float *uvs = nullptr)
        {
            static const float uv[16] = {0, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0};
            glUseProgram(m_vgl.program);
            glBindVertexArray(m_vgl.vao);
            glUniform4fv(m_vgl.uCorner, 4, &corners[0][0]);
            glUniform4fv(m_vgl.uUV, 4, uvs ? uvs : uv);
            glUniform1i(m_vgl.uMode, mode);
            glUniform1f(m_vgl.uScale, scale);
            glUniform1f(m_vgl.uVignette, m_vgl.vignette);
            m_vgl.vignette = 0.0f;
            glUniform1i(m_vgl.uTex, 0);
            glUniform1i(m_vgl.uTex2, 1);
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, tex2);
            glBindSampler(1, m_vgl.sampler);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, tex);
            glBindSampler(0, m_vgl.sampler);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
            glBindSampler(0, 0);
            glBindSampler(1, 0);
        }
        void vrFullQuad(int mode, float scale, GLuint tex, GLuint tex2 = 0)
        {
            static const float full[4][4] = {{-1, 1, 0, 1}, {1, 1, 0, 1}, {-1, -1, 0, 1}, {1, -1, 0, 1}};
            vrQuad(full, mode, scale, tex, tex2);
        }
        // A play-space rectangle into an eye's clip space.
        static void vrPanel(const native_vr::View &eye, const float corners[4][3], float out[4][4])
        {
            for (int k = 0; k < 4; ++k)
            {
                native_vr::project(eye, corners[k], out[k]);
                out[k][2] = 0.0f; // depth unused (no depth test); kept inside the near and far planes
            }
        }
        // The drawn bow's mark (AIM_MARK) at its place in the world, over an eye's picture (fx, fy: the part of it shown).
        template <class F>
        void vrAimMark(const F &f, const native_vr::View &eye, float fx, float fy, float fade)
        {
            float p[3], corners[4][3], q[4][4];
            if (!native_vr::aimMark(p))
                return;
            native_vr::aimMarkCorners(f.head, p, corners);
            vrPanel(eye, corners, q);
            for (int k = 0; k < 4; ++k)
                q[k][0] /= fx, q[k][1] /= fy;
            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            vrQuad(q, 3, fade, 0);
            glDisable(GL_BLEND);
        }
        void vrBindImage(GLuint texture, uint32_t w, uint32_t h)
        {
            glBindFramebuffer(GL_FRAMEBUFFER, m_vgl.fbo);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
            glViewport(0, 0, static_cast<GLsizei>(w), static_cast<GLsizei>(h));
            glDisable(GL_DEPTH_TEST);
            glDisable(GL_STENCIL_TEST);
            glDisable(GL_CULL_FACE);
            glDisable(GL_SCISSOR_TEST);
            glDisable(GL_BLEND);
            glDisable(GL_FRAMEBUFFER_SRGB); // the pictures are gamma-encoded already: copied as they are
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        }
        // Pixels of a texture, top row first (the test paths only: this waits for the GPU).
        static void vrReadTexture(GLuint texture, uint32_t w, uint32_t h, std::vector<uint8_t> &out)
        {
            std::vector<uint8_t> px(static_cast<size_t>(w) * h * 4u);
            GLint packBuffer = 0, alignment = 4;
            glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &packBuffer);
            glGetIntegerv(GL_PACK_ALIGNMENT, &alignment);
            glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, texture);
            glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
            glPixelStorei(GL_PACK_ALIGNMENT, alignment);
            glBindBuffer(GL_PIXEL_PACK_BUFFER, static_cast<GLuint>(packBuffer));
            out.resize(px.size());
            const size_t row = static_cast<size_t>(w) * 4u;
            for (uint32_t y = 0; y < h; ++y)
                std::memcpy(&out[static_cast<size_t>(y) * row], &px[static_cast<size_t>(h - 1u - y) * row], row);
        }
        // SOTC_VR_DUMP_EVERY: a picture as a PPM (with the share of pure black pixels).
        static void vrDump(const char *what, uint64_t index, GLuint texture, uint32_t w, uint32_t h, const char *note)
        {
            const char *dir = native_vr::settings().dumpDir ? native_vr::settings().dumpDir : "vr-dumps";
            std::vector<uint8_t> px;
            vrReadTexture(texture, w, h, px);
            char path[512];
            std::snprintf(path, sizeof path, "%s/%s-%06llu.ppm", dir, what, static_cast<unsigned long long>(index));
            uint64_t black = 0;
            if (FILE *file = std::fopen(path, "wb"))
            {
                std::fprintf(file, "P6\n%u %u\n255\n", w, h);
                std::vector<uint8_t> line(static_cast<size_t>(w) * 3u);
                for (uint32_t y = 0; y < h; ++y)
                {
                    const uint8_t *src = &px[static_cast<size_t>(y) * w * 4u];
                    for (uint32_t x = 0; x < w; ++x)
                    {
                        std::memcpy(&line[x * 3u], &src[x * 4u], 3);
                        black += (src[x * 4u] | src[x * 4u + 1] | src[x * 4u + 2]) == 0 ? 1u : 0u;
                    }
                    std::fwrite(line.data(), 1, line.size(), file);
                }
                std::fclose(file);
            }
            std::fprintf(stderr, "[vr-dump] %s: %ux%u, black %.1f%% %s\n", path, w, h, 100.0 * black / (static_cast<double>(w) * h), note ? note : "");
        }

        // The eye loop. Returns true when the backend is stopping (the worker ends), false when the session ended
        // (the port's flat loop takes over).
        bool vrLoop()
        {
            using native_vr::EyeMode;
            const native_vr::Settings &s = native_vr::settings();
            std::fprintf(stderr, "[vr] GPU: %s, OpenGL %s\n", reinterpret_cast<const char *>(glGetString(GL_RENDERER)),
                         reinterpret_cast<const char *>(glGetString(GL_VERSION)));
            if (!vrGlInit())
            {
                std::fprintf(stderr, "[vr] the eye loop's GL program didn't build: the game runs flat\n");
                native_vr::stop();
                return false;
            }
            if (s.dumpEvery && s.dumpDir)
                native_vr::makeDir(s.dumpDir);
            const bool identity = s.eyeMode == EyeMode::Identity;
            static const bool cullCheck = std::getenv("SOTC_VR_CULL_CHECK") != nullptr;
            // SOTC_VR_EDGE_CHECK=1 (tests): both pictures are the left eye's view, the second with leaves and fur drawn as the port does
            static const bool edgeCheck = std::getenv("SOTC_VR_EDGE_CHECK") != nullptr;
            native_vr::testStartDelay();
            int scene = -1;       // shown: 0 the world around the head, 1 the flat picture on a screen (cutscenes, menus)
            int wantOther = 0;    // fresh frames in a row that want the other scene
            double switchAt = -1; // the fade's start
            float lastVignette = 0.0f;
            double cutAt = -1;    // first person: the view jumped (into or out of Wander's head, a respawn): in from black
            float screenYaw = 0, screenHeight = 0;
            bool haveScene = false; // the renderer holds a frame the eyes can be drawn from
            bool hudValid = false, flatValid = false, everDrawn = false, stopping = false;
            uint32_t flatW = 0, flatH = 0;
            native_vr::Intrinsics in[2]; // [0] the frame's camera, [1] the one its first draws were made with
            native_vr::Frame lastDrawn;
            bool lastWorld = false;  // the pictures last sent were the world's, fully faded in
            bool tight = false;      // REDRAW=auto: the frame time is short, so frames without a new game frame send the last pictures again
            double workMs = 0;       // a drawn world frame's time on this thread, smoothed
            float autoScale = 1.0f; // AUTO_RES: on top of EYE_RES
            double autoGpu = 0.0, autoCpu = 0.0, autoAt = 0.0;
            uint32_t autoN = 0;
            uint32_t cullChecks = 0;
            uint64_t hudHash = 0;
            int hudAge = 0;
            int qi = 0;
            uint64_t identityChecks = 0;
            for (;;)
            {
                native_vr::Frame f;
                const bool began = native_vr::beginFrame(f);
                if (!began && native_vr::quit())
                    break;
                const double busy0 = native_vr::clockSeconds();

                // ---- the hand-over, as the port's flat loop takes it ----
                bool queued = false, uploadsOnly = false, timed = false, fresh = false;
                native_vr::PerfNote note;
                uint32_t width = 0, height = 0;
                {
                    std::unique_lock<std::mutex> lock(m_mutex);
                    if (m_stopping)
                    {
                        stopping = true;
                        break;
                    }
                    m_busy = true;
                    while (m_stateCommand)
                    {
                        auto operation = std::move(m_stateCommand);
                        m_stateCommand = {};
                        lock.unlock();
                        operation();
                        lock.lock();
                    }
                    if (!m_side.empty())
                    {
                        m_sideApplying.swap(m_side);
                        m_sideBytes = 0;
                        m_idle.notify_all(); // the queue has room again
                    }
                    if (m_queued)
                    {
                        m_queued = false;
                        queued = true;
                        width = m_width, height = m_height;
                        timed = m_timed;
                        uploadsOnly = m_uploadsOnly;
                        m_uploadsOnly = false;
                    }
                }
                if (!m_sideApplying.empty())
                    r->applyUploadList(m_sideApplying);
                if (queued && uploadsOnly)
                    r->applyUploads();
                else if (queued)
                {
                    const uint64_t start = timed ? native_renderer::nowUs() : 0u;
                    ++r->arenaFrame;
                    r->applyUploads();
                    if (r->hold)
                        haveScene = false; // held (a cut still loading): its draws are not a picture; the last one stays
                    else
                    {
                        fresh = true;
                        haveScene = true;
                        in[0] = native_vr::intrinsics(r->vrCam);
                        {
                            const native_vr::FrameCamera before = native_vr::cameraBefore(r->vrCam);
                            in[1] = before.valid ? native_vr::intrinsics(before) : in[0];
                            if (!in[1].ok)
                                in[1] = in[0];
                        }
                        if (r->vrCam.cut && (cutAt < 0 || f.now - cutAt > 0.5))
                            cutAt = f.now;
                        r->vrBuildLists(identity);
                        // The HUD's picture is drawn again when its draws changed, and every 15 game frames anyway
                        // (a texture's contents can change under the same draws).
                        if (!s.hudReuse || r->vrHudHash != hudHash || ++hudAge >= 15)
                            hudValid = false, hudHash = r->vrHudHash, hudAge = 0;
                        if (cullCheck)
                            r->vrCullCheck();
                        r->vrUnwiden(in); // (the eyes' lists keep the draws' own clips)
                        // The scene: the screen while the cutscene bars are up or the frame has no world (menus, logos).
                        // (A frame made through the head's wide camera stays in the eyes: the bars came up after its camera.)
                        const bool screenNow = !identity && (!in[0].ok || r->vrWorldDraws == 0u || (s.cinema && r->vrCam.bars > 0.02f && !r->vrCam.wide));
                        const int want = screenNow ? 1 : 0;
                        if (scene < 0)
                        {
                            scene = want, switchAt = f.now;
                            std::fprintf(stderr, "[vr] scene: %s from game frame %llu (bars %.2f, %s camera, world draws %u, flat 2D %zu, full-screen 2D %u, cutscene bars left out %u, depth-tested 2D %u, screen copies %u, trails %u; %u of %zu draws before the camera was built)\n", scene ? "screen" : "world",
                                         static_cast<unsigned long long>(r->vrCam.gameFrame), r->vrCam.bars, r->vrCam.wide ? "head" : "game", r->vrWorldDraws,
                                         r->vrHudDraws.size(), r->vrVeils, r->vrBars, r->vrDepth2d, r->vrCopies, r->vrTrails, r->vrSplitDraws, r->draws.size());
                        }
                        else if (want != scene)
                        {
                            // onto the screen at once, back to the world after 8 frames without it (a cut's last frames)
                            if (++wantOther >= (want == 1 ? 1 : 8))
                            {
                                scene = want;
                                switchAt = f.now;
                                wantOther = 0;
                                std::fprintf(stderr, "[vr] scene: %s from game frame %llu (bars %.2f, %s camera, world draws %u, flat 2D %zu, full-screen 2D %u, cutscene bars left out %u, depth-tested 2D %u, screen copies %u, trails %u; %u of %zu draws before the camera was built)\n",
                                             scene ? "screen" : "world", static_cast<unsigned long long>(r->vrCam.gameFrame), r->vrCam.bars,
                                             r->vrCam.wide ? "head" : "game", r->vrWorldDraws, r->vrHudDraws.size(), r->vrVeils, r->vrBars, r->vrDepth2d, r->vrCopies, r->vrTrails,
                                             r->vrSplitDraws, r->draws.size());
                            }
                        }
                        else
                            wantOther = 0;
                        if (scene == 1 && switchAt == f.now)
                        {
                            // the screen goes where the head looks as it opens
                            screenYaw = native_vr::headYaw(f.head);
                            screenHeight = f.head.pos[1];
                        }
                        // The flat picture, exactly as the port draws and shows it: the desktop window, snapshots, and
                        // what the cutscene screen shows.
                        // (MIRROR=eye: during play the window shows the left eye instead, and this pass is not made)
                        if (s.mirror || scene == 1 || identity)
                        {
                            const double t0 = native_vr::clockSeconds();
                            r->render(width, height, timed);
                            flatValid = true;
                            flatW = width, flatH = height;
                            note.flatMs = (native_vr::clockSeconds() - t0) * 1e3;
                        }
                        else
                            flatValid = false;
                    }
                    r->evictUnused();
                    if (timed)
                        r->stats.renderUs += native_renderer::nowUs() - start - r->stats.presentUs - r->stats.readbackUs;
                }
                if (f.recentred)
                    screenYaw = 0.0f, screenHeight = f.head.pos[1];

                // ---- the eyes ----
                const bool canDraw = began && f.render;
                const bool world = canDraw && haveScene && scene == 0 && in[0].ok;
                const bool screen = canDraw && !world && scene == 1 && flatValid;
                const uint32_t ew = m_eyeW, eh = m_eyeH;
                // (the purity test draws the eyes at the flat picture's size, to compare pixel for pixel)
                // (EYE_RES and AUTO_RES: the eyes drawn smaller than the headset's pictures, and stretched as they are copied)
                const float res = std::clamp(s.eyeRes * (s.autoRes ? autoScale : 1.0f), 0.5f, 1.0f);
                const auto part = [&](uint32_t full) { return res >= 0.999f ? full : (static_cast<uint32_t>(static_cast<float>(full) * res) + 4u) & ~7u; };
                const uint32_t rw = identity && flatValid ? flatW : part(ew), rh = identity && flatValid ? flatH : part(eh);
                GLuint pic[2] = {0, 0};
                bool hudShown = false;
                double gpuMs = 0.0;
                uint32_t eyeDraws = 0, eyeCulled = 0;
                const int slot = qi & 3;
                // (getting on and off the horse the game thread darkens the picture)
                const float fade = std::min(switchAt < 0 ? 1.0f : static_cast<float>(std::clamp((f.now - switchAt - 0.25) / 0.35, 0.0, 1.0)),
                                            cutAt < 0 ? 1.0f : static_cast<float>(std::clamp((f.now - cutAt - 0.06) / 0.30, 0.0, 1.0))) *
                                   (1.0f - native_vr::dim(f.now));
                // (a picture darkened for longer than half a second is written down with what did it)
                {
                    static double darkFrom = -1;
                    static int told = 0;
                    if (world && fade < 0.2f && darkFrom < 0)
                        darkFrom = f.now;
                    else if (darkFrom >= 0 && (fade >= 0.2f || !world))
                    {
                        if (f.now - darkFrom > 0.5 && ++told <= 60)
                            std::fprintf(stderr, "[vr] the picture was dark for %.2f s (now: scene change %.1f s ago, view jump %.1f s ago, darkened by the game thread %.2f)\n", f.now - darkFrom,
                                         switchAt < 0 ? -1.0 : f.now - switchAt, cutAt < 0 ? -1.0 : f.now - cutAt, static_cast<double>(native_vr::dim(f.now)));
                        darkFrom = -1;
                    }
                }
                const bool dumpNow = s.dumpEvery && f.index % static_cast<uint64_t>(s.dumpEvery) == 0u && native_vr::gameTick() >= s.dumpFrom;
                // No new game frame and the last pictures were this scene's: they can go out again as they are, and
                // the runtime turns them to where the head is now.
                const bool reuse = world && !fresh && everDrawn && lastWorld && fade >= 1.0f && !identity && !dumpNow &&
                                   (s.redraw == 1 || (s.redraw == 2 && tight));
                if (world && !reuse)
                {
                    const double t0 = native_vr::clockSeconds();
                    // GPU timestamps around the frame's work, read 3 frames later
                    if (m_vgl.queryUsed[slot])
                    {
                        GLuint available = 0;
                        glGetQueryObjectuiv(m_vgl.queries[slot * 2 + 1], GL_QUERY_RESULT_AVAILABLE, &available);
                        if (available)
                        {
                            GLuint64 t0 = 0, t1 = 0;
                            glGetQueryObjectui64v(m_vgl.queries[slot * 2], GL_QUERY_RESULT, &t0);
                            glGetQueryObjectui64v(m_vgl.queries[slot * 2 + 1], GL_QUERY_RESULT, &t1);
                            gpuMs = t1 > t0 ? static_cast<double>(t1 - t0) / 1e6 : 0.0;
                        }
                    }
                    glQueryCounter(m_vgl.queries[slot * 2], GL_TIMESTAMP);
                    // The HUD follows only the game frame: drawn once per frame, over black and over white.
                    if (!hudValid && !r->vrHudDraws.empty())
                    {
                        const uint32_t hw = static_cast<uint32_t>(512.0f * s.hudScale), hh = static_cast<uint32_t>(448.0f * s.hudScale);
                        const float none[2][16] = {};
                        const GLuint overBlack = r->vrRender(2, Renderer::kVrHud, none, in, hw, hh, false);
                        const GLuint overWhite = r->vrRender(3, Renderer::kVrHud, none, in, hw, hh, true);
                        if (m_vgl.hud.width != hw || m_vgl.hud.height != hh)
                            Renderer::makeTarget(m_vgl.hud, hw, hh, false);
                        vrBindImage(m_vgl.hud.texture, hw, hh);
                        vrFullQuad(2, 1.0f, overBlack, overWhite);
                        hudValid = true;
                    }
                    const double t1 = native_vr::clockSeconds();
                    note.hudMs = (t1 - t0) * 1e3;
                    hudShown = hudValid && !r->vrHudDraws.empty();
                    for (int e = 0; e < 2; ++e)
                    {
                        // (EYE_CULL=check: both pictures are the left eye's view, the second with nothing left out)
                        float G[2][16];
                        for (int k = 0; k < 2; ++k)
                            native_vr::eyeMatrix(in[k], f.eye[s.eyeCullCheck || edgeCheck ? 0 : e], identity ? EyeMode::Identity : EyeMode::Gameplay, G[k]);
                        r->vrNoCull = s.eyeCullCheck && e == 1;
                        r->vrOldEdges = edgeCheck && e == 1;
                        pic[e] = r->vrRender(e, Renderer::kVrEye, G, in, rw, rh, false, identity);
                        if (e == 0)
                            eyeDraws = r->vrPassDrawn, eyeCulled = r->vrPassCulled;
                    }
                    r->vrNoCull = r->vrOldEdges = false;
                    note.eyesMs = (native_vr::clockSeconds() - t1) * 1e3;
                    if (s.eyeCullCheck && fresh && !identity && (cullChecks++ % 20u) == 0u)
                    {
                        std::vector<uint8_t> a, b;
                        vrReadTexture(pic[0], rw, rh, a);
                        vrReadTexture(pic[1], rw, rh, b);
                        uint64_t any = 0, big = 0;
                        for (size_t i = 0; i + 3 < a.size() && i + 3 < b.size(); i += 4)
                        {
                            const int d = std::max({std::abs(a[i] - b[i]), std::abs(a[i + 1] - b[i + 1]), std::abs(a[i + 2] - b[i + 2])});
                            any += d != 0 ? 1u : 0u;
                            big += d > 8 ? 1u : 0u;
                        }
                        std::fprintf(stderr, "[vr-eyecull] game frame %llu, head yaw %.0f: %u of %u draws left out; the picture with and without them differs in %llu of %u pixels (by more than 8 of 255: %llu)\n",
                                     static_cast<unsigned long long>(r->vrCam.gameFrame), native_vr::headYaw(f.head) * 57.29578, eyeCulled, eyeDraws + eyeCulled,
                                     static_cast<unsigned long long>(any), rw * rh, static_cast<unsigned long long>(big));
                    }
                }
                const GLuint flatTexture = r->colorPlain.texture;
                const uint64_t gameFrame = r->vrCam.gameFrame;
                // The renderer is free again: the game may hand over its next frame while the GPU works on this one.
                {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    m_busy = false;
                    m_idle.notify_all();
                }
                const double busyMs = (native_vr::clockSeconds() - busy0) * 1e3;

                bool drawn = false, resubmit = false;
                if (canDraw && !reuse && (world || screen || !everDrawn))
                {
                    GLuint image[2] = {0, 0};
                    if (native_vr::fake())
                        for (int e = 0; e < 2; ++e)
                        {
                            if (m_vgl.fakeEye[e].width != ew || m_vgl.fakeEye[e].height != eh)
                                Renderer::makeTarget(m_vgl.fakeEye[e], ew, eh, false);
                            image[e] = m_vgl.fakeEye[e].texture;
                        }
                    else
                        image[0] = native_vr::acquire(0), image[1] = native_vr::acquire(1);
                    for (int e = 0; e < 2 && image[0] && image[1]; ++e)
                    {
                        vrBindImage(image[e], ew, eh);
                        if (world)
                        {
                            m_vgl.vignette = lastVignette = native_vr::vignette(f.now); // (the comfort option: the rim darkens while he moves)
                            vrFullQuad(0, fade, pic[e]);
                            if (hudShown)
                            {
                                float corners[4][3], q[4][4];
                                native_vr::hudCorners(f.head, 0.75f, corners);
                                vrPanel(f.eye[edgeCheck ? 0 : e], corners, q);
                                glEnable(GL_BLEND);
                                glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
                                vrQuad(q, 1, fade, m_vgl.hud.texture);
                                glDisable(GL_BLEND);
                            }
                            vrAimMark(f, f.eye[edgeCheck ? 0 : e], 1.0f, 1.0f, fade);
                        }
                        else
                        {
                            glClearColor(0, 0, 0, 1);
                            glClear(GL_COLOR_BUFFER_BIT);
                            if (screen)
                            {
                                float corners[4][3], q[4][4];
                                native_vr::cinemaCorners(screenYaw, screenHeight, 0.75f, corners); // the picture is shown 4:3
                                vrPanel(f.eye[e], corners, q);
                                vrQuad(q, 0, fade, flatTexture);
                            }
                        }
                        glFlush(); // each eye handed to the GPU as soon as it's drawn
                    }
                    if (world)
                    {
                        glQueryCounter(m_vgl.queries[slot * 2 + 1], GL_TIMESTAMP);
                        m_vgl.queryUsed[slot] = true;
                        ++qi;
                    }
                    if (dumpNow && image[0] && image[1])
                    {
                        // (tests: where each controller's grip point falls in the left eye's picture, from the top left)
                        for (int h = 0; h < 2; ++h)
                        {
                            native_vr::Hand hd;
                            float c[4];
                            if (!native_vr::hand(h, hd))
                                continue;
                            native_vr::project(f.eye[0], hd.pos, c);
                            if (c[3] > 0.01f)
                                std::fprintf(stderr, "[vr-dump] eye frame %llu: the %s controller is at pixel %.0f %.0f of the left eye's picture (%.2f m ahead)\n",
                                             static_cast<unsigned long long>(f.index), h ? "right" : "left", (c[0] / c[3] * 0.5f + 0.5f) * static_cast<float>(ew),
                                             (0.5f - c[1] / c[3] * 0.5f) * static_cast<float>(eh), c[3]);
                        }
                        {
                            float m[3], c[4];
                            if (native_vr::aimMark(m))
                            {
                                native_vr::project(f.eye[0], m, c);
                                std::fprintf(stderr, "[vr-dump] eye frame %llu: the bow's mark is at pixel %.0f %.0f of the left eye's picture (%.2f m ahead)\n", static_cast<unsigned long long>(f.index),
                                             (c[0] / c[3] * 0.5f + 0.5f) * static_cast<float>(ew), (0.5f - c[1] / c[3] * 0.5f) * static_cast<float>(eh), c[3]);
                            }
                        }
                        {
                            float marks[8][3], c[4];
                            const int n = native_vr::debugMarks(marks);
                            for (int i = 0; i < n; ++i)
                            {
                                native_vr::project(f.eye[0], marks[i], c);
                                if (c[3] > 0.01f)
                                    std::fprintf(stderr, "[vr-dump] eye frame %llu: mark %d is at pixel %.0f %.0f of the left eye's picture (%.2f m ahead)\n",
                                                 static_cast<unsigned long long>(f.index), i, (c[0] / c[3] * 0.5f + 0.5f) * static_cast<float>(ew),
                                                 (0.5f - c[1] / c[3] * 0.5f) * static_cast<float>(eh), c[3]);
                            }
                        }
                        char note[352];
                        std::snprintf(note, sizeof note, "(%s, game frame %llu, eye frame %llu, head yaw %.1f, fade %.2f, vignette %.2f, %s camera, %u draws: world %u, depth-tested 2D %u, copies %u, before the camera %u)",
                                      world ? "world" : screen ? "screen" : "black", static_cast<unsigned long long>(gameFrame), static_cast<unsigned long long>(f.index),
                                      native_vr::headYaw(f.head) * 57.29578, fade, lastVignette, r->vrCam.own ? "first-person" : r->vrCam.wide ? "head" : "game", static_cast<unsigned>(r->vrEyeDraws.size()),
                                      r->vrWorldDraws, r->vrDepth2d, r->vrCopies, r->vrSplitDraws);
                        vrDump("vr-eye0", f.index, image[0], ew, eh, note);
                        vrDump("vr-eye1", f.index, image[1], ew, eh, note);
                        if (flatValid)
                            vrDump("vr-flat", f.index, flatTexture, flatW, flatH, "(the flat picture of the newest game frame)");
                        if (world && hudShown)
                            vrDump("vr-hud", f.index, m_vgl.hud.texture, m_vgl.hud.width, m_vgl.hud.height, "(premultiplied colour)");
                    }
                    if (identity && world && fresh && flatValid && (identityChecks++ % 30u) == 0u)
                    {
                        // The replay's purity test: both eyes drawn with the game's own view, each from its own targets,
                        // must be the same picture; and the same as the flat picture but for the motion trail (left out).
                        std::vector<uint8_t> a, b, c;
                        vrReadTexture(pic[0], rw, rh, a);
                        vrReadTexture(pic[1], rw, rh, b);
                        vrReadTexture(flatTexture, flatW, flatH, c);
                        uint64_t lr = 0, lf = 0, lfBig = 0;
                        for (size_t i = 0; i + 3 < a.size() && i + 3 < b.size() && i + 3 < c.size(); i += 4)
                        {
                            lr += (a[i] != b[i] || a[i + 1] != b[i + 1] || a[i + 2] != b[i + 2]) ? 1u : 0u;
                            const int d = std::max({std::abs(a[i] - c[i]), std::abs(a[i + 1] - c[i + 1]), std::abs(a[i + 2] - c[i + 2])});
                            lf += d != 0 ? 1u : 0u;
                            lfBig += d > 8 ? 1u : 0u;
                        }
                        std::fprintf(stderr, "[vr-identity] game frame %llu: left vs right differ in %llu of %u pixels; left vs flat in %llu (by more than 8 of 255: %llu)\n",
                                     static_cast<unsigned long long>(gameFrame), static_cast<unsigned long long>(lr), rw * rh, static_cast<unsigned long long>(lf),
                                     static_cast<unsigned long long>(lfBig));
                    }
                    const double t0 = native_vr::clockSeconds();
                    glFinish(); // the images are complete before they are released to the compositor
                    const double t1 = native_vr::clockSeconds();
                    note.finishMs = (t1 - t0) * 1e3;
                    native_vr::release(0);
                    native_vr::release(1);
                    drawn = image[0] && image[1];
                    if (drawn)
                    {
                        everDrawn = true;
                        lastDrawn = f;
                        lastWorld = world && fade >= 1.0f;
                    }
                    if (world && !dumpNow)
                    {
                        // REDRAW=auto: is there time to draw the eyes again on frames without a new game frame?
                        const double period = f.period > 0 ? static_cast<double>(f.period) / 1e6 : 1000.0 / 72.0;
                        workMs = workMs > 0 ? workMs * 0.9 + (t1 - busy0) * 1e3 * 0.1 : (t1 - busy0) * 1e3;
                        const bool was = tight;
                        tight = tight ? workMs > 0.5 * period : workMs > 0.65 * period;
                        if (tight != was)
                            std::fprintf(stderr, "[vr] redraw: a drawn frame takes %.1f ms of %.1f; frames without a new game frame are %s\n", workMs, period,
                                         tight ? "sent again as they are" : "drawn again for the head");
                    }
                }
                else if (canDraw && everDrawn)
                    resubmit = true; // a held frame, or one sent again: the last eye pictures, with the pose they were drawn for
                {
                    // The VR menu's panel: a new picture of it goes into its own layer's texture (the state touched
                    // is put back as it was).
                    uint32_t menuTex = 0, mw = 0, mh = 0;
                    const uint8_t *menuPixels = nullptr;
                    if (began && native_vr::menuAcquire(menuTex, menuPixels, mw, mh))
                    {
                        GLint unpack = 0, align = 4, rowLength = 0, bound = 0;
                        glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpack);
                        glGetIntegerv(GL_UNPACK_ALIGNMENT, &align);
                        glGetIntegerv(GL_UNPACK_ROW_LENGTH, &rowLength);
                        glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
                        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
                        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
                        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
                        glBindTexture(GL_TEXTURE_2D, menuTex);
                        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, static_cast<GLsizei>(mw), static_cast<GLsizei>(mh), GL_RGBA, GL_UNSIGNED_BYTE, menuPixels);
                        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(bound));
                        glPixelStorei(GL_UNPACK_ROW_LENGTH, rowLength);
                        glPixelStorei(GL_UNPACK_ALIGNMENT, align);
                        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, static_cast<GLuint>(unpack));
                        glFlush();
                        native_vr::menuReleased();
                    }
                }
                glBindFramebuffer(GL_FRAMEBUFFER, 0);
                glBindVertexArray(r->vao);
                r->boundFbo = r->boundProgram = ~0u;
                if (began)
                {
                    if (resubmit)
                    {
                        native_vr::Frame g = f;
                        g.eye[0] = lastDrawn.eye[0], g.eye[1] = lastDrawn.eye[1], g.head = lastDrawn.head;
                        native_vr::endFrame(g, true, ew, eh);
                    }
                    else
                        native_vr::endFrame(f, drawn, ew, eh);
                    note.busyMs = busyMs, note.gpuMs = gpuMs, note.fresh = fresh, note.reused = reuse && resubmit;
                    note.handed = queued && !uploadsOnly;
                    note.scene = !(drawn || resubmit) ? "none" : world ? "play" : "screen";
                    note.draws = eyeDraws, note.culled = eyeCulled;
                    if (world && !reuse)
                        note.w = rw, note.h = rh;
                    note.meshes = static_cast<uint32_t>(r->meshes.size()), note.textures = static_cast<uint32_t>(r->textures.size());
                    // AUTO_RES: every 3 s, one step of a tenth. Down when the graphics card needs more than 0.95 of a
                    // frame and it is the card, not the draw calls, that takes the time; up when a step more still fits.
                    if (s.autoRes && world && !reuse && gpuMs > 0.0)
                    {
                        autoGpu += gpuMs, autoCpu += note.eyesMs, ++autoN;
                        if (autoAt <= 0.0)
                            autoAt = f.now;
                        if (f.now - autoAt >= 3.0 && autoN >= 60u)
                        {
                            const double period = f.period > 0 ? static_cast<double>(f.period) / 1e6 : 1000.0 / 72.0, gpu = autoGpu / autoN, cpu = autoCpu / autoN;
                            const float was = autoScale;
                            if (gpu > 0.95 * period && cpu < 0.7 * gpu)
                                autoScale = std::max(0.6f, autoScale - 0.1f);
                            else if (gpu < 0.62 * period)
                                autoScale = std::min(1.0f, autoScale + 0.1f);
                            static uint32_t told = 0;
                            if (autoScale != was && ++told <= 200u)
                                std::fprintf(stderr, "[vr] eye picture size: %.0f%% now (the graphics card took %.1f ms of %.1f, the draw calls %.1f)\n", 100.0 * std::clamp(s.eyeRes * autoScale, 0.5f, 1.0f), gpu, period, cpu);
                            autoGpu = autoCpu = 0.0, autoN = 0, autoAt = f.now;
                        }
                    }
                    native_vr::notePerf(note);
                }
                // ---- the desktop window: what the left eye sees, once per game frame, after the eyes went out ----
#ifdef PS2X_NATIVE_GL_SHARED
                const bool windowTakes = r->sharePresentation;
#else
                const bool windowTakes = false;
#endif
                if (s.mirrorEye && drawn && world && fresh && !identity && pic[0] && (windowTakes || dumpNow))
                {
                    const uint32_t mw = 1440, mh = 1080;
                    Target &m = m_vgl.mirror[0];
                    if (m.width != mw || m.height != mh)
                        Renderer::makeTarget(m, mw, mh, false);
                    // the middle of the eye's picture, cut to the window's 4:3
                    const float fy = std::min(1.0f, (static_cast<float>(rw) * 0.75f) / static_cast<float>(rh));
                    const float fx = std::min(1.0f, (static_cast<float>(rh) / 0.75f) / static_cast<float>(rw));
                    const float u0 = 0.5f - fx * 0.5f, u1 = 0.5f + fx * 0.5f, v0 = 0.5f - fy * 0.5f, v1 = 0.5f + fy * 0.5f;
                    const float uv[16] = {u0, v1, 0, 0, u1, v1, 0, 0, u0, v0, 0, 0, u1, v0, 0, 0};
                    static const float full[4][4] = {{-1, 1, 0, 1}, {1, 1, 0, 1}, {-1, -1, 0, 1}, {1, -1, 0, 1}};
                    vrBindImage(m.texture, mw, mh);
                    vrQuad(full, 0, fade, pic[0], 0, uv);
                    if (hudShown)
                    {
                        float corners[4][3], q[4][4];
                        native_vr::hudCorners(f.head, 0.75f, corners);
                        vrPanel(f.eye[0], corners, q);
                        for (int k = 0; k < 4; ++k)
                            q[k][0] /= fx, q[k][1] /= fy;
                        glEnable(GL_BLEND);
                        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
                        vrQuad(q, 1, fade, m_vgl.hud.texture);
                        glDisable(GL_BLEND);
                    }
                    vrAimMark(f, f.eye[0], fx, fy, fade);
                    if (dumpNow)
                        vrDump("vr-mirror", f.index, m.texture, mw, mh, "(the desktop window's picture)");
#ifdef PS2X_NATIVE_GL_SHARED
                    if (windowTakes)
                    {
                        // handed over as the port hands its own picture: publishShared copies colorPlain for the window
                        std::swap(r->colorPlain, m);
                        const bool published = r->publishShared(mw, mh);
                        std::swap(r->colorPlain, m);
                        static bool said = false;
                        if (!said)
                        {
                            said = true;
                            std::fprintf(stderr, "[vr] the desktop window shows the left eye's picture (%ux%u)%s\n", mw, mh, published ? "" : ": the hand-over failed");
                        }
                    }
#endif
                    glBindFramebuffer(GL_FRAMEBUFFER, 0);
                    glBindVertexArray(r->vao);
                    r->boundFbo = r->boundProgram = ~0u;
                }
            }
            if (!stopping)
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                m_busy = false;
                m_idle.notify_all();
            }
            native_vr::stop();
            destroyTarget(m_vgl.hud);
            destroyTarget(m_vgl.fakeEye[0]);
            destroyTarget(m_vgl.fakeEye[1]);
            destroyTarget(m_vgl.mirror[0]);
            destroyTarget(m_vgl.mirror[1]);
            glBindVertexArray(r->vao);
            m_vr = false;
            if (!stopping && native_vr::testRun())
            {
                // A test run whose session ended (the SAFETY stop, or the runtime closed it): the run ends here.
                std::fprintf(stderr, "[vr] the run ends here\n");
                std::fflush(nullptr);
                std::_Exit(0);
            }
            return stopping;
        }
        static void destroyTarget(Target &t) { Renderer::destroyTarget(t); }
