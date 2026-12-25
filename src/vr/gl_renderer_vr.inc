// SotC VR mod: the renderer's part of the eye loop. Included inside `struct Renderer` of the port's
// native_renderer_gl.cpp (the mod's copy under port/), only with PS2X_VR.
//
// The recorded game frame is drawn again for each eye at the headset's rate: a pass of render() with the frame's
// draw list replaced by the eye's (each world draw's clip matrix taken to the eye, the flat 2D left out) and the
// renderer's picture-sized targets and effect history swapped for the eye's own.
//
// Ported from astromaddie/sotc-vr (GPL-3.0), commit 256b05a "an OpenXR eye loop on the native renderer's GL context"
// (PS2Recomp/ps2xRuntime/src/lib/native/native_renderer_gl.cpp: VrPass, vrVeil, vrSkip, VrSlot, vrSwap, vrRender).
// Changed for the port's 1.2.38 renderer: its target list; the eye's draws as a list of their own, made once per
// game frame, instead of a test and a matrix per draw inside render() (so render() itself has two small changes).

        enum VrMode : int { kVrEye = 0, kVrHud = 1 };
        struct VrPass
        {
            bool on = false; // render() is drawing a VR pass: no arena upload if it is there, no history copy, no present
            int mode = kVrEye;
        } vr;
        uint64_t vrArenaUploaded = ~0ull; // the frame whose arena is in the GPU's buffer (the replays don't send it again)
        native_vr::FrameCamera vrCam;     // the frame's camera (handed over with its draws)
        std::vector<Draw> vrEyeDraws;     // the frame's draws an eye shows: the world, the depth-tested 2D, the full-screen veils
        std::vector<Draw> vrHudDraws;     // the flat 2D (the HUD, text): on a plane in front of the head
        std::vector<float> vrBaseClips;   // vrEyeDraws' own clip matrices (16 each), as the game made them
        std::vector<uint8_t> vrEyeMoves;  // vrEyeDraws: 1 = the draw is placed in the world, its clip goes to the eye
        std::vector<uint8_t> vrEyeBefore; // vrEyeDraws: 1 = recorded before the game built the frame's camera (vrCam.split)
        uint32_t vrSplitDraws = 0;        // how many of the frame's draws those are
        uint32_t vrWorldDraws = 0, vrVeils = 0, vrDepth2d = 0, vrCopies = 0, vrTrails = 0, vrBars = 0;
        // Draws no eye sees are left out of an eye's pass: a draw with a box (a static mesh's, or a frame mesh's own
        // vertices) whose 8 corners are all outside one side of the eye's view.
        std::vector<float> vrBoxes;       // vrEyeDraws: model-space box, min xyz then max xyz
        std::vector<uint8_t> vrHasBox;    // vrEyeDraws: 1 = the box is known and the draw may be left out
        std::vector<Draw> vrPassDraws;    // the eye pass's own list
        uint32_t vrPassDrawn = 0, vrPassCulled = 0; // of the last eye pass
        bool vrNoCull = false;            // this pass draws everything (EYE_CULL=check)
        // The game shows its sky and far scenery, and fades the far world into them, through a 256 x 256 copy of the
        // backdrop stretched over the picture (the PS2's bgEnd). Over an eye's 90 degrees that is 3 texels a degree.
        // An eye pass keeps the copy at this fraction of its own size instead (0: the PS2's size).
        float vrFar = 0.0f;
        bool vrOldEdges = false; // (tests: this pass draws leaves and fur as the port does, whatever FAST_EDGES says)
        bool vrEyePass = false; // an eye pass is being drawn (the shadow volumes are counted by depth-fail then)
        // SOTC_VR_PROF=1: where the GPU's time goes in a left eye pass, one pass in 12 (GPU timestamps between the
        // renderer's stages; read back at the next measured pass). Buckets: 0 before the scene, 1 between layers,
        // 2 bloom mask, 3 fog, 4 shadows, 5 glow, 6 bloom, 7 refraction, 8 blur and depth of field, 9 the redraw
        // before the picture, 10 after the scene, 20 + layer: the scene's draws by the game's layer.
        struct VrProf
        {
            static constexpr int kMax = 384, kBuckets = 64;
            GLuint q[kMax] = {};
            int bucket[kMax] = {};
            uint32_t drawsAt[kMax] = {};
            int n = 0;
            bool on = false, made = false, waiting = false;
            double ms[kBuckets] = {};
            uint64_t draws[kBuckets] = {};
            uint64_t passes = 0, tick = 0;
            uint32_t drawn = 0;
        } vrProf;
        // The shadow volumes' fill (run pf2 at the first colossus: 4 draws, 2.3 ms of a left eye's 5.7): a volume
        // can only change the count of a pixel whose depth lies inside the volume's own range of depth. Nearer than
        // all of it, every face fails the depth test and a closed volume's count comes to 0; farther than all of it,
        // every face passes and nothing is counted. The GPU's depth bounds test leaves those pixels out before they
        // are filled. (EXT_depth_bounds_test; SOTC_VR_SHADOW_BOUNDS=1: on; off by default.)
        typedef void (__stdcall *VrDepthBoundsFn)(double, double);
        VrDepthBoundsFn vrDepthBounds = nullptr;
        bool vrBoundsAsked = false, vrBoundsOn = false;
        uint64_t vrBoundsUsed = 0, vrBoundsFull = 0;
        void vrBounds(float zMin, float zMax)
        {
#if defined(PS2X_NATIVE_GL_DESKTOP)
            if (!vrBoundsAsked)
            {
                vrBoundsAsked = true;
                const char *off = std::getenv("SOTC_VR_SHADOW_BOUNDS");
                GLint n = 0;
                glGetIntegerv(GL_NUM_EXTENSIONS, &n);
                bool has = false;
                for (GLint i = 0; i < n && !has; ++i)
                    has = std::strcmp(reinterpret_cast<const char *>(glGetStringi(GL_EXTENSIONS, static_cast<GLuint>(i))), "GL_EXT_depth_bounds_test") == 0;
                // (measured at the first colossus, run pf3: no gain - the volumes' ranges take in nearly every pixel - so
                // it is used only when asked for with =1)
                if (has && off && off[0] == '1')
                    vrDepthBounds = reinterpret_cast<VrDepthBoundsFn>(glfwGetProcAddress("glDepthBoundsEXT"));
                std::fprintf(stderr, "[vr] shadow volumes: the depth bounds test is %s\n", vrDepthBounds ? "used" : has ? "there but switched off" : "not offered by this GPU");
            }
            if (!vrDepthBounds)
                return;
            if (zMin <= 0.0f && zMax >= 1.0f)
            {
                ++vrBoundsFull;
                return vrBoundsOff();
            }
            ++vrBoundsUsed;
            glEnable(0x8890); // GL_DEPTH_BOUNDS_TEST_EXT
            vrDepthBounds(std::max(0.0, static_cast<double>(zMin) - 2e-6), std::min(1.0, static_cast<double>(zMax) + 2e-6));
            vrBoundsOn = true;
#else
            (void)zMin, (void)zMax;
#endif
        }
        void vrBoundsOff()
        {
            if (vrBoundsOn)
                glDisable(0x8890), vrBoundsOn = false;
        }
        void vrProfMark(int b)
        {
            VrProf &p = vrProf;
            if (!p.on || p.n >= VrProf::kMax || (p.n > 0 && p.bucket[p.n - 1] == b))
                return;
            p.bucket[p.n] = b, p.drawsAt[p.n] = p.drawn;
            glQueryCounter(p.q[p.n++], GL_TIMESTAMP);
        }
        void vrProfBegin()
        {
            static const bool wanted = std::getenv("SOTC_VR_PROF") != nullptr;
            VrProf &p = vrProf;
            if (!wanted || ++p.tick % 12u != 0u)
                return;
            if (!p.made)
                glGenQueries(VrProf::kMax, p.q), p.made = true;
            if (p.waiting)
            {
                GLuint64 last = 0;
                for (int i = 0; i < p.n; ++i)
                {
                    GLuint64 t = 0;
                    glGetQueryObjectui64v(p.q[i], GL_QUERY_RESULT, &t);
                    if (i > 0)
                        p.ms[p.bucket[i - 1]] += static_cast<double>(t - last) / 1e6, p.draws[p.bucket[i - 1]] += p.drawsAt[i] - p.drawsAt[i - 1];
                    last = t;
                }
                p.waiting = false;
                if (++p.passes % 20u == 0u)
                {
                    std::string line;
                    char text[96];
                    double all = 0;
                    for (int b = 0; b < VrProf::kBuckets; ++b)
                        all += p.ms[b];
                    for (int b = 0; b < VrProf::kBuckets; ++b)
                        if (p.ms[b] / static_cast<double>(p.passes) >= 0.02)
                            std::snprintf(text, sizeof(text), " %d: %.2f ms (%llu draws);", b, p.ms[b] / static_cast<double>(p.passes),
                                          static_cast<unsigned long long>(p.draws[b] / p.passes)),
                                line += text;
                    std::fprintf(stderr, "[vr-prof] a left eye pass, %.2f ms of GPU over %llu passes, by stage:%s (shadow volumes drawn with depth bounds %llu, without %llu)\n",
                                 all / static_cast<double>(p.passes), static_cast<unsigned long long>(p.passes), line.c_str(), static_cast<unsigned long long>(vrBoundsUsed),
                                 static_cast<unsigned long long>(vrBoundsFull));
                }
            }
            p.on = true, p.n = 0, p.drawn = 0;
            vrProfMark(0);
        }
        void vrProfEnd()
        {
            if (!vrProf.on)
                return;
            vrProfMark(63);
            vrProf.on = false, vrProf.waiting = true;
        }
        uint64_t vrHudHash = 0;           // of the frame's flat 2D: the HUD's picture is drawn again only when it changes

        // A flat 2D draw's extent on the screen and its brightest vertex colour. False: not a frame mesh.
        bool vrExtent(const Draw &d, float &x0, float &x1, float &y0, float &y1, int &bright, float &inner) const
        {
            const auto found = meshes.find(d.mesh);
            if (found == meshes.end())
                return false;
            const Mesh &m = found->second;
            if (!m.dynamic || m.indexed || m.count == 0 || static_cast<size_t>(m.first) + m.count > arena.size())
                return false;
            x0 = y0 = 1e9f, x1 = y1 = -1e9f, bright = 0, inner = 1e9f;
            const native_renderer::Vertex *v = arena.data() + m.first;
            for (uint32_t i = 0; i < m.count; ++i)
            {
                x0 = std::min(x0, v[i].x), x1 = std::max(x1, v[i].x), y0 = std::min(y0, v[i].y), y1 = std::max(y1, v[i].y);
                bright = std::max({bright, static_cast<int>(v[i].r), static_cast<int>(v[i].g), static_cast<int>(v[i].b)});
                inner = std::min(inner, std::fabs(v[i].y));
            }
            return true;
        }
        // The cutscene's black bars (one mesh with both, or one each): black, across the whole width, every vertex in
        // the outer half of the height, and an inner edge (a fade over the whole screen has none). Left out when
        // cutscenes are shown in 3D: in the eyes they would be two black strips fixed to the face.
        bool vrBar(const Draw &d) const
        {
            float x0, x1, y0, y1, inner;
            int bright;
            if (!vrExtent(d, x0, x1, y0, y1, bright, inner))
                return false;
            return bright <= 8 && x0 <= -0.98f && x1 >= 0.98f && inner >= 0.5f && inner < 0.98f;
        }
        static uint64_t vrHash(uint64_t h, const void *data, size_t size)
        {
            const uint8_t *b = static_cast<const uint8_t *>(data);
            for (size_t i = 0; i < size; ++i)
                h = (h ^ b[i]) * 1099511628211ull;
            return h;
        }

        // A 2D draw over the whole screen (fades, the pause dim): it stays in the eyes.
        bool vrVeil(const Draw &d) const
        {
            const auto found = meshes.find(d.mesh);
            if (found == meshes.end())
                return false;
            const Mesh &m = found->second;
            if (!m.dynamic || m.indexed || m.count == 0 || static_cast<size_t>(m.first) + m.count > arena.size())
                return false;
            float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
            const native_renderer::Vertex *v = arena.data() + m.first;
            for (uint32_t i = 0; i < m.count; ++i)
                x0 = std::min(x0, v[i].x), x1 = std::max(x1, v[i].x), y0 = std::min(y0, v[i].y), y1 = std::max(y1, v[i].y);
            return x0 <= -0.98f && x1 >= 0.98f && y0 <= -0.98f && y1 >= 0.98f;
        }

        // The eye's and the HUD's draw lists of the frame just handed over (after its uploads were applied).
        // everything: nothing left out but the motion trail (the replay's purity test, SOTC_VR_EYE=identity).
        void vrBuildLists(bool everything)
        {
            vrEyeDraws.clear();
            vrHudDraws.clear();
            vrEyeMoves.clear();
            vrEyeBefore.clear();
            vrBoxes.clear();
            vrHasBox.clear();
            vrWorldDraws = vrVeils = vrDepth2d = vrCopies = vrTrails = vrBars = 0;
            vrHudHash = 1469598103934665603ull;
            const bool dropBars = !everything && !native_vr::settings().cinema && vrCam.bars > 0.0f;
            vrSplitDraws = vrCam.beforeValid ? std::min<uint32_t>(vrCam.split, static_cast<uint32_t>(draws.size())) : 0u;
            for (size_t index = 0; index < draws.size(); ++index)
            {
                const Draw &d = draws[index];
                const bool before = index < vrSplitDraws;
                const bool wide = before ? vrCam.beforeWide : vrCam.wide;
                if (d.state.previousFrame)
                {
                    ++vrTrails;
                    continue; // the motion trail reads the last picture shown: another pose's (off in VR)
                }
                const bool flat2d = d.state.screen && !d.state.screenDepthTest && !d.state.screenCopy;
                if (flat2d && !everything)
                {
                    if (dropBars && vrBar(d))
                    {
                        ++vrBars;
                        continue;
                    }
                    if (!vrVeil(d))
                    {
                        // (what the HUD's picture depends on: the draw, and a frame mesh's own vertices)
                        vrHudHash = vrHash(vrHudHash, &d.mesh, sizeof(d.mesh));
                        vrHudHash = vrHash(vrHudHash, &d.state.texture, sizeof(d.state.texture));
                        vrHudHash = vrHash(vrHudHash, &d.state.order, sizeof(d.state.order));
                        vrHudHash = vrHash(vrHudHash, &d.state.opacity, sizeof(d.state.opacity));
                        vrHudHash = vrHash(vrHudHash, d.state.uvOffset, sizeof(d.state.uvOffset));
                        vrHudHash = vrHash(vrHudHash, d.clip, sizeof(d.clip));
                        const uint8_t bits[3] = {static_cast<uint8_t>(d.state.blend), d.state.clamp, static_cast<uint8_t>(d.state.screenDepthTest)};
                        vrHudHash = vrHash(vrHudHash, bits, sizeof(bits));
                        if (const auto found = meshes.find(d.mesh); found != meshes.end() && found->second.dynamic && !found->second.indexed &&
                                                                    static_cast<size_t>(found->second.first) + found->second.count <= arena.size())
                            vrHudHash = vrHash(vrHudHash, arena.data() + found->second.first, found->second.count * sizeof(native_renderer::Vertex));
                        vrHudDraws.push_back(d);
                        continue;
                    }
                    ++vrVeils;
                }
                vrWorldDraws += d.state.screen ? 0u : 1u;
                vrCopies += d.state.screenCopy ? 1u : 0u;
                vrDepth2d += d.state.screen && d.state.screenDepthTest && !d.state.screenCopy ? 1u : 0u;
                // The game's depth-tested 2D (effects it projects itself) carries clip-space positions (x w, y w, w)
                // of the frame's camera, so it has a place in the world like any other draw. It goes to the eye when
                // the frame was drawn through the head's wide camera, which covers all the eye sees; through the
                // game's narrow camera a full-screen one would end inside the eye's picture, so it stays as it is.
                vrEyeMoves.push_back(!everything && (!d.state.screen || (d.state.screenDepthTest && wide)) ? 1 : 0);
                vrEyeBefore.push_back(before ? 1 : 0);
                vrEyeDraws.push_back(d);
                // The draw's box, if it has one and leaving it out cannot change what the rest of the frame shows
                // (not the shadow volumes' stencil counts, not what goes into the mirror image).
                float box[6] = {};
                bool has = false;
                // (SOTC_VR_SHADOW_BOUNDS=1 alone: a shadow volume's box is kept too, marked 2: never left out, but its
                // range of depth is taken from it)
                static const bool volumeBoxes = std::getenv("SOTC_VR_SHADOW_BOUNDS") && std::getenv("SOTC_VR_SHADOW_BOUNDS")[0] == '1';
                if (!everything && !d.state.screen && (!d.state.shadowVolume || volumeBoxes) && !d.state.reflectionSource)
                    if (const auto found = meshes.find(d.mesh); found != meshes.end())
                    {
                        const Mesh &m = found->second;
                        if (!m.dynamic && !m.skinned && m.vrBox)
                        {
                            std::memcpy(box, m.vrMin, sizeof(m.vrMin));
                            std::memcpy(box + 3, m.vrMax, sizeof(m.vrMax));
                            has = true;
                        }
                        else if (m.dynamic && !m.indexed && m.count > 0 && static_cast<size_t>(m.first) + m.count <= arena.size())
                        {
                            const native_renderer::Vertex *v = arena.data() + m.first;
                            box[0] = box[3] = v[0].x, box[1] = box[4] = v[0].y, box[2] = box[5] = v[0].z;
                            for (uint32_t i = 1; i < m.count; ++i)
                            {
                                box[0] = std::min(box[0], v[i].x), box[1] = std::min(box[1], v[i].y), box[2] = std::min(box[2], v[i].z);
                                box[3] = std::max(box[3], v[i].x), box[4] = std::max(box[4], v[i].y), box[5] = std::max(box[5], v[i].z);
                            }
                            has = std::isfinite(box[0] + box[1] + box[2] + box[3] + box[4] + box[5]);
                        }
                    }
                vrBoxes.insert(vrBoxes.end(), box, box + 6);
                vrHasBox.push_back(has ? (d.state.shadowVolume ? 2 : 1) : 0);
            }
            vrBaseClips.resize(vrEyeDraws.size() * 16u);
            for (size_t i = 0; i < vrEyeDraws.size(); ++i)
                std::memcpy(&vrBaseClips[i * 16u], vrEyeDraws[i].clip, sizeof(float) * 16u);
        }

        // A frame drawn through the head's wide camera, for the flat picture (the desktop window, snapshots): its draws'
        // clips taken back to the game's own camera (clip_game = wideInv x clip_wide). Called after vrBuildLists, which
        // kept the draws' own clips for the eyes.
        // In first person the head's camera is one of its own (vrCam.own): then wideInv takes a point of that camera's
        // space (found as for the eyes, `in`) to the game camera's clip.
        void vrUnwiden(const native_vr::Intrinsics in[2])
        {
            if (!vrCam.wide && !(vrSplitDraws && vrCam.beforeWide))
                return;
            for (size_t index = 0; index < draws.size(); ++index)
            {
                Draw &d = draws[index];
                const bool before = index < vrSplitDraws;
                if (!(before ? vrCam.beforeWide : vrCam.wide) || (d.state.screen && !d.state.screenDepthTest))
                    continue;
                const float *w = before ? vrCam.beforeWideInv : vrCam.wideInv;
                float o[16];
                if (before ? vrCam.beforeOwn : vrCam.own)
                    native_vr::eyeClip(w, in[before ? 1 : 0], d.clip, o);
                else
                    for (int c = 0; c < 4; ++c)
                        for (int r = 0; r < 4; ++r)
                            o[c * 4 + r] = w[r] * d.clip[c * 4] + w[4 + r] * d.clip[c * 4 + 1] + w[8 + r] * d.clip[c * 4 + 2] + w[12 + r] * d.clip[c * 4 + 3];
                std::memcpy(d.clip, o, sizeof(o));
            }
        }

        // SOTC_VR_CULL_CHECK (a test, headset-free): are all of a frame's draws recorded through the wide camera that
        // was handed over with it? While the game's own camera stands still, a draw's clip taken back to the game's
        // camera must not change when only the head (the wide camera) turns. Draws are matched by mesh and by their
        // order among that mesh's draws; things that animate change too, so the share that changes is what counts.
        struct VrCheck
        {
            std::unordered_map<uint64_t, std::vector<std::array<float, 12>>> last, now;
            float lastClip[16] = {}, lastWideInv[16] = {};
            bool lastWide = false, have = false;
            uint64_t frames = 0, compared = 0, changed = 0, headFrames = 0, sameHeadCompared = 0, sameHeadChanged = 0, sameHeadFrames = 0;
            float worst = 0;
        } vrCheck;
        void vrCullCheck()
        {
            VrCheck &k = vrCheck;
            if (vrCam.own || (vrSplitDraws && vrCam.beforeOwn))
                return; // (the test is of the head that only turns: third person)
            k.now.clear();
            for (size_t index = 0; index < draws.size(); ++index)
            {
                const Draw &d = draws[index];
                if (d.state.screen)
                    continue;
                const bool before = index < vrSplitDraws;
                const bool wide = before ? vrCam.beforeWide : vrCam.wide;
                const float *w = before ? vrCam.beforeWideInv : vrCam.wideInv;
                std::array<float, 12> rows{};
                const int idx[3] = {0, 1, 3};
                for (int c = 0; c < 4; ++c)
                    for (int i = 0; i < 3; ++i)
                    {
                        const int r = idx[i];
                        rows[static_cast<size_t>(c * 3 + i)] = wide ? w[r] * d.clip[c * 4] + w[4 + r] * d.clip[c * 4 + 1] + w[8 + r] * d.clip[c * 4 + 2] + w[12 + r] * d.clip[c * 4 + 3]
                                                                         : d.clip[c * 4 + r];
                    }
                k.now[d.mesh].push_back(rows);
            }
            // (still over three camera builds: this frame's two cameras and the last frame's are the same)
            const bool cameraStill = k.have && std::memcmp(k.lastClip, vrCam.clip, sizeof(k.lastClip)) == 0 &&
                                     (!vrSplitDraws || std::memcmp(vrCam.beforeClip, vrCam.clip, sizeof(vrCam.clip)) == 0);
            if (cameraStill && vrCam.wide && k.lastWide)
            {
                const bool headMoved = std::memcmp(k.lastWideInv, vrCam.wideInv, sizeof(k.lastWideInv)) != 0;
                uint64_t compared = 0, changed = 0;
                for (const auto &[mesh, list] : k.now)
                {
                    const auto found = k.last.find(mesh);
                    if (found == k.last.end() || found->second.size() != list.size())
                        continue;
                    for (size_t i = 0; i < list.size(); ++i)
                    {
                        float norm = 1e-6f, diff = 0.0f;
                        for (size_t j = 0; j < 12; ++j)
                            norm = std::max(norm, std::fabs(list[i][j])), diff = std::max(diff, std::fabs(list[i][j] - found->second[i][j]));
                        ++compared;
                        if (diff > 2e-3f * norm)
                            ++changed, k.worst = headMoved ? std::max(k.worst, diff / norm) : k.worst;
                    }
                }
                if (headMoved)
                    k.compared += compared, k.changed += changed, ++k.headFrames;
                else
                    k.sameHeadCompared += compared, k.sameHeadChanged += changed, ++k.sameHeadFrames;
            }
            k.last.swap(k.now);
            std::memcpy(k.lastClip, vrCam.clip, sizeof(k.lastClip));
            std::memcpy(k.lastWideInv, vrCam.wideInv, sizeof(k.lastWideInv));
            k.lastWide = vrCam.wide;
            k.have = true;
            if (++k.frames % 600u == 0u)
            {
                std::fprintf(stderr,
                             "[vr-cull-check] game frame %llu: game camera still and the head turned in %llu frames: %llu draws compared, %llu changed (%.2f%%, "
                             "worst by %.4f of the matrix); camera and head both still in %llu frames: %llu compared, %llu changed (%.2f%%)\n",
                             static_cast<unsigned long long>(vrCam.gameFrame), static_cast<unsigned long long>(k.headFrames),
                             static_cast<unsigned long long>(k.compared), static_cast<unsigned long long>(k.changed),
                             k.compared ? 100.0 * static_cast<double>(k.changed) / static_cast<double>(k.compared) : 0.0, k.worst,
                             static_cast<unsigned long long>(k.sameHeadFrames), static_cast<unsigned long long>(k.sameHeadCompared),
                             static_cast<unsigned long long>(k.sameHeadChanged),
                             k.sameHeadCompared ? 100.0 * static_cast<double>(k.sameHeadChanged) / static_cast<double>(k.sameHeadCompared) : 0.0);
                k.compared = k.changed = k.headFrames = k.sameHeadCompared = k.sameHeadChanged = k.sameHeadFrames = 0;
                k.worst = 0;
            }
        }

        // Every picture-sized target and the history that goes from one frame to the next, as one set: each eye and
        // each HUD picture has its own, swapped in for its pass, so no pass reads another's last frame.
        struct VrSlot
        {
            Target colorPlain, color, background, backgroundSmall, reflection, refraction, refractionHalf, snapshot, shadowMask;
            Target waterRefraction, waterRefractionHalf, previous, prefix[3], hazeSmall[3], shownFrame[2];
            Target glowLayer, glowSmall[4], bloomTex[3], gsBloom[7];
#if defined(PS2X_NATIVE_GL_DESKTOP)
            Target solarMask, solarHistory;
            bool solarHistoryValid = false;
#endif
            bool previousReady = false, bloomHistory = false, gsBloomHistory = false;
            int shownIndex = 0;
            uint32_t width = 0, height = 0;
        };
        VrSlot vrSlots[4]; // 0, 1 the eyes; 2 the HUD over black, 3 over white
        void vrSwap(VrSlot &s)
        {
            std::swap(s.colorPlain, colorPlain), std::swap(s.color, color), std::swap(s.background, background);
            std::swap(s.backgroundSmall, backgroundSmall), std::swap(s.reflection, reflection), std::swap(s.refraction, refraction);
            std::swap(s.refractionHalf, refractionHalf), std::swap(s.snapshot, snapshot), std::swap(s.shadowMask, shadowMask);
            std::swap(s.waterRefraction, waterRefraction), std::swap(s.waterRefractionHalf, waterRefractionHalf);
            std::swap(s.previous, previous);
            for (int i = 0; i < 3; ++i)
                std::swap(s.prefix[i], prefix[i]), std::swap(s.hazeSmall[i], hazeSmall[i]), std::swap(s.bloomTex[i], bloomTex[i]);
            std::swap(s.shownFrame[0], shownFrame[0]), std::swap(s.shownFrame[1], shownFrame[1]);
            std::swap(s.glowLayer, glowLayer);
            for (int i = 0; i < 4; ++i)
                std::swap(s.glowSmall[i], glowSmall[i]);
            for (int i = 0; i < 7; ++i)
                std::swap(s.gsBloom[i], gsBloom[i]);
#if defined(PS2X_NATIVE_GL_DESKTOP)
            std::swap(s.solarMask, solarMask), std::swap(s.solarHistory, solarHistory), std::swap(s.solarHistoryValid, solarHistoryValid);
#endif
            std::swap(s.previousReady, previousReady), std::swap(s.bloomHistory, bloomHistory), std::swap(s.gsBloomHistory, gsBloomHistory);
            std::swap(s.shownIndex, shownIndex), std::swap(s.width, width), std::swap(s.height, height);
            boundFbo = boundProgram = ~0u;
        }

        // Is the box (model space, min then max) wholly outside one side of the view of this clip matrix (columns;
        // the picture is x and y within -w..w, in front of the eye w > 0)? With 3 % to spare on every side.
        static bool vrOutside(const float *m, const float *box)
        {
            int left = 0, right = 0, below = 0, above = 0, behind = 0;
            for (int k = 0; k < 8; ++k)
            {
                const float x = box[(k & 1) ? 3 : 0], y = box[(k & 2) ? 4 : 1], z = box[(k & 4) ? 5 : 2];
                const float cx = m[0] * x + m[4] * y + m[8] * z + m[12];
                const float cy = m[1] * x + m[5] * y + m[9] * z + m[13];
                const float cw = (m[3] * x + m[7] * y + m[11] * z + m[15]) * 1.03f;
                left += cx < -cw, right += cx > cw, below += cy < -cw, above += cy > cw, behind += cw <= 0.0f;
            }
            return left == 8 || right == 8 || below == 8 || above == 8 || behind == 8;
        }

        // One VR pass of the frame held: its slot's targets in, render(), the picture left in colorPlain (returned), out.
        //   kVrEye: the eye's draws with clip = G x the game camera's inverse x the draw's own; no depth of field or
        //           screen blur (PLAN.md section 6) unless `effects`.
        //   kVrHud: the flat 2D alone over black, or over white (the HUD's alpha comes from the two); no effects.
        //   G, in: [0] for the draws made with the frame's camera, [1] for those made before it was built (vrEyeBefore).
        GLuint vrRender(int slot, int mode, const float G[2][16], const native_vr::Intrinsics in[2], uint32_t w, uint32_t h, bool white = false,
                        bool effects = false)
        {
            vrSwap(vrSlots[slot]);
            vr.on = true;
            vr.mode = mode;
            vrFar = mode == kVrEye && !effects ? native_vr::settings().farDetail : 0.0f; // (the purity test keeps the port's)
            vrEyePass = mode == kVrEye;
            const native_renderer::Fog savedFog = fog;
            const native_renderer::Bloom savedBloom = bloom;
            const native_renderer::GlowComposite savedGlow = glow;
            const native_renderer::DepthOfField savedDof = dof;
            std::vector<native_renderer::ScreenBlur> savedBlurs;
            bool blursOut = false;
#if defined(PS2X_NATIVE_GL_DESKTOP)
            const bool savedSolar = solarFlare.enabled;
            if (!effects)
                solarFlare.enabled = false; // placed by the game camera's screen position
#endif
            std::vector<Draw> &list = mode == kVrHud ? vrHudDraws : vrEyeDraws;
            std::vector<Draw> *pass = &list; // what render() draws
            if (mode == kVrHud)
            {
                fog.enabled = fog.vertexFog = false;
                fog.clearColour[0] = fog.clearColour[1] = fog.clearColour[2] = white ? 1.0f : 0.0f;
                bloom.enabled = glow.enabled = dof.enabled = false;
                savedBlurs.swap(blurs);
                blursOut = true;
            }
            else
            {
                if (!effects)
                {
                    dof.enabled = false;
                    savedBlurs.swap(blurs);
                    blursOut = true;
                }
                const bool cull = !effects && native_vr::settings().eyeCull && !vrNoCull;
                vrPassDraws.clear();
                vrPassCulled = 0;
                for (size_t i = 0; i < list.size(); ++i)
                {
                    if (vrEyeMoves[i] || !list[i].state.screen)
                        native_vr::eyeClip(G[vrEyeBefore[i]], in[vrEyeBefore[i]], &vrBaseClips[i * 16u], list[i].clip);
                    if (list[i].state.shadowVolume)
                    {
                        // (its range of depth in this eye: depth = 1 - 0.1 / w, as the picture's depth is written)
                        float lo = 0.0f, hi = 1.0f;
                        if (vrHasBox[i])
                        {
                            const float *m = list[i].clip, *box = &vrBoxes[i * 6u];
                            lo = 1.0f, hi = 0.0f;
                            for (int c = 0; c < 8; ++c)
                            {
                                const float x = box[(c & 1) ? 3 : 0], y = box[(c & 2) ? 4 : 1], z = box[(c & 4) ? 5 : 2];
                                const float cw = m[3] * x + m[7] * y + m[11] * z + m[15];
                                const float depth = cw <= 0.1f ? 0.0f : 1.0f - 0.1f / cw;
                                lo = std::min(lo, depth), hi = std::max(hi, depth);
                            }
                        }
                        list[i].vrZ[0] = lo, list[i].vrZ[1] = hi;
                    }
                    if (cull && vrHasBox[i] == 1 && vrOutside(list[i].clip, &vrBoxes[i * 6u]))
                    {
                        ++vrPassCulled;
                        continue;
                    }
                    if (cull)
                        vrPassDraws.push_back(list[i]);
                }
                vrPassDrawn = static_cast<uint32_t>(cull ? vrPassDraws.size() : list.size());
                if (cull)
                    pass = &vrPassDraws;
            }
            draws.swap(*pass);
            if (mode == kVrEye && slot == 0)
                vrProfBegin();
            render(w, h, false);
            vrProfEnd();
            draws.swap(*pass);
            const GLuint picture = colorPlain.texture;
            fog = savedFog, bloom = savedBloom, glow = savedGlow, dof = savedDof;
            if (blursOut)
                blurs.swap(savedBlurs);
#if defined(PS2X_NATIVE_GL_DESKTOP)
            solarFlare.enabled = savedSolar;
#endif
            vr.on = false;
            vrFar = 0.0f;
            vrEyePass = false;
            vrSwap(vrSlots[slot]);
            return picture;
        }
