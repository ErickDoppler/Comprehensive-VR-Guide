// Extracts from the source game's src/app/app.cpp: a headset frame. For reading.

bool vrHead(const App& app, Basis& basis, Vec3& position, float& fovY, float& aspect) {
    if (!app.vrActive || !vr::shouldRender()) return false;
    const vr::View* first = vr::view(0);
    if (!first) return false;
    Vec3 local{0.0f, 0.0f, 0.0f};
    float tanX = 0.0f, tanY = 0.0f;
    int n = 0;
    for (int i = 0; i < vr::viewCount(); ++i) {
        const vr::View* v = vr::view(i);
        if (!v) continue;
        local = local + v->position;
        tanX = std::max({tanX, std::abs(v->tanLeft), std::abs(v->tanRight)});
        tanY = std::max({tanY, std::abs(v->tanUp), std::abs(v->tanDown)});
        ++n;
    }
    local = local * (1.0f / static_cast<float>(std::max(n, 1)));
    const Mat4 m = app.camera.vehicleToWorld() * seatTurn(app);
    auto turned = [&](Vec3 d) { return Vec3{m.m[0] * d.x + m.m[4] * d.y + m.m[8] * d.z, m.m[1] * d.x + m.m[5] * d.y + m.m[9] * d.z, m.m[2] * d.x + m.m[6] * d.y + m.m[10] * d.z}; };
    basis.x = turned(first->basis.x);
    basis.y = turned(first->basis.y);
    basis.z = turned(first->basis.z);
    position = turned(local) + Vec3{m.m[12], m.m[13], m.m[14]};
    tanX = std::max(tanX, 0.2f);
    tanY = std::max(tanY, 0.2f);
    fovY = 2.0f * std::atan(tanY);
    aspect = tanX / tanY;
    return true;
}

void renderVR(App& app) {
    if (!vr::shouldRender()) return;
    Mat4 vehicle = app.camera.vehicleToWorld();
    float comfort = unitOf(app.settings.vr_vignette) * saturate(app.camera.speed() / 120.0f);
    // In a headset the viewer is in the seat: the rig's other hooks would
    // move the world around their head instead of moving them, which is
    // the fastest way to make someone ill.
    bool cockpit = app.settings.cockpit != 0;

    // The comms terminal and what a passenger says: flat on a monitor, here on a panel before the seat.
    bool overlay = false;
    if (app.panel == render::kPanelComms) {
        terminalplay::fillView(app);
        app.menuHud.buildTerminal(app.term.view, kVrOverlayAspect, static_cast<float>(SDL_GetTicks()) * 0.001f);
        overlay = true;
    } else if (app.panel == render::kPanelNone && !app.menu.isOpen()) {
        overlay = stashplay::buildSubtitleOverlay(app, kVrOverlayAspect);
    }

    // The eyes' setups first: the buildings are drawn for both at once where the driver can (Renderer::drawMassesStereo), then each eye.
    constexpr int kEyes = 2;
    render::ViewSetup setups[kEyes];
    Mat4 eyeLocals[kEyes];
    for (int i = 0; i < std::min(vr::viewCount(), kEyes); ++i) {
        const vr::View* v = vr::view(i);
        if (!v) continue;
        render::ViewSetup setup;
        // The eye pose is in the play space; the vehicle carries the play
        // space through the world, so the two compose.
        Mat4 eyeLocal = mat4Identity();
        eyeLocal.m[0] = v->basis.x.x; eyeLocal.m[1] = v->basis.x.y; eyeLocal.m[2] = v->basis.x.z;
        eyeLocal.m[4] = v->basis.y.x; eyeLocal.m[5] = v->basis.y.y; eyeLocal.m[6] = v->basis.y.z;
        eyeLocal.m[8] = v->basis.z.x; eyeLocal.m[9] = v->basis.z.y; eyeLocal.m[10] = v->basis.z.z;
        eyeLocal.m[12] = v->position.x;
        eyeLocal.m[13] = v->position.y;
        eyeLocal.m[14] = v->position.z;
        // Look mode turns the seat under the head: WASD on top of the
        // headset's own turn.
        Mat4 eyeToWorld = vehicle * seatTurn(app) * eyeLocal;

        Basis worldBasis;
        worldBasis.x = {eyeToWorld.m[0], eyeToWorld.m[1], eyeToWorld.m[2]};
        worldBasis.y = {eyeToWorld.m[4], eyeToWorld.m[5], eyeToWorld.m[6]};
        worldBasis.z = {eyeToWorld.m[8], eyeToWorld.m[9], eyeToWorld.m[10]};
        Vec3 eyePos{eyeToWorld.m[12], eyeToWorld.m[13], eyeToWorld.m[14]};

        setup.view = mat4View(worldBasis, eyePos);
        setup.cameraBasis = worldBasis;
        setup.projection = mat4Frustum(v->tanLeft, v->tanRight, v->tanDown, v->tanUp,
                                       app.renderer.nearPlane(),
                                       render::Renderer::kFarPlane);
        setup.eye = eyePos;
        setup.vehicle = vehicle;
        {
            Mat4 turnOnly = vehicle;
            turnOnly.m[12] = turnOnly.m[13] = turnOnly.m[14] = 0.0f;
            const Mat4 e = turnOnly * seatTurn(app) * eyeLocal;
            setup.eyeKnown = true;
            setup.eyeFromVehicle = {e.m[12], e.m[13], e.m[14]};
            setup.splitHead = true;
        }
        setup.outputFramebuffer = v->framebuffer;
        setup.viewportX = 0;
        setup.viewportY = 0;
        setup.viewportWidth = v->renderWidth;
        setup.viewportHeight = v->renderHeight;
        // An off-axis eye's optical centre is not the middle of its image.
        setup.vignetteCentre = {0.5f - (v->tanRight + v->tanLeft) /
                                           (v->tanRight - v->tanLeft) * 0.5f,
                                0.5f};
        setup.comfortVignette = comfort;
        // A headset shows far fewer pixels per degree than a monitor, so
        // the readouts are drawn larger there to stay legible.
        setup.hudScale = kVrHudScale;
        setup.hudForward = kVrHudForward;
        setup.antialias = true;
        setup.cabinFixed = true;
        setup.cabinCentre = {0.0f, app.camera.seatHeight(), 0.0f};
        setup.cabinCapture = i == 0;
        // Ghosting needs a history buffer per view, and a trailing image
        // is uncomfortable in a headset: it is a flat-screen effect.
        setup.allowGhosting = false;
        setups[i] = setup;
        eyeLocals[i] = eyeLocal;
    }
    const bool stereo = vr::viewCount() == kEyes && vr::view(0) && vr::view(1) && app.renderer.drawMassesStereo(setups[0], setups[1], app.city());
    for (int i = 0; i < std::min(vr::viewCount(), kEyes); ++i) {
        const vr::View* v = vr::view(i);
        if (!v) continue;
        render::ViewSetup& setup = setups[i];
        if (stereo) setup.stereoLayer = i;
        const Mat4& eyeLocal = eyeLocals[i];
        // The flight HUD goes on a sheet the headset itself keeps in place (vr::sheet): inside the eye's picture it is warped with the city
        // behind it whenever the frame rate is below the headset's, and jerks. With a panel open it stays in the picture, under the panel.
        const bool wantHud = hudShown(app);
        Vec2 half{0.0f, 0.0f};
        unsigned int sheet = 0;
        int sheetW = 0, sheetH = 0;
        if (wantHud && !overlay && app.panel == render::kPanelNone && !app.menu.isOpen() && app.hud.quadCount() > 0) {
            // As large as the HUD has been, in steps, so that the images are seldom made anew; a little finer than the eye's own pixels.
            static Vec2 most{0.6f, 0.4f};
            const Vec2 need = app.hud.halfExtent();
            while (most.x < need.x + 0.01f && most.x < 1.6f) most.x += 0.1f;
            while (most.y < need.y + 0.01f && most.y < 1.2f) most.y += 0.1f;
            half = most;
            sheetW = std::min(4096, static_cast<int>(half.x * 2.0f * setup.hudScale * 1200.0f));
            sheetH = std::min(4096, static_cast<int>(half.y * 2.0f * setup.hudScale * 1200.0f));
            sheet = vr::sheet(vr::kSheetHud, i, sheetW, sheetH);
        }
        // And the cockpit, for the same reason: it is within a metre, and the headset moves the picture on as if it were far away. A sheet across the
        // whole of the eye's view at about the dashboard's distance; an open panel is drawn on it as well.
        if (cockpit && app.renderer.cabinSheetFits()) setup.cabinSheet = vr::sheet(vr::kSheetCabin, i, v->renderWidth, v->renderHeight);
        app.renderer.drawView(setup, app.city(), app.cockpit, app.hud, cockpit, wantHud && !sheet);
        if (setup.cabinSheet) {
            constexpr float kAway = 0.9f;
            const Basis& b = v->basis;
            vr::sheetAt(vr::kSheetCabin, i, b, v->position + b.x * (kAway * 0.5f * (v->tanRight + v->tanLeft)) + b.y * (kAway * 0.5f * (v->tanUp + v->tanDown)) - b.z * kAway,
                        kAway * (v->tanRight - v->tanLeft), kAway * (v->tanUp - v->tanDown));
        }
        if (sheet) {
            app.renderer.drawHudLayer(sheet, sheetW, sheetH, half, setup, app.cockpit, app.hud, cockpit);
            // Its place about the eye, into the eye's own frame, then into the seat's.
            const Mat4 p = render::Renderer::hudAboutEye(setup, app.cockpit);
            const Basis& c = setup.cameraBasis;
            auto seat = [&](int col) {
                const Vec3 w{p.m[col * 4], p.m[col * 4 + 1], p.m[col * 4 + 2]};
                return v->basis.x * dot(w, c.x) + v->basis.y * dot(w, c.y) + v->basis.z * dot(w, c.z);
            };
            Basis at;
            at.x = normalize(seat(0));
            at.y = normalize(seat(1));
            at.z = normalize(seat(2));
            vr::sheetAt(vr::kSheetHud, i, at, seat(3) + v->position, half.x * 2.0f * setup.hudScale, half.y * 2.0f * setup.hudScale);
        }
        if (overlay) {
            const Mat4 head = seatTurn(app) * eyeLocal;   // (the eye in the vehicle's frame)
            Basis b;
            b.x = {head.m[0], head.m[1], head.m[2]};
            b.y = {head.m[4], head.m[5], head.m[6]};
            b.z = {head.m[8], head.m[9], head.m[10]};
            const Mat4 viewProj = mat4Frustum(v->tanLeft, v->tanRight, v->tanDown, v->tanUp, 0.05f, 100.0f) *
                                  mat4View(b, {head.m[12], head.m[13], head.m[14]});
            app.renderer.drawFrontVR(setup.cabinSheet ? setup.cabinSheet : v->framebuffer, v->renderWidth, v->renderHeight, viewProj, vrOverlayPlace(app), app.menuHud, 0u,
                                     static_cast<float>(app.worldClock), false);
        }
        // (development, MC_VR_BOTH: the two eyes' pictures of the world whole, side by side, in the window)
        static const bool both = std::getenv("MC_VR_BOTH") != nullptr;
        if (both) {
            glBindFramebuffer(GL_READ_FRAMEBUFFER, setup.outputFramebuffer);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
            glBlitFramebuffer(0, 0, setup.viewportWidth, setup.viewportHeight, i * app.width / 2, 0, (i + 1) * app.width / 2, app.height, GL_COLOR_BUFFER_BIT, GL_LINEAR);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
        }
#if MC_DEBUG_FEATURES
        gVrRecorder.keep(i, setup);
        if (i == 1) {
            static double last = 0.0;
            VrRecorder::Note n;
            n.at = static_cast<double>(SDL_GetTicksNS()) * 1.0e-9;
            n.ms = static_cast<float>((n.at - last) * 1000.0);
            last = n.at;
            n.eye = setup.eye;
            n.ahead = -setup.cameraBasis.z;
            n.speed = app.camera.speed();
            n.closeDrawn = app.renderer.nearWorldOn();
            n.mirrors = app.renderer.mirrorNote();
            gVrRecorder.done(n);
        }
#endif
        if (i == 0 && !both && vrMirrors(app)) mirrorEye(app, setup, cockpit, sheet, sheetW, sheetH);   // (nothing in the window unless asked: even a copy costs frames)
    }
}

void frontVR(App& app, float dt) {
    if (!vr::beginFrame()) {
        if (!vr::running()) app.vrActive = false;
        return;
    }
    vrRecentreHold(app, dt);
    SDL_Scancode keys[5];
    const int count = vrMenuKeys(app, keys);
    for (int i = 0; i < count && app.running && !app.session; ++i) {
        frontKey(app, keys[i], true, false);
        frontKey(app, keys[i], false, false);
    }
    if (vr::shouldRender() && app.running && !app.session) {
        const vr::View* first = vr::view(0);
        if (first && !app.vrAnchored) {
            Vec3 f = -first->basis.z;
            f.y = 0.0f;
            app.vrAnchorFwd = length(f) > 0.01f ? normalize(f) : Vec3{0.0f, 0.0f, -1.0f};
            app.vrAnchorPos = first->position;
            app.vrAnchored = true;
        }
        const Vec3 up{0.0f, 1.0f, 0.0f};
        const Vec3 r = normalize(cross(app.vrAnchorFwd, up));
        const Vec3 n = cross(r, up);   // the panel's face, towards the viewer
        const Vec3 at = app.vrAnchorPos + app.vrAnchorFwd * 1.6f;
        const float s = 1.1f;   // a panel unit (the screen's height) in metres
        Mat4 place = mat4Identity();
        place.m[0] = r.x * s; place.m[1] = r.y * s; place.m[2] = r.z * s;
        place.m[4] = up.x * s; place.m[5] = up.y * s; place.m[6] = up.z * s;
        place.m[8] = n.x * s; place.m[9] = n.y * s; place.m[10] = n.z * s;
        place.m[12] = at.x; place.m[13] = at.y; place.m[14] = at.z;
        // The controller as the pointer: what it points at is lit, the trigger presses it.
        {
            const float aspect = static_cast<float>(app.width) / static_cast<float>(std::max(1, app.height));
            float hx = 0.0f, hy = 0.0f;
            const bool held = vrPanelTrigger(app);
            app.vrOnPanel = vrPointAt(mat4Identity(), place, aspect * 0.5f, 0.5f, hx, hy, app.vrHand);
            if (app.vrOnPanel && vrPointerTakes(app, hx, hy, held && !app.vrPanelHeld)) {
                app.vrPointerX = hx;
                app.vrPointerY = hy;
                if (app.front == render::kFrontMenu) app.menu.pointer(hx, hy);
                if (held && !app.vrPanelHeld) {
                    if (app.front == render::kFrontDisclaimer) {
                        const int b = render::frontButtonAt(aspect, hx, hy);
                        if (b >= 0) frontAnswer(app, b);
                    } else if (app.front == render::kFrontSeizure) {
                        setFront(app, render::kFrontMenu);
                    } else {
                        app.menu.click(hx, hy);
                    }
                }
                if (!held && app.vrPanelHeld && app.front == render::kFrontMenu) app.menu.release(hx, hy);
            }
            app.vrPanelHeld = held;
        }
        if (!app.running || app.session) {
            vr::endFrame();
            return;
        }
        // The main menu's scenery round the panel.
        const bool scenery = app.front == render::kFrontMenu && app.cineMode == 2 && cinematicDrawStageVR(app);
        for (int i = 0; i < vr::viewCount(); ++i) {
            const vr::View* v = vr::view(i);
            if (!v) continue;
            const Mat4 proj = mat4Frustum(v->tanLeft, v->tanRight, v->tanDown, v->tanUp, 0.05f, 100.0f);
            app.renderer.drawFrontVR(v->framebuffer, v->renderWidth, v->renderHeight, proj * mat4View(v->basis, v->position),
                                     place, app.hud, app.frontPageTex, app.frontTime, !scenery);
        }
    }
    vr::endFrame();
    if (!vr::running()) app.vrActive = false;
}

