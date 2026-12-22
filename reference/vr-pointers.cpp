// Extracts from the source game's src/app/app.cpp: panels and pointers, controllers and mouse. For reading.

void vrRecentreHold(App& app, float dt) {
    const vr::Input& in = vr::input();
    if (in.stickClick[0] && in.stickClick[1]) {
        const float was = app.vrSticksHeld;
        app.vrSticksHeld += dt;
        if (was < 1.0f && app.vrSticksHeld >= 1.0f) vrRecentre(app);
    } else {
        app.vrSticksHeld = 0.0f;
    }
}

Mat4 vrHudPlane(const App& app) {
    Mat4 place = app.cockpit.hudPlane();
    place.m[14] -= kVrHudForward;
    return place;
}

Mat4 vrMenuPlace(const App& app) {
    Mat4 place = vrHudPlane(app);
    for (int c = 0; c < 3; ++c)
        for (int r = 0; r < 3; ++r) place.m[c * 4 + r] *= kVrHudScale;
    return place;
}

Mat4 vrOverlayPlace(const App& app) {
    Mat4 m = mat4Identity();
    m.m[0] = m.m[5] = m.m[10] = 0.62f;
    m.m[13] = app.camera.seatHeight() - 0.04f;
    m.m[14] = -0.9f;
    return m;
}

bool rayOnPanel(const Mat4& place, Vec3 from, Vec3 dir, float halfW, float halfH, float& hx, float& hy) {
    const Vec3 px{place.m[0], place.m[1], place.m[2]}, py{place.m[4], place.m[5], place.m[6]};
    const Vec3 n = normalize(cross(px, py)), p0{place.m[12], place.m[13], place.m[14]};
    const float denom = dot(dir, n);
    if (std::abs(denom) < 1e-5f) return false;
    const float t = dot(p0 - from, n) / denom;
    if (t <= 0.0f) return false;
    const Vec3 at = from + dir * t;
    hx = dot(at - p0, px) / std::max(dot(px, px), 1e-12f);
    hy = dot(at - p0, py) / std::max(dot(py, py), 1e-12f);
    return std::abs(hx) <= halfW && std::abs(hy) <= halfH;
}

bool vrPointAt(const Mat4& toPanel, const Mat4& place, float halfW, float halfH, float& hx, float& hy, int first = 1) {
    const vr::Input& in = vr::input();
    for (int h : {first, 1 - first}) {
        if (!in.active[h]) continue;
        const Vec3 p = in.aimPosition[h], d = -in.aimBasis[h].z;
        const float* m = toPanel.m;
        const Vec3 from{m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12], m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13],
                        m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14]};
        const Vec3 dir{m[0] * d.x + m[4] * d.y + m[8] * d.z, m[1] * d.x + m[5] * d.y + m[9] * d.z, m[2] * d.x + m[6] * d.y + m[10] * d.z};
        if (rayOnPanel(place, from, dir, halfW, halfH, hx, hy)) return true;
    }
    return false;
}

bool vrPanelTrigger(App& app) {
    const vr::Input& in = vr::input();
    for (int h = 0; h < 2; ++h) {
        const bool down = in.trigger[h] > (app.vrTriggerDown[h] ? 0.35f : 0.55f);
        if (down && !app.vrTriggerDown[h]) {
            app.vrHand = h;
            logMessage("vr: %s trigger pressed (%.2f) at a panel", h == 0 ? "left" : "right", static_cast<double>(in.trigger[h]));
        }
        app.vrTriggerDown[h] = down;
    }
    return app.vrTriggerDown[0] || app.vrTriggerDown[1];
}

bool vrPointerTakes(App& app, float hx, float hy, bool pressed) {
    if (!app.vrPointerSeen) {
        app.vrPointerSeen = true;
        app.vrLastX = hx;
        app.vrLastY = hy;
    }
    // (a hand held still trembles by less than this)
    if (pressed || std::abs(hx - app.vrLastX) + std::abs(hy - app.vrLastY) > 0.012f) {
        app.vrPointerOwns = true;
        app.vrLastX = hx;
        app.vrLastY = hy;
    }
    return app.vrPointerOwns;
}

bool mouseOnHud(const App& app, float& hx, float& hy) {
    int ww = 1, wh = 1;
    SDL_GetWindowSize(app.window, &ww, &wh);
    float nx = app.mouseX / static_cast<float>(std::max(1, ww)) * 2.0f - 1.0f;
    float ny = 1.0f - app.mouseY / static_cast<float>(std::max(1, wh)) * 2.0f;
    float tanV = std::tan(app.camera.fieldOfView() * 0.5f);
    float tanH = tanV * static_cast<float>(app.width) / static_cast<float>(std::max(1, app.height));
    Basis eb = app.camera.eyeBasis();
    Vec3 dir = normalize(eb.x * (nx * tanH) + eb.y * (ny * tanV) - eb.z);
    Vec3 eye = app.camera.eyePosition();
    Mat4 place = hudPlacement(app);
    Vec3 px{place.m[0], place.m[1], place.m[2]};
    Vec3 py{place.m[4], place.m[5], place.m[6]};
    Vec3 pn = normalize(cross(px, py));
    Vec3 p0{place.m[12], place.m[13], place.m[14]};
    float denom = dot(dir, pn);
    if (std::abs(denom) < 1e-5f) return false;
    float t = dot(p0 - eye, pn) / denom;
    if (t <= 0.0f) return false;
    Vec3 at = eye + dir * t;
    hx = dot(at - p0, px) / std::max(dot(px, px), 1e-12f);
    hy = dot(at - p0, py) / std::max(dot(py, py), 1e-12f);
    return true;
}

void updatePanelPointer(App& app) {
    if (app.panel != app.lastPanel) {
        if (app.lastPanel == render::kPanelNone) {
            app.panelRecapture = app.mouseCaptured;
            setMouseCapture(app, false);
            // Captured, the pointer had no position of its own: start it in
            // the middle of the window, where the panel is.
            int ww = 1, wh = 1;
            SDL_GetWindowSize(app.window, &ww, &wh);
            if (app.panelRecapture) {
                SDL_WarpMouseInWindow(app.window, ww * 0.5f, wh * 0.5f);
                app.mouseX = ww * 0.5f;
                app.mouseY = wh * 0.5f;
            }
        } else if (app.panel == render::kPanelNone) {
            if (app.panelRecapture && !app.lookMode) setMouseCapture(app, true);
            app.panelRecapture = false;
        }
        app.lastPanel = app.panel;
        app.panelClick = false;
        app.panelWheel = 0;
    }
    app.panelPointer = false;
    app.hud.setDotPointer(app.vrActive && app.vrPointerOwns);
    app.menuHud.setDotPointer(app.vrActive && app.vrPointerOwns);
    if (app.panel == render::kPanelNone) {
        app.vrOnPanel = false;
        app.vrPanelHeld = app.vrPanelAltHeld = true;   // (a trigger held as a panel opens presses nothing on it)
        app.panelClick = false;
        app.panelWheel = 0;
        return;
    }
    float hx = 0.0f, hy = 0.0f;
    // On a monitor the menu is flat on the screen (its pointer in the screen's
    // units, as the front's is); in a headset it is on the HUD's plane.
    if (app.vrActive) {
        const bool terminal = app.panel == render::kPanelComms;
        const Mat4 place = terminal ? vrOverlayPlace(app) : vrMenuPlace(app);
        const vr::Input& in = vr::input();
        const bool held = vrPanelTrigger(app);
        const bool alt = in.squeeze[0] > 0.7f;   // the left grip: the pointer's right button (the inventory's item menu)
        app.vrOnPanel = vrPointAt(seatTurn(app), place, terminal ? kVrOverlayAspect * 0.5f : 0.62f, terminal ? 0.5f : 0.42f, hx, hy, app.vrHand);
        // The inventory: an item is grabbed with the trigger (the click), moved with the controller's aim and, for the last bit, with the sticks
        // (the pointer nudged, up to 0.35 of the panel's height a second), and dropped on the trigger's release (the release). The sticks are
        // not the arrows while an item is held.
        if (held && app.panel == render::kPanelMenu && app.menu.screen() == kScreenInventory) {
            const float sx = std::abs(in.stickX[0]) > std::abs(in.stickX[1]) ? in.stickX[0] : in.stickX[1];
            const float sy = std::abs(in.stickY[0]) > std::abs(in.stickY[1]) ? in.stickY[0] : in.stickY[1];
            if (std::abs(sx) > 0.15f) app.vrNudgeX += sx * 0.35f * app.frameDt;
            if (std::abs(sy) > 0.15f) app.vrNudgeY += sy * 0.35f * app.frameDt;
            hx += app.vrNudgeX;
            hy += app.vrNudgeY;
        } else {
            app.vrNudgeX = app.vrNudgeY = 0.0f;
        }
        const bool pressed = (held && !app.vrPanelHeld) || (alt && !app.vrPanelAltHeld);
        if (app.vrOnPanel && vrPointerTakes(app, hx, hy, pressed)) {
            app.panelPointer = true;
            if (held && !app.vrPanelHeld) app.panelClick = true;
            if (!held && app.vrPanelHeld) app.panelRelease = true;
            if (alt && !app.vrPanelAltHeld) app.panelRightClick = true;
        } else {
            // the mouse: the window stands for the panel, its height the panel's unit
            int ww = 1, wh = 1;
            SDL_GetWindowSize(app.window, &ww, &wh);
            hx = (app.mouseX / static_cast<float>(std::max(1, ww)) - 0.5f) * static_cast<float>(ww) / static_cast<float>(std::max(1, wh));
            hy = 0.5f - app.mouseY / static_cast<float>(std::max(1, wh));
            app.panelPointer = true;
        }
        app.vrPanelHeld = held;
        app.vrPanelAltHeld = alt;
    } else {
        int ww = 1, wh = 1;
        SDL_GetWindowSize(app.window, &ww, &wh);
        hx = (app.mouseX / static_cast<float>(std::max(1, ww)) - 0.5f) * static_cast<float>(ww) / static_cast<float>(std::max(1, wh));
        hy = 0.5f - app.mouseY / static_cast<float>(std::max(1, wh));
        app.panelPointer = true;
    }
    app.panelPointerX = hx;
    app.panelPointerY = hy;
    if (app.panel == render::kPanelMenu) {
        // The wheel scrolls; only a click does anything, and only what is
        // under it (GameMenu::click). Moving the pointer selects nothing: a
        // pointer resting on the menu never fights the keys.
        if (app.panelWheel != 0) app.menu.wheel(app.panelWheel);
        if (app.panelPointer && app.panelClick) app.menu.click(hx, hy);
        if (app.panelPointer) app.menu.pointer(hx, hy);
        if (app.panelPointer && app.panelRightClick) app.menu.rightClick(hx, hy);
        if (app.panelPointer && app.panelRelease) app.menu.release(hx, hy);
    }
    if (app.panel == render::kPanelComms) {
        // The terminal: the wheel scrolls its log, a click on a line with a command runs it.
        if (app.panelWheel != 0) terminalplay::wheel(app, app.panelWheel);
        if (app.panelPointer && app.panelClick) terminalplay::click(app, hx, hy);
    }
    app.panelClick = false;
    app.panelRelease = false;
    app.panelRightClick = false;
    app.panelWheel = 0;
}

int vrMenuKeys(App& app, SDL_Scancode out[5]) {
    const vr::Input& in = vr::input();
    const Uint64 now = SDL_GetTicksNS();
    const float dt = app.vrNavLast ? std::min(0.25f, static_cast<float>(now - app.vrNavLast) * 1.0e-9f) : 0.0f;
    app.vrNavLast = now;
    int count = 0;
    const float x = std::abs(in.stickX[0]) > std::abs(in.stickX[1]) ? in.stickX[0] : in.stickX[1];
    const float y = std::abs(in.stickY[0]) > std::abs(in.stickY[1]) ? in.stickY[0] : in.stickY[1];
    int dir = 0;
    if (std::abs(y) > 0.6f && std::abs(y) >= std::abs(x)) dir = y > 0.0f ? 1 : 2;
    else if (std::abs(x) > 0.6f) dir = x > 0.0f ? 4 : 3;
    static const SDL_Scancode kDirs[] = {SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_LEFT,
                                         SDL_SCANCODE_RIGHT};
    if (dir != app.vrNavDir) {
        app.vrNavDir = dir;
        app.vrNavTimer = 0.4f;   // a step at once, then a pause before repeating
        if (dir != 0) out[count++] = kDirs[dir];
    } else if (dir != 0) {
        app.vrNavTimer -= dt;
        if (app.vrNavTimer <= 0.0f) {
            app.vrNavTimer = 0.12f;
            out[count++] = kDirs[dir];
        }
    }
    const bool trigger = in.trigger[1] > 0.7f;
    // (a trigger pointing at the panel presses what it points at - the pointer's click - and is not Enter as well)
    if (in.lowerEdge[1] || (trigger && !app.vrTriggerWas && !app.vrOnPanel)) out[count++] = SDL_SCANCODE_RETURN;
    app.vrTriggerWas = trigger;
    if (in.upperEdge[1]) out[count++] = SDL_SCANCODE_ESCAPE;
    const bool grip = in.squeeze[1] > 0.7f;
    if (grip && !app.vrGripWas) out[count++] = SDL_SCANCODE_TAB;
    app.vrGripWas = grip;
    if (in.lowerEdge[0]) out[count++] = SDL_SCANCODE_DELETE;
    return count;
}

void updateCockpitPointer(App& app) {
    app.tooltip = "";
    app.hoverPanel = app.hoverKey = -1;
    app.sincePress += app.frameDt;
    app.vrPointing[0] = app.vrPointing[1] = false;
    render::Renderer::Pointer pointers[4];
    int pointerCount = 0;
    Vec3 hoverCentre{}, hoverU{}, hoverV{};
    float hoverGlow = 0.0f;

    // An open panel has the mouse as its own pointer.
    const bool centre = centrePointer(app);
    const bool desktop = (!app.vrActive && app.lookMode && cockpitShown(app) &&
                          app.panel == render::kPanelNone) || centre;
    const bool headset = app.vrActive && cockpitShown(app);
    if (!desktop && !headset) {
        app.renderer.setPointers(pointers, 0);
        app.renderer.setHover(hoverCentre, hoverU, hoverV, 0.0f);
        return;
    }

    const Basis body = app.camera.orientation();
    auto toLocal = [&](Vec3 v) { return Vec3{dot(v, body.x), dot(v, body.y), dot(v, body.z)}; };
    const Mat4 seat = seatTurn(app);
    auto turned = [&](Vec3 v) {
        return Vec3{seat.m[0] * v.x + seat.m[4] * v.y + seat.m[8] * v.z,
                    seat.m[1] * v.x + seat.m[5] * v.y + seat.m[9] * v.z,
                    seat.m[2] * v.x + seat.m[6] * v.y + seat.m[10] * v.z};
    };
    const float time = static_cast<float>(SDL_GetTicks()) * 0.001f;

    // A panel open in a headset (a menu, the terminal): the rays end on it and the cockpit behind takes nothing - a trigger
    // pressing a line of a menu pressed the dashboard's button behind it too. The dot on the panel is the panel's own pointer.
    if (headset && app.panel != render::kPanelNone) {
        const vr::Input& in = vr::input();
        const bool terminal = app.panel == render::kPanelComms;
        const Mat4 place = terminal ? vrOverlayPlace(app) : vrMenuPlace(app);
        for (int h = 0; h < vr::kHands; ++h) {
            if (!in.active[h]) continue;
            const Vec3 origin = turned(in.aimPosition[h]) + Vec3{0.0f, app.camera.seatHeight(), 0.0f};
            const Vec3 dir = normalize(turned(in.aimBasis[h].forward()));
            float hx = 0.0f, hy = 0.0f, reach = 0.8f;
            if (rayOnPanel(place, origin, dir, terminal ? kVrOverlayAspect * 0.5f : 0.62f, terminal ? 0.5f : 0.42f, hx, hy)) {
                const Vec3 px{place.m[0], place.m[1], place.m[2]}, py{place.m[4], place.m[5], place.m[6]}, p0{place.m[12], place.m[13], place.m[14]};
                reach = length(p0 + px * hx + py * hy - origin);
                app.vrPointing[h] = true;
            }
            if (pointerCount < 4) pointers[pointerCount++] = beamFrom(origin, dir, reach);
            app.vrTriggerHeld[h] = true;   // (held until let go: closing the panel with it must press nothing)
        }
        app.renderer.setPointers(pointers, pointerCount);
        app.renderer.setHover(hoverCentre, hoverU, hoverV, 0.0f);
        return;
    }

    // One ray: what it is over, what is lit, what is said, what is pressed.
    auto cast = [&](Vec3 origin, Vec3 dir, Vec3 eye, Vec3 up, bool press, bool withBeam,
                    int hand) {
        render::CockpitHit hit;
        bool found = app.cockpit.pick(origin, dir, hit);
        // Lifted off the surface back along the sight line, so it stands
        // clear of a recessed screen and still sits exactly where it points.
        Vec3 tip = found ? hit.point + normalize(eye - hit.point) * 0.03f : origin + dir * 0.8f;
        if (withBeam && pointerCount < 4) {
            pointers[pointerCount++] = beamFrom(origin, dir, length(tip - origin));
        }
        // The centre pointer is the cross drawn over the picture
        // (Renderer::drawCentreCross), not an arrow in the cockpit.
        if (!centre && pointerCount < 4) pointers[pointerCount++] = headset ? dotAt(tip, eye) : arrowAt(tip, eye, up, time);

        int action = render::kActNone;
        if (found && hit.control >= 0) {
            const render::CockpitControl& c = app.cockpit.controls()[static_cast<std::size_t>(hit.control)];
            if (c.screen >= 0) {
                int key = render::softKeyAt(c.screen, hit.uv);
                if (key >= 0) {
                    const render::SoftKey* keys = nullptr;
                    float x0 = 0.0f, x1 = 0.0f;
                    render::softKeys(c.screen, &keys, &x0, &x1);
                    action = keys[key].action;
                    app.hoverPanel = c.screen;
                    app.hoverKey = key;
                    if (app.lastHoverPanel != c.screen || app.lastHoverKey != key) {
                        app.lastHoverPanel = c.screen;
                        app.lastHoverKey = key;
                        audio::soundbank::play("buttons.hover");
                    }
                    if (press) {
                        app.pressPanel = c.screen;
                        audio::soundbank::play("buttons.click");
                        app.pressKey = key;
                        app.pressControl = -1;
                        app.sincePress = 0.0f;
                    }
                } else {
                    static const char* const kScreens[] = {"NAV RADAR", "VEHICLE STATUS", "CAMERA"};
                    app.tooltip = kScreens[c.screen];
                }
            } else {
                action = c.action;
                hoverCentre = c.centre;
                hoverU = c.halfU;
                hoverV = c.halfV;
                bool held = app.pressControl == hit.control && app.sincePress < 0.25f;
                hoverGlow = std::max(hoverGlow, press || held ? 2.0f : 1.0f);
                if (press) {
                    app.pressControl = hit.control;
                    app.pressPanel = app.pressKey = -1;
                    app.sincePress = 0.0f;
                }
            }
            if (hand >= 0) app.vrPointing[hand] = true;
        }
        if (action != render::kActNone) {
            app.tooltip = render::actionName(action);
            if (press) runCockpitAction(app, action);
        }
        // The label goes beside the pointer on the HUD plane: where the
        // ray crosses it, in the HUD's own units.
        if (app.tooltip[0]) {
            Mat4 plane = app.vrActive ? vrHudPlane(app) : app.cockpit.hudPlane();
            Vec3 px{plane.m[0], plane.m[1], plane.m[2]};
            Vec3 py{plane.m[4], plane.m[5], plane.m[6]};
            Vec3 pn{plane.m[8], plane.m[9], plane.m[10]};
            Vec3 p0{plane.m[12], plane.m[13], plane.m[14]};
            Vec3 toTip = normalize(tip - eye);
            float denom = dot(toTip, pn);
            if (std::abs(denom) > 1e-4f) {
                float t = dot(p0 - eye, pn) / denom;
                Vec3 at = eye + toTip * t;
                float scale = app.vrActive ? kVrHudScale : 1.0f;
                app.tooltipX = dot(at - p0, px) / scale;
                app.tooltipY = dot(at - p0, py) / scale;
            }
        }
    };

    if (desktop) {
        // The mouse, through the eye: the camera's own basis and field of
        // view, so the ray goes exactly where the arrow is drawn.
        int ww = 1, wh = 1;
        SDL_GetWindowSize(app.window, &ww, &wh);
        float nx = centre ? 0.0f : app.mouseX / static_cast<float>(std::max(1, ww)) * 2.0f - 1.0f;
        float ny = centre ? 0.0f : 1.0f - app.mouseY / static_cast<float>(std::max(1, wh)) * 2.0f;
        float tanV = std::tan(app.camera.fieldOfView() * 0.5f);
        float tanH = tanV * static_cast<float>(app.width) / static_cast<float>(std::max(1, app.height));
        Basis eb = app.camera.eyeBasis();
        Vec3 dirWorld = normalize(eb.x * (nx * tanH) + eb.y * (ny * tanV) - eb.z);
        Vec3 eye = toLocal(app.camera.eyePosition() - app.camera.position());
        cast(eye, toLocal(dirWorld), eye, toLocal(eb.y), app.mouseClick, false, -1);
    } else {
        // Each controller, the trigger pressed past three quarters and let
        // go below a third, so a resting finger does not chatter.
        const vr::Input& in = vr::input();
        Vec3 eye{0.0f, 0.0f, 0.0f};
        Vec3 up{0.0f, 1.0f, 0.0f};
        if (const vr::View* v = vr::view(0)) {
            eye = turned(v->position) + Vec3{0.0f, app.camera.seatHeight(), 0.0f};
            up = turned(v->basis.y);
        }
        for (int h = 0; h < vr::kHands; ++h) {
            if (!in.active[h]) {
                app.vrTriggerHeld[h] = false;
                continue;
            }
            bool was = app.vrTriggerHeld[h];
            app.vrTriggerHeld[h] = was ? in.trigger[h] > 0.33f : in.trigger[h] > 0.75f;
            bool press = app.vrTriggerHeld[h] && !was;
            Vec3 origin = turned(in.aimPosition[h]) + Vec3{0.0f, app.camera.seatHeight(), 0.0f};
            Vec3 dir = normalize(turned(in.aimBasis[h].forward()));
            cast(origin, dir, eye, up, press, true, h);
        }
    }
    app.renderer.setPointers(pointers, pointerCount);
    app.renderer.setHover(hoverCentre, hoverU, hoverV, hoverGlow);
}

