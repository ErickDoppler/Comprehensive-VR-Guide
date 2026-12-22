// Extracts from the source game's src/app/app.cpp: damage to the cockpit's glass. For reading; not a unit that compiles.

// ---------------------------------------------------- the glass's damage --
//
// Every pane of glass in the vehicle takes what the hull round it takes: a
// scrape scratches it, a knock puts a spider in it with cracks running out,
// a hard hit shatters it round the impact into a dense web. Shrapnel from
// an explosion close by punches holes. A hit lands where it actually struck
// - the canopy over the head, a side window, the nose glass under the feet -
// and only where the hull there is glass. Everything here is replaced by
// the crew when the hull is repaired on a pad.

float glassRandom(App& app) {
    static std::uint32_t state = 0x6A09E667u;
    state = state * 1664525u + 1013904223u + static_cast<std::uint32_t>(app.frame);
    return static_cast<float>(state >> 8) * (1.0f / 16777216.0f);
}

bool outsideCabin(Vec3 p) {
    if (p.z < world::kShuttleNose || p.z > world::kShuttleTail) return true;
    world::HullStation s = world::shuttleHullAt(p.z, world::kShuttleWall);
    if (p.y >= s.top || p.y <= s.bot) return true;
    return std::abs(p.x) >= world::shuttleHalfWidth(s, p.y);
}

Vec3 struckPoint(const world::Impact& hit) {
    // Found on the skin itself when it happened (Camera::resolveCollisions).
    if (hit.onSkin) return hit.pointLocal;
    Vec3 d = hit.towardLocal;
    if (dot(d, d) < 1e-8f) return blowOnHull(hit.sphereLocal, d);
    d = normalize(d);
    Vec3 best = hit.sphereLocal;
    float bestScore = -1e30f;
    for (const Vec3& p : world::shuttleSkin()) {
        Vec3 off = p - hit.pointLocal;
        Vec3 across = off - d * dot(off, d);
        float score = dot(p, d) - 0.25f * length(across);
        if (score > bestScore) {
            bestScore = score;
            best = p;
        }
    }
    return best;
}

bool glassAlong(Vec3 towards, Vec3& pos, Vec3& normal, int& pane) {
    if (dot(towards, towards) < 1e-8f) return false;
    Vec3 d = normalize(towards);
    float inside = 0.0f, outside = -1.0f;
    for (float t = 0.05f; t < 9.0f; t += 0.03f) {
        if (outsideCabin(d * t)) { outside = t; break; }
        inside = t;
    }
    if (outside < 0.0f) return false;
    for (int k = 0; k < 14; ++k) {
        float m = 0.5f * (inside + outside);
        if (outsideCabin(d * m)) outside = m; else inside = m;
    }
    pos = d * inside;
    pane = world::shuttleGlassPane(pos);
    if (pane < 0) return false;
    // The outward normal: the gradient of how far outside the wall a point is.
    auto wall = [](Vec3 p) {
        world::HullStation s = world::shuttleHullAt(p.z, world::kShuttleWall);
        return std::abs(p.x) - world::shuttleHalfWidth(s, p.y);
    };
    const float e = 0.01f;
    Vec3 g{wall(pos + Vec3{e, 0, 0}) - wall(pos - Vec3{e, 0, 0}), wall(pos + Vec3{0, e, 0}) - wall(pos - Vec3{0, e, 0}),
           wall(pos + Vec3{0, 0, e}) - wall(pos - Vec3{0, 0, e})};
    normal = dot(g, g) > 1e-12f ? normalize(g) : d;
    if (dot(normal, d) < 0.0f) normal = normal * -1.0f;
    return true;
}

struct GlassSample {
    Vec3 pos, normal;
    int pane;
};
const std::vector<GlassSample>& glassSamples() {
    static const std::vector<GlassSample> samples = [] {
        std::vector<GlassSample> out;
        const int kDirections = 1500;
        for (int i = 0; i < kDirections; ++i) {
            // A Fibonacci sphere: directions evenly over all of it.
            float y = 1.0f - 2.0f * (static_cast<float>(i) + 0.5f) / kDirections;
            float r = std::sqrt(std::max(1.0f - y * y, 0.0f));
            float a = static_cast<float>(i) * 2.39996323f;
            GlassSample s;
            if (glassAlong(Vec3{r * std::cos(a), y, r * std::sin(a)}, s.pos, s.normal, s.pane)) out.push_back(s);
        }
        return out;
    }();
    return samples;
}

void pushGlassMark(App& app, int kind, float size, const GlassSample& at, int stage = 1) {
    // Glass already cracked near here does not take a second crack on top
    // of the first: the blow drives the cracks there further and, if it is
    // harder, turns them into worse damage. (A grind along a wall is a blow
    // every frame; without this it filled the glass's whole budget of
    // marks in one place and pushed out the damage everywhere else.) Holes
    // stay holes, each its own.
    // A laser burn (kind 4) spreads as the beam stays on it.
    if (kind == 4) {
        for (App::GlassMark& old : app.glassMarks) {
            if (old.kind != 4 || old.pane != at.pane) continue;
            if (length(old.pos - at.pos) > 0.6f * std::max(old.size, size)) continue;
            old.size = std::min(std::max(old.size, size), 0.1f);
            old.healed = 0.0f;
            return;
        }
    } else if (kind != 2) {
        for (App::GlassMark& old : app.glassMarks) {
            // Paint (kind 5) runs into paint; a crack does not turn into paint, nor paint into a crack.
            if ((kind == 5) != (old.kind == 5)) continue;
            if (old.kind == 2 || old.kind == 4 || old.pane != at.pane) continue;
            if (length(old.pos - at.pos) > 0.5f * std::max(old.size, size)) continue;
            if (kind > old.kind) old.kind = kind;
            if (kind == 3) old.stage = std::max(old.stage, stage);
            old.size = std::min(std::max(old.size, size) * 1.12f, 0.75f);
            old.healed = 0.0f;
            return;
        }
    }
    App::GlassMark m;
    m.pos = at.pos;
    m.normal = at.normal;
    m.pane = at.pane;
    m.kind = kind;
    m.size = size;
    m.seed = glassRandom(app) * 97.0f;
    m.stage = stage;
    m.healed = 0.0f;
    // At most so many: the oldest of the lightest kind makes way.
    if (static_cast<int>(app.glassMarks.size()) >= render::Renderer::kMaxGlassMarks) {
        std::size_t drop = 0;
        for (std::size_t i = 1; i < app.glassMarks.size(); ++i) {
            if (app.glassMarks[i].kind < app.glassMarks[drop].kind) drop = i;
        }
        app.glassMarks.erase(app.glassMarks.begin() + static_cast<std::ptrdiff_t>(drop));
    }
    app.glassMarks.push_back(m);
}

void addGlassMark(App& app, int kind, Vec3 at, float size, float reach, int stage = 1) {
    const std::vector<GlassSample>& samples = glassSamples();
    if (samples.empty()) return;
    // The nearest, give or take a few centimetres, so repeated blows in one
    // place do not stack on one point.
    const GlassSample* best = nullptr;
    float bestD = 1e9f;
    for (const GlassSample& s : samples) {
        float d = length(s.pos - at) + glassRandom(app) * 0.08f;
        if (d < bestD) {
            bestD = d;
            best = &s;
        }
    }
    if (best == nullptr || bestD > reach) return;
    pushGlassMark(app, kind, size, *best, stage);
}

void addGlassMarkToward(App& app, int kind, Vec3 towards, float size, int stage = 1) {
    for (int attempt = 0; attempt < 4; ++attempt) {
        Vec3 d = dot(towards, towards) > 1e-8f ? normalize(towards) : Vec3{0.0f, 0.0f, -1.0f};
        float spread = attempt == 0 ? 0.25f : 0.12f;
        d.x += (glassRandom(app) - 0.5f) * spread;
        d.y += (glassRandom(app) - 0.5f) * spread;
        d.z += (glassRandom(app) - 0.5f) * spread;
        Vec3 pos, normal;
        int pane;
        if (glassAlong(d, pos, normal, pane)) {
            pushGlassMark(app, kind, size, GlassSample{pos, normal, pane}, stage);
            return;
        }
    }
}

int packGlassMarks(const App& app, std::vector<Vec4>& marks, std::vector<Vec4>& normals, std::vector<Vec4>& info) {
    int n = 0;
    marks.resize(app.glassMarks.size());
    normals.resize(app.glassMarks.size());
    info.resize(app.glassMarks.size());
    for (const App::GlassMark& m : app.glassMarks) {
        if (n >= render::Renderer::kMaxGlassMarks) break;
        marks[n] = Vec4{m.pos.x, m.pos.y, m.pos.z, m.size};
        normals[n] = Vec4{m.normal.x, m.normal.y, m.normal.z, static_cast<float>(m.pane)};
        info[n] = Vec4{static_cast<float>(m.kind), m.seed, m.healed, static_cast<float>(m.stage)};
        ++n;
    }
    return n;
}

void updateGlassDamage(App& app) {
    const Basis body = app.camera.orientation();
    auto toLocal = [&](Vec3 v) { return Vec3{dot(v, body.x), dot(v, body.y), dot(v, body.z)}; };

    // The blow this frame, as the hull felt it where it struck (Impact.load:
    // the closing speed times how hard the thing hit is): the glass cracks
    // at its nearest point to that, the further away the harder the blow
    // (reach from where it struck the skin: 0.3 m for a knock, to 1.5 m for
    // a crash - an estimate). Not the hull's lost integrity: that runs out,
    // and a part already worn to nothing then left its glass untouched
    // however hard it was hit again. Thresholds (estimates): a scrape under
    // 0.06 (about 5 m/s into concrete), a spider under 0.25 (about 22 m/s),
    // a shattered patch with a spider round it above that.
    const world::Impact& hit = app.camera.lastImpact();
    if (hit.happened) strikeBuildingGlass(app, hit, body);
    if (hit.happened && hit.load > 0.02f) {
        Vec3 at = struckPoint(hit);
        float reach = std::min(0.3f + hit.load * 3.0f, 1.5f);
        if (hit.load < 0.06f) {
            addGlassMark(app, 0, at, 0.12f + glassRandom(app) * 0.12f, reach);
        } else if (hit.load < 0.25f) {
            addGlassMark(app, 1, at, 0.16f + glassRandom(app) * 0.18f, reach);
        } else {
            // Heavy, in three stages: a blow three times the first breaks
            // the patch finer, one ten times the first finer again.
            int stage = hit.load >= 2.5f ? 3 : (hit.load >= 0.75f ? 2 : 1);
            addGlassMark(app, 3, at, 0.38f + glassRandom(app) * 0.22f, reach, stage);
            addGlassMark(app, 1, at, 0.22f + glassRandom(app) * 0.12f, reach);
        }
    }

    // Shrapnel: a vehicle going up within eighty metres throws pieces at
    // the glass - one to three strikes, on the glass facing it. Blunt
    // pieces of a hull, slowed by the air on the way: each knocks a small
    // spider of cracks into the glass where it lands, larger the nearer the
    // blast. Not a hole - a round from a gun leaves those (kind 2), and
    // drawn as holes the debris read as gunfire.
    for (const world::CityEvent& e : app.city().events().events()) {
        if (e.age > 0.5f) continue;
        Vec3 delta = e.at - app.camera.position();
        if (dot(delta, delta) > 80.0f * 80.0f) continue;
        bool seen = false;
        for (const Vec3& s : app.shrapnelSeen) seen = seen || length(s - e.at) < 1.0f;
        if (seen) continue;
        app.shrapnelSeen[app.shrapnelNext] = e.at;
        app.shrapnelNext = (app.shrapnelNext + 1) % 8;
        float closeness = 1.0f - length(delta) / 80.0f;
        int strikes = 1 + static_cast<int>(closeness * 2.5f * glassRandom(app) + 0.3f);
        for (int i = 0; i < strikes; ++i) {
            addGlassMarkToward(app, 1, toLocal(delta), 0.06f + closeness * 0.12f + glassRandom(app) * 0.04f);
        }
    }

    // The repair heals it as it goes and replaces it when it is done.
    if (app.onPad && app.hullJob == 1) {
        for (App::GlassMark& m : app.glassMarks) m.healed = std::max(m.healed, app.hullProgress);
        if (app.hullDone >= 0.0f) {
            app.glassMarks.clear();
            app.hullMarks.clear();
        }
    }

    static std::vector<Vec4> marks, normals, info;
    int n = packGlassMarks(app, marks, normals, info);
    app.renderer.setGlassMarks(marks.data(), normals.data(), info.data(), n);
    app.renderer.setGlassFlow(saturate(app.camera.speed() / 120.0f));
}

