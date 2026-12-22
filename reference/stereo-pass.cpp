// Extracts from the source game's src/render/renderer.cpp: both eyes in one pass. For reading.

void Renderer::setViewUniforms(const gfx::Program& p, const ViewSetup& setup) const {
    if (stereoEyes_[0]) {
        // The two-eye pass: each eye's own, with the depth range of the setup asked for.
        static const char* const kViewProj[2] = {"uViewProjMV[0]", "uViewProjMV[1]"};
        static const char* const kViewProjRel[2] = {"uViewProjRelMV[0]", "uViewProjRelMV[1]"};
        static const char* const kViewEye[2] = {"uViewEyeMV[0]", "uViewEyeMV[1]"};
        static const char* const kViewHead[2] = {"uViewHeadMV[0]", "uViewHeadMV[1]"};
        for (int i = 0; i < 2; ++i) {
            const ViewSetup& s = *stereoEyes_[i];
            const float* m = s.view.m;
            const Vec3 eye{-(m[0] * m[12] + m[1] * m[13] + m[2] * m[14]), -(m[4] * m[12] + m[5] * m[13] + m[6] * m[14]), -(m[8] * m[12] + m[9] * m[13] + m[10] * m[14])};
            Mat4 rotation = s.view;
            rotation.m[12] = rotation.m[13] = rotation.m[14] = 0.0f;
            Mat4 projection = s.projection;
            projection.m[10] = setup.projection.m[10];
            projection.m[14] = setup.projection.m[14];
            p.set(kViewProj[i], projection * s.view);
            p.set(kViewProjRel[i], projection * rotation);
            const Vec3 from = s.splitHead ? s.anchor() : eye;
            p.set(kViewEye[i], inCity_ ? from - cityOff_ : from);
            p.set(kViewHead[i], s.splitHead ? s.eyeOff() : Vec3{0.0f, 0.0f, 0.0f});
        }
        return;
    }
    Mat4 viewProj = setup.projection * setup.view;
    p.set("uViewProj", viewProj);
    // And camera-relative (common.glsl mcClip): the view without its
    // translation, and the eye that translation stood for - eye = -R^T t for
    // a view p -> Rp + t. Positions are then made small before any matrix
    // touches them, so nothing ten kilometres long is cancelled in single
    // precision.
    const float* m = setup.view.m;
    const Vec3 eye{-(m[0] * m[12] + m[1] * m[13] + m[2] * m[14]), -(m[4] * m[12] + m[5] * m[13] + m[6] * m[14]),
                   -(m[8] * m[12] + m[9] * m[13] + m[10] * m[14])};
    Mat4 rotation = setup.view;
    rotation.m[12] = rotation.m[13] = rotation.m[14] = 0.0f;
    p.set("uViewProjRel", setup.projection * rotation);
    const Vec3 from = setup.splitHead ? setup.anchor() : eye;
    p.set("uViewEye", inCity_ ? from - cityOff_ : from);
    p.set("uViewHead", setup.splitHead ? setup.eyeOff() : Vec3{0.0f, 0.0f, 0.0f});
}

bool Renderer::drawMassesStereo(const ViewSetup& left, const ViewSetup& right, const world::City& city) {
    if (!ready_ || !massStereoProgram_.valid() || left.viewportWidth != right.viewportWidth || left.viewportHeight != right.viewportHeight) return false;
    const int w = std::max(1, static_cast<int>(static_cast<float>(left.viewportWidth) * renderScale_ + 0.5f));
    const int h = std::max(1, static_cast<int>(static_cast<float>(left.viewportHeight) * renderScale_ + 0.5f));
    ensureTargets(w, h);
    if (stereoFbo_ == 0 || stereoW_ != w || stereoH_ != h) {
        if (stereoFbo_) {
            glDeleteFramebuffers(1, &stereoFbo_);
            const GLuint tex[3] = {stereoColour_, stereoInk_, stereoDepth_};
            glDeleteTextures(3, tex);
        }
        auto layers = [&](GLuint& t, GLenum internal, GLenum format, GLenum type) {
            glGenTextures(1, &t);
            glBindTexture(GL_TEXTURE_2D_ARRAY, t);
            glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, static_cast<GLint>(internal), w, h, 2, 0, format, type, nullptr);
            glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        };
        // (the formats the scene target has - gfx::RenderTarget - so a layer copies into it as it is)
        layers(stereoColour_, GL_RGBA16F, GL_RGBA, GL_FLOAT);
        layers(stereoInk_, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE);
        layers(stereoDepth_, GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT);
        glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
        glGenFramebuffers(1, &stereoFbo_);
        glBindFramebuffer(GL_FRAMEBUFFER, stereoFbo_);
        gl::mc_glFramebufferTextureMultiviewOVR(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, stereoColour_, 0, 0, 2);
        gl::mc_glFramebufferTextureMultiviewOVR(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, stereoInk_, 0, 0, 2);
        gl::mc_glFramebufferTextureMultiviewOVR(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, stereoDepth_, 0, 0, 2);
        const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        stereoW_ = w;
        stereoH_ = h;
        if (status != GL_FRAMEBUFFER_COMPLETE) {
            logMessage("renderer: the two-eye target %dx%d is incomplete (0x%04X) - each eye draws its own buildings", w, h, static_cast<unsigned>(status));
            massStereoProgram_.destroy();
            return false;
        }
        logMessage("renderer: the buildings are drawn once for both eyes (%dx%d a layer)", w, h);
    }
    static const bool sync = std::getenv("MC_GPU_SYNC") != nullptr;
    static double syncSum = 0.0;
    static int syncN = 0;
    std::chrono::steady_clock::time_point t0;
    if (sync) {
        glFinish();
        t0 = std::chrono::steady_clock::now();
    }
    glBindFramebuffer(GL_FRAMEBUFFER, stereoFbo_);
    glViewport(0, 0, w, h);
    // Cleared as the scene is (drawViewInner): to the air.
    const Vec3 air = sky_.fogColour + sky_.smokeColour * 0.6f;
    glDepthMask(GL_TRUE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    const GLenum both[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    glDrawBuffers(2, both);
    const float airC[4] = {air.x, air.y, air.z, 1.0f}, none[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    glClearBufferfv(GL_COLOR, 0, airC);
    glClearBufferfv(GL_COLOR, 1, none);
    glClear(GL_DEPTH_BUFFER_BIT);
    // The ink only while NOIR is on (as inkLayer does for one eye).
    stereoInkDrawn_ = noirLevel() > 0.0f;
    glDrawBuffers(stereoInkDrawn_ ? 2 : 1, both);
    glEnable(GL_DEPTH_TEST);
    bindAdTextures();
    stereoEyes_[0] = &left;
    stereoEyes_[1] = &right;
    // The whole world, where it is the city's own: far out over the open land (its sky and far land first, the worms) each eye draws as before.
    static const bool massesOnly = std::getenv("MC_STEREO_MASSES_ONLY") != nullptr;   // (development: to compare)
    stereoWorld_ = !massesOnly && !outlandOn_ && surfaceStereoProgram_.valid() && skyStereoProgram_.valid();
    auto swapPrograms = [this]() {
        std::swap(massProgram_, massStereoProgram_);
        if (massStereoLeanProgram_.valid()) std::swap(massLeanProgram_, massStereoLeanProgram_);
        std::swap(surfaceProgram_, surfaceStereoProgram_);
        std::swap(skyProgram_, skyStereoProgram_);
    };
    if (stereoWorld_) {
        swapPrograms();
        ViewSetup whole = left;
        whole.stereoLayer = -1;
        drawWorld(whole, city);
        swapPrograms();
    } else {
        const gfx::Program& lean = massStereoLeanProgram_.valid() ? massStereoLeanProgram_ : massStereoProgram_;
        const InCity inCity(*this);
        if (&lean != &massStereoProgram_) prepareMassProgram(lean, left);
        prepareMassProgram(massStereoProgram_, left);
        drawMassList(massStereoProgram_, lean, left.projection.m[5]);
    }
    stereoEyes_[0] = stereoEyes_[1] = nullptr;
    glBindVertexArray(0);
    glDrawBuffers(1, both);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (sync) {
        glFinish();
        syncSum += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        if (++syncN == 300) {
            logMessage("vr: the buildings for both eyes in one pass: %.1f ms a frame", syncSum / syncN);
            syncSum = 0.0;
            syncN = 0;
        }
    }
    return true;
}

void Renderer::copyStereoLayer(int layer) {
    const GLsizei w = std::min(stereoW_, sceneTarget_.width()), h = std::min(stereoH_, sceneTarget_.height());
    gl::mc_glCopyImageSubData(stereoColour_, GL_TEXTURE_2D_ARRAY, 0, 0, 0, layer, sceneTarget_.texture(), GL_TEXTURE_2D, 0, 0, 0, 0, w, h, 1);
    gl::mc_glCopyImageSubData(stereoDepth_, GL_TEXTURE_2D_ARRAY, 0, 0, 0, layer, sceneTarget_.depthTexture(), GL_TEXTURE_2D, 0, 0, 0, 0, w, h, 1);
    if (stereoInkDrawn_ && sceneTarget_.layerTexture() != 0)
        gl::mc_glCopyImageSubData(stereoInk_, GL_TEXTURE_2D_ARRAY, 0, 0, 0, layer, sceneTarget_.layerTexture(), GL_TEXTURE_2D, 0, 0, 0, 0, w, h, 1);
}

void Renderer::gatherNear() {
    // (the lists of the frame have been searched by the jobs that sorted them: uploadInstances)
    nearCmds_.clear();
    nearRuns_.clear();
    nearFound_ = false;
    if (away_) return;
    const Vec3 eye = cameraPos_;
    constexpr float kReach = 9.0f;
    auto close = [eye](const world::MassInstance& m) { return nearMass(m, eye, kReach); };
    auto skip = [this](int shape) { return (shape == gfx::kShapeHullGlass && ownVehicle_) || shape == gfx::kShapeLightSprite; };
    auto take = [&](const world::MassInstance& m, int shape) {
        if (skip(shape) || !close(m)) return;
        const int kind = residentKindOf(m, shape);
        if (kind == 0 || kind == 3) nearSolid_[shape].push_back(m);
        else if (kind == 1) nearSheet_[shape].push_back(m);
    };
    for (const world::ResidentRef& r : visible_.resident) {
        if (r.dist > 450.0f) continue;   // (half the chunk's diagonal, and what stands over its edge)
        if (r.set->fromSet) continue;   // (below)
        if (r.set->fromList && r.set->fromSlots && !r.set->fromList->empty()) {
            const world::MassInstance& first = r.set->fromList->front();   // (a parked vehicle: all of it about its first piece)
            const float dx = first.pos[0] - eye.x, dy = first.pos[1] - eye.y, dz = first.pos[2] - eye.z;
            if (dx * dx + dy * dy + dz * dz > 60.0f * 60.0f) continue;
            const std::size_t n = std::min(r.set->fromList->size(), r.set->fromSlots->size());
            for (std::size_t k = 0; k < n; ++k) take((*r.set->fromList)[k], (*r.set->fromSlots)[k] & 4095);
        }
    }
    // The chunks' own hundreds of thousands: what of them lies within thirty metres is picked out once in a while - the eye twenty metres on, or other
    // chunks about it - and only that is looked through every frame.
    static thread_local std::vector<std::uintptr_t> about;
    about.clear();
    for (const world::ResidentRef& r : visible_.resident) {
        if (r.dist > 450.0f || !r.set->fromSet) continue;
        about.push_back(reinterpret_cast<std::uintptr_t>(r.set));
        about.push_back(r.set->parts.empty() ? 0u : (static_cast<std::uintptr_t>(r.set->parts.size()) << 40) ^ r.set->parts.front().first);
    }
    const Vec3 on = eye - nearPoolAt_;
    if (about != nearPoolOf_ || dot(on, on) > 20.0f * 20.0f) {
        nearPoolOf_ = about;
        nearPoolAt_ = eye;
        nearPool_.clear();
        for (const world::ResidentRef& r : visible_.resident) {
            if (r.dist > 450.0f || !r.set->fromSet) continue;
            for (int tier = 0; tier < world::kTierCount; ++tier)
                for (int shape = 0; shape < gfx::kShapeCount; ++shape)
                    for (const world::MassInstance& m : r.set->fromSet->bucket[tier][shape])
                        if (nearMass(m, eye, kReach + 21.0f)) nearPool_.emplace_back(shape, m);
        }
    }
    for (const auto& p : nearPool_) take(p.second, p.first);
    static thread_local std::vector<world::MassInstance> all;
    all.clear();
    for (int pass = 0; pass < 2; ++pass) {
        for (int shape = 0; shape < gfx::kShapeCount; ++shape) {
            const auto& list = pass == 0 ? nearSolid_[shape] : nearSheet_[shape];
            const gfx::Mesh& mesh = residentMesh(pass, shape);
            if (list.empty() || !mesh.valid()) continue;
            nearRuns_.push_back({shape, pass == 1});
            nearCmds_.push_back({static_cast<std::uint32_t>(mesh.indexCount()), static_cast<std::uint32_t>(list.size()), 0u, 0u, static_cast<std::uint32_t>(all.size())});
            all.insert(all.end(), list.begin(), list.end());
        }
    }
    nearFound_ = !all.empty();
    static const bool log = std::getenv("MC_NEAR_LOG") != nullptr;   // (development)
    static int frames = 0;
    if (log && ++frames % 100 == 0) logMessage("near: %zu masses within reach of the eye, %zu shapes, %zu pieces of ground", all.size(), nearRuns_.size(), visible_.nearSurfaces.size());
    if (!nearFound_) return;
    if (!nearBuffer_) glGenBuffers(1, &nearBuffer_);
    if (!nearIndirect_) glGenBuffers(1, &nearIndirect_);
    glBindBuffer(GL_ARRAY_BUFFER, nearBuffer_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(all.size() * sizeof(world::MassInstance)), all.data(), GL_STREAM_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, nearIndirect_);
    glBufferData(GL_DRAW_INDIRECT_BUFFER, static_cast<GLsizeiptr>(nearCmds_.size() * sizeof(ResidentCommand)), nearCmds_.data(), GL_STREAM_DRAW);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
}

