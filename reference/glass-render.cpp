// Extracts from the source game's src/render/renderer.cpp: drawing the cockpit and its glass. For reading.

void Renderer::setGlassMarks(const Vec4* mark, const Vec4* normal, const Vec4* info, int count) {
    count = count < 0 ? 0 : (count > kMaxGlassMarks ? kMaxGlassMarks : count);
    if (count != glassMarkCount_) markDataDirty_ = markGridDirty_ = true;
    glassMarkCount_ = count;
    glassData_.resize(static_cast<std::size_t>(count) * 3);
    auto same = [](const Vec4& p, const Vec4& q) { return p.x == q.x && p.y == q.y && p.z == q.z && p.w == q.w; };
    for (int i = 0; i < count; ++i) {
        Vec4* d = &glassData_[static_cast<std::size_t>(i) * 3];
        if (!same(d[0], mark[i])) markDataDirty_ = markGridDirty_ = true;
        if (!same(d[1], normal[i]) || !same(d[2], info[i])) markDataDirty_ = true;
        if (d[2].x != info[i].x) markGridDirty_ = true;   // (its kind sets how far it reaches)
        d[0] = mark[i];
        d[1] = normal[i];
        d[2] = info[i];
    }
}

void Renderer::uploadGlassMarks() {
    constexpr int kCellRow = 512, kListRow = 1024, kPerCell = 96, kMostCells = 48;
    if (markTex_[0] == 0) {
        glGenTextures(3, markTex_);
        for (GLuint t : markTex_) {
            glBindTexture(GL_TEXTURE_2D, t);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
        markDataDirty_ = markGridDirty_ = true;
    }
    if (glassMarkCount_ == 0) return;
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    if (markDataDirty_) {
        glBindTexture(GL_TEXTURE_2D, markTex_[0]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, 3, glassMarkCount_, 0, GL_RGBA, GL_FLOAT, glassData_.data());
        markDataDirty_ = false;
    }
    if (markGridDirty_) {
        markGridDirty_ = false;
        // How far from its point a mark draws anything (cockpit.frag): a web reaches four sizes (drawn out along the blow), the rest
        // less than two.
        auto reachOf = [&](int i) {
            const float size = glassData_[static_cast<std::size_t>(i) * 3].w;
            const int kind = static_cast<int>(glassData_[static_cast<std::size_t>(i) * 3 + 2].x + 0.5f);
            const float f = kind == 1 || kind == 3 ? 4.0f : 1.8f;
            return std::sqrt(f * f * size * size + 0.0004f);
        };
        float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
        for (int i = 0; i < glassMarkCount_; ++i) {
            const Vec4& m = glassData_[static_cast<std::size_t>(i) * 3];
            const float p[3] = {m.x, m.y, m.z}, R = reachOf(i);
            for (int k = 0; k < 3; ++k) {
                lo[k] = std::min(lo[k], p[k] - R);
                hi[k] = std::max(hi[k], p[k] + R);
            }
        }
        const float widest = std::max({hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]});
        markCell_ = std::max(0.12f, widest / static_cast<float>(kMostCells));
        markOrigin_ = {lo[0], lo[1], lo[2]};
        for (int k = 0; k < 3; ++k)
            markDims_[k] = std::clamp(static_cast<int>(std::ceil((hi[k] - lo[k]) / markCell_)), 1, kMostCells);
        const int cells = markDims_[0] * markDims_[1] * markDims_[2];
        // Each cell's list, the newest marks first to be kept when a cell is full; the shader reads them oldest first.
        static std::vector<int> count, list;
        count.assign(static_cast<std::size_t>(cells), 0);
        list.resize(static_cast<std::size_t>(cells) * kPerCell);
        for (int i = glassMarkCount_ - 1; i >= 0; --i) {
            const Vec4& m = glassData_[static_cast<std::size_t>(i) * 3];
            const float p[3] = {m.x, m.y, m.z}, R = reachOf(i);
            int from[3], to[3];
            for (int k = 0; k < 3; ++k) {
                from[k] = std::clamp(static_cast<int>((p[k] - R - lo[k]) / markCell_), 0, markDims_[k] - 1);
                to[k] = std::clamp(static_cast<int>((p[k] + R - lo[k]) / markCell_), 0, markDims_[k] - 1);
            }
            for (int z = from[2]; z <= to[2]; ++z)
                for (int y = from[1]; y <= to[1]; ++y)
                    for (int x = from[0]; x <= to[0]; ++x) {
                        const int at[3] = {x, y, z};
                        float d2 = 0.0f;
                        for (int k = 0; k < 3; ++k) {
                            const float a = lo[k] + static_cast<float>(at[k]) * markCell_;
                            const float d = std::max({a - p[k], p[k] - a - markCell_, 0.0f});
                            d2 += d * d;
                        }
                        if (d2 > R * R) continue;
                        const int c = x + markDims_[0] * (y + markDims_[1] * z);
                        int& n = count[static_cast<std::size_t>(c)];
                        if (n < kPerCell) list[static_cast<std::size_t>(c) * kPerCell + static_cast<std::size_t>(n++)] = i;
                    }
        }
        static std::vector<float> cellData, listData;
        const int cellRows = (cells + kCellRow - 1) / kCellRow;
        cellData.assign(static_cast<std::size_t>(cellRows) * kCellRow * 2, 0.0f);
        listData.clear();
        for (int c = 0; c < cells; ++c) {
            const int n = count[static_cast<std::size_t>(c)];
            cellData[static_cast<std::size_t>(c) * 2] = static_cast<float>(listData.size());
            cellData[static_cast<std::size_t>(c) * 2 + 1] = static_cast<float>(n);
            for (int k = n - 1; k >= 0; --k)
                listData.push_back(static_cast<float>(list[static_cast<std::size_t>(c) * kPerCell + static_cast<std::size_t>(k)]));
        }
        const int listRows = std::max(1, static_cast<int>((listData.size() + kListRow - 1) / kListRow));
        listData.resize(static_cast<std::size_t>(listRows) * kListRow, 0.0f);
        glBindTexture(GL_TEXTURE_2D, markTex_[1]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RG32F, kCellRow, cellRows, 0, GL_RG, GL_FLOAT, cellData.data());
        glBindTexture(GL_TEXTURE_2D, markTex_[2]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R32F, kListRow, listRows, 0, GL_RED, GL_FLOAT, listData.data());
    }
    glBindTexture(GL_TEXTURE_2D, 0);
}

bool Renderer::ensureCabinTargets() {
    if (cabinCubeFbo_ && cabinShadowFbo_) return true;
    // The cabin as the glass sees it: half floats, mipmapped so a rougher
    // patch of glass can take a blurrier reflection.
    glGenTextures(1, &cabinCube_);
    glBindTexture(GL_TEXTURE_CUBE_MAP, cabinCube_);
    for (int i = 0; i < 6; ++i) {
        glTexImage2D(static_cast<GLenum>(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i), 0, GL_RGBA16F,
                     kCabinCubeSize, kCabinCubeSize, 0, GL_RGBA, GL_HALF_FLOAT, nullptr);
    }
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
    glGenRenderbuffers(1, &cabinCubeDepth_);
    glBindRenderbuffer(GL_RENDERBUFFER, cabinCubeDepth_);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, kCabinCubeSize, kCabinCubeSize);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    glGenFramebuffers(1, &cabinCubeFbo_);
    glBindFramebuffer(GL_FRAMEBUFFER, cabinCubeFbo_);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, cabinCubeDepth_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X,
                           cabinCube_, 0);
    bool cubeOk = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;

    // The cabin from the sun: depth only, compared in the sampler.
    glGenTextures(1, &cabinShadow_);
    glBindTexture(GL_TEXTURE_2D, cabinShadow_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, kCabinShadowSize, kCabinShadowSize, 0,
                 GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    glBindTexture(GL_TEXTURE_2D, 0);
    glGenFramebuffers(1, &cabinShadowFbo_);
    glBindFramebuffer(GL_FRAMEBUFFER, cabinShadowFbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, cabinShadow_, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    bool shadowOk = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (!cubeOk || !shadowOk) {
        logMessage("renderer: the cabin's light targets are incomplete");
        return false;
    }
    return true;
}

void Renderer::renderCabinShadow(const Cockpit& cockpit, Vec3 sunLocal) {
    cabinShadowValid_ = false;
    if (!cabinShadowFbo_) return;
    Vec3 L = normalize(sunLocal);
    if (sky_.sunDirection.y + sky_.horizonDip < -0.06f) return;
    const Vec3 centre{0.0f, -0.3f, 1.2f};
    const float reach = 4.6f;
    Vec3 up = std::fabs(L.y) > 0.9f ? Vec3{1.0f, 0.0f, 0.0f} : Vec3{0.0f, 1.0f, 0.0f};
    Mat4 view = mat4LookAt(centre + L * 12.0f, centre, up);
    cabinShadowMatrix_ = mat4Ortho(-reach, reach, -reach, reach, 0.5f, 24.0f) * view;

    glBindFramebuffer(GL_FRAMEBUFFER, cabinShadowFbo_);
    glViewport(0, 0, kCabinShadowSize, kCabinShadowSize);
    glClear(GL_DEPTH_BUFFER_BIT);
    glDisable(GL_CULL_FACE);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.5f, 3.0f);
    cockpitProgram_.set("uViewProj", cabinShadowMatrix_);
    cockpitProgram_.set("uModel", mat4Identity());
    cockpitProgram_.set("uDepthOnly", 1.0f);
    cockpit.shell().draw();
    ++stats_.drawCalls;
    cockpitProgram_.set("uDepthOnly", 0.0f);
    glDisable(GL_POLYGON_OFFSET_FILL);
    cabinShadowValid_ = true;
}

void Renderer::renderCabinCube(const Cockpit& cockpit, const Mat4& model, int faces) {
    if (!cabinCubeFbo_) return;
    if (!cabinCubeValid_) faces = 6;
    // The face directions and their ups, by the cubemap convention.
    static const Vec3 kForward[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    static const Vec3 kUp[6] = {{0, -1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}, {0, -1, 0}, {0, -1, 0}};
    Vec3 ax{model.m[0], model.m[1], model.m[2]};
    Vec3 ay{model.m[4], model.m[5], model.m[6]};
    Vec3 az{model.m[8], model.m[9], model.m[10]};
    auto toWorld = [&](Vec3 v) { return normalize(ax * v.x + ay * v.y + az * v.z); };
    Mat4 proj = mat4Perspective(1.5707963f, 1.0f, 0.02f, 30.0f);

    glActiveTexture(GL_TEXTURE12);
    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindFramebuffer(GL_FRAMEBUFFER, cabinCubeFbo_);
    glViewport(0, 0, kCabinCubeSize, kCabinCubeSize);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    // Alpha: how far the cabin is from the eye along each direction (0
    // where there is none - out through the glass), which is what the
    // glass marches its reflected rays against.
    cockpitProgram_.set("uCubeDistance", 1.0f);
    cockpitProgram_.set("uModel", model);
    for (int k = 0; k < faces; ++k) {
        int face = cabinCubeFace_;
        cabinCubeFace_ = (cabinCubeFace_ + 1) % 6;
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                               static_cast<GLenum>(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face), cabinCube_, 0);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        Mat4 view = mat4LookAt(Vec3{0.0f, 0.0f, 0.0f}, toWorld(kForward[face]), toWorld(kUp[face]));
        cockpitProgram_.set("uViewProj", proj * view);
        cockpit.shell().draw();
        ++stats_.drawCalls;
    }
    cockpitProgram_.set("uCubeDistance", 0.0f);
    glBindTexture(GL_TEXTURE_CUBE_MAP, cabinCube_);
    glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
    cabinCubeValid_ = true;
}

void Renderer::smoothEdges(const ViewSetup& setup) {
    if (!edgeProgram_.valid()) {
        static const char* const kVertex =
            "out vec2 vUv;\n"
            "void main() {\n"
            "    vec2 pos = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2) * 2.0 - 1.0;\n"
            "    vUv = pos * 0.5 + 0.5;\n"
            "    gl_Position = vec4(pos, 0.0, 1.0);\n"
            "}\n";
        static const char* const kFragment =
            "uniform sampler2D uPicture;\nuniform vec2 uTexel;\nuniform float uSheet;\nuniform float uLinear;\nin vec2 vUv;\nout vec4 outColour;\n"
            "vec3 out3(vec3 c) { return uLinear > 0.5 ? mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), c)) : c; }\n"
            "float luma(vec4 c) { return dot(c.rgb, vec3(0.299, 0.587, 0.114)) + uSheet * c.a * 0.5; }\n"   // (a sheet's dark frame has an edge in its cover alone)
            "void main() {\n"
            "    vec4 mid = texture(uPicture, vUv);\n"
            "    float m = luma(mid);\n"
            "    float nw = luma(texture(uPicture, vUv + uTexel * vec2(-0.5, 0.5)));\n"
            "    float ne = luma(texture(uPicture, vUv + uTexel * vec2(0.5, 0.5)));\n"
            "    float sw = luma(texture(uPicture, vUv + uTexel * vec2(-0.5, -0.5)));\n"
            "    float se = luma(texture(uPicture, vUv + uTexel * vec2(0.5, -0.5)));\n"
            "    float lo = min(m, min(min(nw, ne), min(sw, se)));\n"
            "    float hi = max(m, max(max(nw, ne), max(sw, se)));\n"
            "    if (hi - lo < max(0.03, hi * 0.11)) { outColour = vec4(out3(mid.rgb), mix(1.0, mid.a, uSheet)); return; }\n"
            "    vec2 dir = vec2((sw + se) - (nw + ne), (nw + sw) - (ne + se));\n"
            "    float shrink = max((nw + ne + sw + se) * 0.03125, 0.0078125);\n"
            "    dir = clamp(dir / (min(abs(dir.x), abs(dir.y)) + shrink), vec2(-8.0), vec2(8.0)) * uTexel;\n"
            "    vec4 a = 0.5 * (texture(uPicture, vUv - dir / 6.0) + texture(uPicture, vUv + dir / 6.0));\n"
            "    vec4 b = a * 0.5 + 0.25 * (texture(uPicture, vUv - dir * 0.5) + texture(uPicture, vUv + dir * 0.5));\n"
            "    float lb = luma(b);\n"
            "    vec4 o = lb < lo || lb > hi ? a : b;\n    outColour = vec4(out3(o.rgb), mix(1.0, o.a, uSheet));\n"
            "}\n";
        if (!edgeProgram_.build("edges", kVertex, kFragment)) return;
        glGenVertexArrays(1, &edgeVao_);
    }
    gfx::bindDefaultFramebuffer(setup.outputFramebuffer, setup.viewportX, setup.viewportY, setup.viewportWidth, setup.viewportHeight);
    edgeProgram_.use();
    edgeProgram_.set("uPicture", 0);
    edgeProgram_.set("uSheet", sheetPass_ ? 1.0f : 0.0f);
    edgeProgram_.set("uLinear", sheetLinear_ ? 1.0f : 0.0f);
    edgeProgram_.set("uTexel", 1.0f / static_cast<float>(edgeTarget_.width()), 1.0f / static_cast<float>(edgeTarget_.height()));
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, edgeTarget_.texture());
    glBindVertexArray(edgeVao_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glBindTexture(GL_TEXTURE_2D, 0);
}

void Renderer::drawSheetOver(unsigned int sheet, const ViewSetup& setup, int width, int height) {
    if (!edgeProgram_.valid() || !edgeTarget_.valid()) return;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, sheet);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, edgeTarget_.fbo());
    glBlitFramebuffer(0, 0, edgeTarget_.width(), edgeTarget_.height(), 0, 0, edgeTarget_.width(), edgeTarget_.height(), GL_COLOR_BUFFER_BIT, GL_NEAREST);
    // Blended in linear light, as the headset does it: in a buffer that decodes and encodes round the blending.
    if (!mixTarget_.valid() || mixTarget_.width() != width || mixTarget_.height() != height) mixTarget_.create(width, height, GL_SRGB8_ALPHA8, false);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, setup.outputFramebuffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, mixTarget_.fbo());
    glBlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_FRAMEBUFFER_SRGB);
    ViewSetup into = setup;
    into.outputFramebuffer = mixTarget_.fbo();
    sheetPass_ = sheetLinear_ = true;
    smoothEdges(into);
    sheetPass_ = sheetLinear_ = false;
    glDisable(GL_FRAMEBUFFER_SRGB);
    glDisable(GL_BLEND);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, mixTarget_.fbo());
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, setup.outputFramebuffer);
    glBlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, setup.outputFramebuffer);
    glEnable(GL_DEPTH_TEST);
}

void Renderer::drawViewInner(const ViewSetup& given, const world::City& city, const Cockpit& cockpit,
                        const Hud& hud, bool drawCockpit, bool drawHud) {
    if (!ready_) return;
    // Temporal smoothing: the scene's projection moved by a fraction of a pixel (Halton 2, 3, eight places round).
    ViewSetup setup = given;
    if (setup.temporal) {
        auto halton = [](int i, int base) {
            float f = 1.0f, r = 0.0f;
            for (; i > 0; i /= base) {
                f /= static_cast<float>(base);
                r += f * static_cast<float>(i % base);
            }
            return r;
        };
        const int k = temporalFrame_++ % 8 + 1;
        Mat4 jitter = mat4Identity();
        jitter.m[12] = (halton(k, 2) - 0.5f) * 2.0f / (static_cast<float>(setup.viewportWidth) * renderScale_);
        jitter.m[13] = (halton(k, 3) - 0.5f) * 2.0f / (static_cast<float>(setup.viewportHeight) * renderScale_);
        setup.projection = jitter * given.projection;
    }
    // The 3D scene at the render scale (dynamic resolution); the composite
    // stretches it to the window, and the HUD over it is always full size.
    ensureTargets(std::max(1, static_cast<int>(static_cast<float>(setup.viewportWidth) * renderScale_ + 0.5f)),
                  std::max(1, static_cast<int>(static_cast<float>(setup.viewportHeight) * renderScale_ + 0.5f)));

    sceneTarget_.bind();
    // Cleared to the air, not to black. Anything that leaves a hole in the
    // world - a facade clipped by the near plane when the vehicle is right
    // up against it, a mass that failed to draw - then reads as a patch of
    // haze instead of as a black square punched through the city. Flying
    // close enough to a building to clip its wall is exactly when that
    // used to show, and a black hole there is far more noticeable than a
    // slightly wrong colour.
    Vec3 air = sky_.fogColour + sky_.smokeColour * 0.6f;
    glClearColor(air.x, air.y, air.z, 1.0f);
    // The clear only touches what the masks allow: a pass that ended with depth writes off (the front, the HUD) left last
    // frame's depth standing, and this frame's masses then lost to it wherever they had not moved - the shuttle's hull came out
    // as the bare clear colour in the cinematics, which draw straight after the front.
    glDepthMask(GL_TRUE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    gpuPass(0);
    ink_ = noirLevel() > 0.0f;
    if (ink_) {
        inkLayer(true);
        const float none[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        glClearBufferfv(GL_COLOR, 1, none);
        inkLayer(false);
    }
    // A headset eye whose buildings were drawn for both eyes at once: its layer of them, over the clear (drawMassesStereo).
    if (setup.stereoLayer >= 0) copyStereoLayer(setup.stereoLayer);

    if (setup.stereoLayer >= 0 && stereoWorld_) {
        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
        inkLayer(false);
        bindAdTextures();
    } else {
        drawWorld(setup, city);
    }
    if (depthWanted_) {
        depthWanted_ = false;
        depthW_ = sceneTarget_.width();
        depthH_ = sceneTarget_.height();
        depthCapture_.assign(static_cast<std::size_t>(depthW_) * static_cast<std::size_t>(depthH_), 1.0f);
        glPixelStorei(GL_PACK_ALIGNMENT, 4);
        glReadPixels(0, 0, depthW_, depthH_, GL_DEPTH_COMPONENT, GL_FLOAT, depthCapture_.data());
        depthReady_ = true;
    }
    // On a stage the alpha holds the puddles' mark for their reflections (mass.frag, composite.frag): the light added after the
    // solid world - beams, sprites, smoke - must not write over it.
    if (lampSpec_ > 0.0f) glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);

    // Each of these writes its ink (and only shaders that do are drawn here).
    inkLayer(true);
    drawCoolant(setup, city);
    drawEmbers(setup, city);
    drawLightSprites(setup);
    inkLayer(false);
    drawLasers(setup, setup.projection, false);
    gpuPass(4);
    drawOwnCabin(setup, cockpit);
    drawRain(setup, drawCockpit);
    drawSmoke(setup, city);
    gpuPass(5);
    // The trail is taken from the world and the weather only: the cockpit
    // does not move relative to the camera, so smearing it would do
    // nothing but soften the instruments.
    applyGhosting(setup);
    drawSunRays(setup);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    gpuPass(6);
   

    // ---- the cockpit, in its own depth range ----------------------------
    // The world's near plane is four metres out so that its depth buffer
    // has usable precision at the far end; the cockpit is inches away, so
    // it gets a pass of its own with the depth buffer cleared first.
    // From the seat with the cockpit itself not drawn (switched off): the
    // world within the world's four-metre near plane drawn again all the
    // same, in the cockpit's depth range - the road or the deck under the
    // vehicle was cut away, and the eye saw down through the hole.
    // The redraw of the world within reach paints over what was drawn before it - and the fire and the smoke are drawn before it. With fire
    // or smoke close to the eye it is left out: a flame in front of a wall is worth more than the wall's last few centimetres.
    bool nearWorldNow = nearWorld_ || (nearFound_ && (drawCockpit || given.splitHead));
    nearWorldDrawn_ = false;
    if (nearWorldNow) {
        for (const world::SmokePuff& p : visible_.smoke) {
            if (p.fire < 0.5f || p.fire > 1.5f || p.radius < 0.2f) continue;   // (flames only: the smoke and the steam of the city are everywhere, and for a spark the wall is not given up)
            const Vec3 d = p.position - setup.eye;
            const float reach = kNearReach + 0.6f + p.radius;
            if (dot(d, d) < reach * reach) {
                nearWorldNow = false;
                break;
            }
        }
        // And the fire system's own flames (they are not puffs): the nearest fire, asked of the fire system itself - the light slots it was read
        // from first are filled by the wall's furnaces before any fire, and with all eight taken a fire beside the eye was not seen.
        if (nearWorldNow) {
            Vec4 nearest[1];
            if (city.fires().lights(setup.eye, nearest, 1) > 0) {
                const Vec3 d = Vec3{nearest[0].x, nearest[0].y, nearest[0].z} - setup.eye;
                if (dot(d, d) < 8.0f * 8.0f) nearWorldNow = false;
            }
        }
    }
    static const bool nearOff = std::getenv("MC_NEAR_OFF") != nullptr;   // (development: none of it, to see what the plane cuts)
    if (nearOff) nearWorldNow = false;
    nearWorldDrawn_ = nearWorldNow;
    const bool split = drawCockpit && given.cabinSheet != 0 && cabinSheetFits();
    split_ = split;
    if (setup.temporal) {
        if (!temporalDepth_.valid() || temporalDepth_.width() != sceneTarget_.width() || temporalDepth_.height() != sceneTarget_.height()) {
            temporalDepth_.create(sceneTarget_.width(), sceneTarget_.height(), GL_RGBA8, true);
        }
        glBindFramebuffer(GL_READ_FRAMEBUFFER, sceneTarget_.fbo());
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, temporalDepth_.fbo());
        glBlitFramebuffer(0, 0, sceneTarget_.width(), sceneTarget_.height(), 0, 0, sceneTarget_.width(), sceneTarget_.height(), GL_DEPTH_BUFFER_BIT, GL_NEAREST);
        sceneTarget_.bind();
    }
    if (nearWorldNow && !drawCockpit) {
        glClear(GL_DEPTH_BUFFER_BIT);
        ViewSetup reach = setup;
        reach.stereoLayer = -1;   // (the buildings drawn again here, in this eye: not taken from the two-eye pass)
        reach.projection.m[10] = (kNearReach + kCockpitNear) / (kCockpitNear - kNearReach);
        reach.projection.m[14] = (2.0f * kNearReach * kCockpitNear) / (kCockpitNear - kNearReach);
        nearReach_ = !std::getenv("MC_NEAR_ALL");   // (development: the whole world again, to compare)
        drawWorld(reach, city, false);
        nearReach_ = false;
    }
    if (drawCockpit) {
        glClear(GL_DEPTH_BUFFER_BIT);
        // The same projection, re-ranged. Keeping the first two columns
        // untouched preserves a headset's off-axis frustum exactly.
        Mat4 nearProj = setup.projection;
        nearProj.m[10] = (kCockpitFar + kCockpitNear) / (kCockpitNear - kCockpitFar);
        nearProj.m[14] = (2.0f * kCockpitFar * kCockpitNear) / (kCockpitNear - kCockpitFar);

        // The world within reach of the cockpit, again, in the cockpit's own
        // depth range (LandingPadViewFix1.docx 6). The world's near plane is
        // four metres out, so on a pad or a roof the deck, the parapet and
        // the roof under the vehicle - all within four metres of the eye -
        // were cut away, and through the glass nose, which runs to the keel,
        // the eye saw past them: the vehicle looked sunk into the pad from
        // inside while from outside it stood on it. Only when something is
        // that close: it draws the visible world a second time.
        if (nearWorldNow) {
            ViewSetup reach = setup;
            reach.stereoLayer = -1;   // (as above: the buildings are what this redraw is for)
            // Only as far as the plane that cut it away: all beyond is in the picture already (and shading it again was most of what this cost).
            reach.projection.m[10] = (kNearReach + kCockpitNear) / (kCockpitNear - kNearReach);
            reach.projection.m[14] = (2.0f * kNearReach * kCockpitNear) / (kCockpitNear - kNearReach);
            nearReach_ = !std::getenv("MC_NEAR_ALL");   // (development: the whole world again, to compare)
            drawWorld(reach, city, false);
            nearReach_ = false;
            glDepthMask(GL_TRUE);
            glClear(GL_DEPTH_BUFFER_BIT);   // (the cabin is nearer than any of it, and in a depth range of its own)
        }

        // On a sheet of its own (a headset): the world as it now stands is kept for its own picture, and the cockpit is drawn over nothing, the
        // alpha what is let through of the world.
        if (split) {
            glBindFramebuffer(GL_READ_FRAMEBUFFER, sceneTarget_.fbo());
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, backdropTarget_.fbo());
            glBlitFramebuffer(0, 0, sceneTarget_.width(), sceneTarget_.height(), 0, 0, backdropTarget_.width(), backdropTarget_.height(), GL_COLOR_BUFFER_BIT, GL_NEAREST);
            sceneTarget_.bind();
            const float nothing[4] = {0.0f, 0.0f, 0.0f, 1.0f};
            glClearBufferfv(GL_COLOR, 0, nothing);
        }

        // Drawn about the eye, not about the world's origin. The vehicle is
        // kilometres from the origin, and a float there has a millimetre
        // or so of precision - which, half a metre from the eye, is a pixel
        // or two of jitter that changes every frame as the vehicle moves:
        // the flicker on every small bright thing in the cockpit.
        ViewSetup nearView = setup;
        nearView.projection = nearProj;
        nearView.view.m[12] = nearView.view.m[13] = nearView.view.m[14] = 0.0f;
        Mat4 model = setup.vehicleAboutEye();

        cockpitProgram_.use();
        setCommonUniforms(cockpitProgram_);
        cockpitProgram_.set("uCameraPos", Vec3{0.0f, 0.0f, 0.0f});
        cockpitProgram_.set("uEyeWorld", setup.eye);
        setViewUniforms(cockpitProgram_, nearView);
        cockpitProgram_.set("uModel", model);
        cockpitProgram_.set("uRainOnGlass", cockpit.rainOnGlass());
        GLint nm = cockpitProgram_.location("uNormalMatrix");
        auto setNormals = [&](const Mat4& m) {
            if (nm < 0) return;
            Vec3 cx = normalize(Vec3{m.m[0], m.m[1], m.m[2]});
            Vec3 cy = normalize(Vec3{m.m[4], m.m[5], m.m[6]});
            Vec3 cz = normalize(Vec3{m.m[8], m.m[9], m.m[10]});
            const float n[9] = {cx.x, cx.y, cx.z, cy.x, cy.y, cy.z, cz.x, cz.y, cz.z};
            glUniformMatrix3fv(nm, 1, GL_FALSE, n);
        };
        setNormals(model);

        // The glass works in the vehicle's frame: where the eye is in it,
        // where the sun is, how hard the air is running over it, and what
        // has hit it.
        {
            const Mat4& v = setup.vehicle;
            Vec3 ax{v.m[0], v.m[1], v.m[2]}, ay{v.m[4], v.m[5], v.m[6]}, az{v.m[8], v.m[9], v.m[10]};
            Vec3 rel = setup.eyeOff();
            cockpitProgram_.set("uEyeLocal", Vec3{dot(rel, ax), dot(rel, ay), dot(rel, az)});
            cockpitProgram_.set("uCubeCentre", setup.cabinFixed ? setup.cabinCentre : Vec3{dot(rel, ax), dot(rel, ay), dot(rel, az)});
            Vec3 sun = sky_.sunDirection;
            cockpitProgram_.set("uSunLocal", Vec3{dot(sun, ax), dot(sun, ay), dot(sun, az)});
            Vec3 moon = sky_.moonDirection;
            cockpitProgram_.set("uMoonLocal", Vec3{dot(moon, ax), dot(moon, ay), dot(moon, az)});
            cockpitProgram_.set("uGlassFlow", glassFlow_);
            cockpitProgram_.set("uGlassMarkCount", glassMarkCount_);
            glActiveTexture(GL_TEXTURE1);
            uploadGlassMarks();
            const int units[3] = {1, 2, 5};
            for (int i = 0; i < 3; ++i) {
                glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + units[i]));
                glBindTexture(GL_TEXTURE_2D, markTex_[i]);
            }
            glActiveTexture(GL_TEXTURE0);
            cockpitProgram_.set("uMarkData", 1);
            cockpitProgram_.set("uMarkCells", 2);
            cockpitProgram_.set("uMarkIndex", 5);
            cockpitProgram_.set("uMarkOrigin", markOrigin_);
            cockpitProgram_.set("uMarkCell", markCell_);
            cockpitProgram_.set("uMarkDims", Vec3{static_cast<float>(markDims_[0]), static_cast<float>(markDims_[1]),
                                                  static_cast<float>(markDims_[2])});
        }

        // The cabin from the sun first: the shell's own shadows need it.
        bool cabinTargets = ensureCabinTargets();
        {
            const Mat4& v = setup.vehicle;
            Vec3 ax{v.m[0], v.m[1], v.m[2]}, ay{v.m[4], v.m[5], v.m[6]}, az{v.m[8], v.m[9], v.m[10]};
            Vec3 sun = sky_.sunDirection;
            if (cabinTargets) renderCabinShadow(cockpit, Vec3{dot(sun, ax), dot(sun, ay), dot(sun, az)});
            sceneTarget_.bind();
            setViewUniforms(cockpitProgram_, nearView);
            cockpitProgram_.set("uModel", model);
        }
        glActiveTexture(GL_TEXTURE13);
        glBindTexture(GL_TEXTURE_2D, cabinShadowValid_ ? cabinShadow_ : 0);
        glActiveTexture(GL_TEXTURE0);
        cockpitProgram_.set("uCabinShadowMatrix", cabinShadowMatrix_);
        cockpitProgram_.set("uCabinLightOn", cabinShadowValid_ ? 1.0f : 0.0f);
        // And where the screens are, which light the cabin round them as
        // well as showing in the glass.
        {
            Vec3 sc[3], su[3], sv[3];
            int n = 0;
            for (const CockpitControl& c : cockpit.controls()) {
                if (c.screen < 0 || c.screen > 2 || n >= 3) continue;
                sc[c.screen] = c.centre;
                su[c.screen] = c.halfU;
                sv[c.screen] = c.halfV;
                ++n;
            }
            cockpitProgram_.set("uScreenCount", n == 3 && displaysValid_ ? 3 : 0);
            for (int i = 0; i < 3; ++i) {
                char name[32];
                std::snprintf(name, sizeof name, "uScreenC[%d]", i);
                cockpitProgram_.set(name, sc[i]);
                std::snprintf(name, sizeof name, "uScreenU[%d]", i);
                cockpitProgram_.set(name, su[i]);
                std::snprintf(name, sizeof name, "uScreenV[%d]", i);
                cockpitProgram_.set(name, sv[i]);
            }
        }

        // The screens: what is on them, and the camera picture.
        bool feedShown = feedActive_ && feedValid_;
        glActiveTexture(GL_TEXTURE6);
        glBindTexture(GL_TEXTURE_2D, displaysValid_ ? displayTarget_.texture() : 0);
        glActiveTexture(GL_TEXTURE7);
        glBindTexture(GL_TEXTURE_2D, feedShown ? feedTarget_.texture() : 0);
        glActiveTexture(GL_TEXTURE0);
        cockpitProgram_.set("uDisplays", 6);
        cockpitProgram_.set("uCameraFeed", 7);
        cockpitProgram_.set("uFeedThermal", feedThermal_ ? 1.0f : 0.0f);
        cockpitProgram_.set("uDisplayState",
                            Vec2{displaysValid_ ? 1.0f : 0.0f, feedShown ? 1.0f : 0.0f});

        glDisable(GL_CULL_FACE);
        cockpitProgram_.set("uGlassPass", 0.0f);
        cockpitProgram_.set("uOutside", 0.0f);
        cockpitProgram_.set("uHoverCentre", hoverCentre_);
        cockpitProgram_.set("uHoverU", hoverU_);
        cockpitProgram_.set("uHoverV", hoverV_);
        cockpitProgram_.set("uHoverGlow", hoverGlow_);
        cockpit.shell().draw();
        ++stats_.drawCalls;
        // The cabin as its glass sees it, two faces a frame, while the
        // screens' pictures are still bound.
        if (cabinTargets && (setup.cabinCapture || !cabinCubeValid_)) {
            Mat4 probe = model;   // (about the probe's centre: the eye's, or the seat's)
            if (setup.cabinFixed) {
                const Mat4& v = setup.vehicle;
                const Vec3 c = setup.cabinCentre;
                probe.m[12] = -(v.m[0] * c.x + v.m[4] * c.y + v.m[8] * c.z);
                probe.m[13] = -(v.m[1] * c.x + v.m[5] * c.y + v.m[9] * c.z);
                probe.m[14] = -(v.m[2] * c.x + v.m[6] * c.y + v.m[10] * c.z);
            }
            renderCabinCube(cockpit, probe, 2);
            sceneTarget_.bind();
            setViewUniforms(cockpitProgram_, nearView);
            cockpitProgram_.set("uModel", model);
        }
        glActiveTexture(GL_TEXTURE6);
        glBindTexture(GL_TEXTURE_2D, 0);
        glActiveTexture(GL_TEXTURE7);
        glBindTexture(GL_TEXTURE_2D, 0);
        glActiveTexture(GL_TEXTURE0);

        // A controller's beam belongs among the things it passes, so it is
        // drawn with them and can go behind a yoke.
        cockpitProgram_.set("uHoverGlow", 0.0f);
        for (int i = 0; i < pointerCount_; ++i) {
            if (!pointers_[i].beam) continue;
            Mat4 placed = model * pointers_[i].local;
            cockpitProgram_.set("uModel", placed);
            setNormals(placed);
            cockpit.beam().draw();
            ++stats_.drawCalls;
        }
        cockpitProgram_.set("uModel", model);
        setNormals(model);

        // What is behind the glass, copied, when there is anything on the
        // glass to bend it: cracks, shards and raindrops.
        bool backdrop = backdropTarget_.valid() &&
                        (glassMarkCount_ > 0 || cockpit.rainOnGlass() > 0.01f ||
                         (canopyRain_ && canopyRain_->active()));
        if (backdrop) {
            if (!split) {   // (on its own sheet: kept already, without the cabin)
            glBindFramebuffer(GL_READ_FRAMEBUFFER, sceneTarget_.fbo());
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, backdropTarget_.fbo());
            glBlitFramebuffer(0, 0, sceneTarget_.width(), sceneTarget_.height(), 0, 0,
                              backdropTarget_.width(), backdropTarget_.height(),
                              GL_COLOR_BUFFER_BIT, GL_NEAREST);
            sceneTarget_.bind();
            }
            glActiveTexture(GL_TEXTURE8);
            glBindTexture(GL_TEXTURE_2D, backdropTarget_.texture());
            glActiveTexture(GL_TEXTURE0);
        }
        cockpitProgram_.set("uBackdrop", 8);
        cockpitProgram_.set("uBackdropOn", backdrop ? 1.0f : 0.0f);
        cockpitProgram_.set("uViewSize", Vec2{static_cast<float>(sceneTarget_.width()),
                                              static_cast<float>(sceneTarget_.height())});

        // The canopy last, and without writing depth so what is behind it
        // stays visible through it. Blended with two outputs: what the
        // glass itself sends to the eye (its reflections and the light its
        // wear scatters), added, and what it lets through of the view behind
        // it, colour by colour - the tint of the acrylic.
        glEnable(GL_BLEND);
        glBlendFuncSeparate(GL_ONE, GL_SRC1_COLOR, split ? GL_ZERO : GL_ONE, GL_SRC1_ALPHA);
        cockpitProgram_.set("uSheet", split ? 1.0f : 0.0f);
        glActiveTexture(GL_TEXTURE12);
        glBindTexture(GL_TEXTURE_CUBE_MAP, cabinCubeValid_ ? cabinCube_ : 0);
        glActiveTexture(GL_TEXTURE0);
        cockpitProgram_.set("uCabinCubeOn", cabinCubeValid_ ? 1.0f : 0.0f);
        // How much of the sun the world leaves in view, for the glow of the
        // dirt round it.
        glActiveTexture(GL_TEXTURE14);
        glBindTexture(GL_TEXTURE_2D, sunVisTarget_.valid() ? sunVisTarget_.texture() : 0);
        glActiveTexture(GL_TEXTURE0);
        cockpitProgram_.set("uSunVisible", 14);
        glDepthMask(GL_FALSE);
        cockpitProgram_.set("uGlassPass", 1.0f);
        // The water on it.
        bool water = canopyRain_ && canopyRain_->active();
        if (water) {
            uploadCanopyRain();
            for (int i = 0; i < 3; ++i) {
                glActiveTexture(static_cast<GLenum>(GL_TEXTURE9 + i));
                glBindTexture(GL_TEXTURE_2D, dropTex_[i]);
            }
            glActiveTexture(GL_TEXTURE0);
        }
        cockpitProgram_.set("uDropData", 9);
        cockpitProgram_.set("uDropCells", 10);
        cockpitProgram_.set("uDropIndex", 11);
        cockpitProgram_.set("uDropCount", water ? canopyRain_->elementCount() : 0);
        cockpitProgram_.set("uGlassMicro", water ? canopyRain_->micro() : 0.0f);
        cockpitProgram_.set("uGlassFilm", water ? canopyRain_->film() : 0.0f);
        // The soot on it: uploaded when it has changed, no more than every
        // sixth frame while it is building.
        bool sooty = canopyRain_ && canopyRain_->sooty();
        if (sooty) {
            if (sootTex_ == 0) {
                glGenTextures(1, &sootTex_);
                glBindTexture(GL_TEXTURE_2D, sootTex_);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            }
            glActiveTexture(GL_TEXTURE4);
            glBindTexture(GL_TEXTURE_2D, sootTex_);
            if (sootWait_ > 0) --sootWait_;
            if (canopyRain_->sootRevision() != sootRevision_ && sootWait_ <= 0) {
                glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_R16F, CanopyRain::kSootYaw, CanopyRain::kSootPitch, 0, GL_RED, GL_FLOAT,
                             canopyRain_->sootMap().data());
                sootRevision_ = canopyRain_->sootRevision();
                sootWait_ = 5;
            }
            glActiveTexture(GL_TEXTURE0);
        }
        cockpitProgram_.set("uSootMap", 4);
        cockpitProgram_.set("uSootOn", sooty ? 1.0f : 0.0f);
        cockpit.canopy().draw();
        ++stats_.drawCalls;
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glActiveTexture(GL_TEXTURE12);
        glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
        glActiveTexture(GL_TEXTURE13);
        glBindTexture(GL_TEXTURE_2D, 0);
        glActiveTexture(GL_TEXTURE0);
        glActiveTexture(GL_TEXTURE14);
        glBindTexture(GL_TEXTURE_2D, 0);
        glActiveTexture(GL_TEXTURE0);
        // The cockpit's frames in front of the sun, for the flare.
        measureSunVisibility(true);
        cockpitProgram_.use();
        for (int i = 0; i < 3; ++i) {
            glActiveTexture(static_cast<GLenum>(GL_TEXTURE9 + i));
            glBindTexture(GL_TEXTURE_2D, 0);
        }
        glActiveTexture(GL_TEXTURE8);
        glBindTexture(GL_TEXTURE_2D, 0);
        glActiveTexture(GL_TEXTURE0);

        // Hostile lasers striking the vehicle: their last metres, hidden by what of the cabin stands before them.
        drawLasers(setup, nearView.projection, true);
        cockpitProgram_.use();

        // The arrow over everything: a cursor that a bezel or the glare
        // shield can hide is a cursor that is lost. It still tests against
        // itself, so it stays solid.
        bool arrows = false;
        for (int i = 0; i < pointerCount_; ++i) arrows = arrows || !pointers_[i].beam;
        if (arrows) {
            glClear(GL_DEPTH_BUFFER_BIT);
            cockpitProgram_.set("uGlassPass", 0.0f);
            for (int i = 0; i < pointerCount_; ++i) {
                if (pointers_[i].beam) continue;
                Mat4 placed = model * pointers_[i].local;
                cockpitProgram_.set("uModel", placed);
                setNormals(placed);
                (pointers_[i].dot ? cockpit.dotMesh() : cockpit.arrow()).draw();
                ++stats_.drawCalls;
            }
        }
        glEnable(GL_CULL_FACE);
    }

   
    gpuPass(7);
    composeFrom_ = split ? backdropTarget_.texture() : 0;
    runBloom();
    gpuPass(8);
    composite(setup);
    if (split) {   // and the cockpit's own picture, onto its sheet - bound afterwards, so the panels drawn below go on it too
        composeFrom_ = 0;
        sheetPass_ = true;
        ViewSetup cabin = setup;
        cabin.outputFramebuffer = given.cabinSheet;
        cabin.antialias = true;
        runBloom();
        composite(cabin);
        sheetPass_ = false;
    }
    composeFrom_ = 0;
    if (given.temporal) resolveTemporal(given);
    else temporalValid_ = false;
    gpuPass(9);

    // ---- the HUD, after the tone curve ----------------------------------
    // Drawn into the output rather than the scene buffer, so it stays
    // legible whatever the exposure is doing (spec 101).
   
    if (drawHud && hud.valid() && hud.quadCount() > 0) drawHudQuads(given, cockpit, hud, drawCockpit, Vec2{0.0f, 0.0f});
    gpuPass(10);
    gpuSpan(2, false);
}

