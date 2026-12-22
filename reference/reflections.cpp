// Extracts from the source game's src/render/renderer.cpp: the walls' mirrors and the domes' cubes. For reading.

void Renderer::upscaleMirror(GLuint fbo, GLuint into, int layer, int smallW, int smallH, int w, int h, const int within[4]) {
    glActiveTexture(GL_TEXTURE0);
    GLint had = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &had);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glEnable(GL_SCISSOR_TEST);
    glScissor(within[0], within[1], within[2], within[3]);
    glViewport(0, 0, w, h);
    glBindFramebuffer(GL_FRAMEBUFFER, mirrorUpFbo_);
    easuProgram_.use();
    easuProgram_.set("uAtDepth", 0.0f);
    easuProgram_.set("uFar", 0);
    easuProgram_.set("uToSmall", Vec2{static_cast<float>(smallW) / static_cast<float>(w), static_cast<float>(smallH) / static_cast<float>(h)});
    easuProgram_.set("uSmall", Vec2{static_cast<float>(smallW), static_cast<float>(smallH)});
    glBindTexture(GL_TEXTURE_2D, mirrorSmall_);
    screenTriangle_.draw();
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, into, 0, layer);
    rcasProgram_.use();
    rcasProgram_.set("uAtDepth", 0.0f);
    rcasProgram_.set("uUp", 0);
    rcasProgram_.set("uSharp", 0.7f);
    rcasProgram_.set("uWithin", Vec4{static_cast<float>(within[0]), static_cast<float>(within[1]), static_cast<float>(within[0] + within[2] - 1), static_cast<float>(within[1] + within[3] - 1)});
    glBindTexture(GL_TEXTURE_2D, mirrorUp_);
    screenTriangle_.draw();
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(had));
    glDisable(GL_SCISSOR_TEST);
    glEnable(GL_DEPTH_TEST);
}

void Renderer::renderMirrors(const world::City& city, const Basis& basis, float fovY, float aspect, float viewScale) {
    const float dt = clampf(time_ - mirrorAt_, 0.0f, 0.1f);
    mirrorAt_ = time_;
    bool wasLive[kMirrors];
    for (int i = 0; i < kMirrors; ++i) {
        wasLive[i] = mirror_[i].live;
        mirror_[i].live = mirror_[i].drawn = false;
    }
    static const bool off = std::getenv("MC_NO_MIRROR") != nullptr;   // (development: to compare)
    const float kReach = std::max(reflectFull_, reflectHalf_);
    bool domeWasLive[kDomes];
    for (int i = 0; i < kDomes; ++i) {
        domeWasLive[i] = dome_[i].live;
        dome_[i].live = false;
    }
    if (!mirrorsOn_ || off || targetWidth_ <= 0 || away_ || reflectBuildings_ <= 0 || kReach < 1.0f) {   // (no walls out there)
        for (Mirror& m : mirror_) m.strength = 0.0f;
        for (Dome& d : dome_) d.strength = 0.0f, d.filled = 0;
        return;
    }
    static const bool tell = std::getenv("MC_MIRROR_LOG") != nullptr;   // (development: what each step costs, the GPU waited for)
    static double spent[8] = {};   // (5 a picture's commands, 6 its clearing, 7 its lights and upscaling)
    static int every = 0;
    std::chrono::steady_clock::time_point last;
    auto lap = [&](int step) {
        if (!tell) return;
        static const bool wait = std::strcmp(std::getenv("MC_MIRROR_LOG"), "ms") == 0;   // (only then is the GPU waited for)
        if (wait && (step == 4 || step < 0)) glFinish();
        const auto now = std::chrono::steady_clock::now();
        if (step >= 0) spent[step] += std::chrono::duration<double, std::milli>(now - last).count();
        last = now;
    };
    static std::size_t shapes[gfx::kShapeCount] = {};
    lap(-1);
    // Which walls: rays over the picture into the city's own geometry, counted by the plane they meet.
    constexpr int kAcross = 28, kUp = 16;
    struct Wall {
        Vec4 plane;
        float score = 0.0f;
        float x0 = 99.0f, x1 = -99.0f, y0 = 99.0f, y1 = -99.0f;   // (in rays across and up the picture)
        std::uint32_t cells[kUp] = {};   // where in the picture it was met: a row of rays each, a bit a ray
        Vec4 extent{1e9f, -1e9f, 1e9f, -1e9f};
        int rays = 0;
        int material = 0, facade = -1;   // (for the log)
        float dist = 1.0e9f;       // to the nearest of it that was met
        std::vector<std::uint64_t> owners;   // whose it is (neighbours in one line share a wall's plane)
        float spread = 0.0f;       // how far its terraces lie from its plane, metres
        std::uint64_t solid = 0;   // the many-sided piece it is a side of (0: a box's, or not a building's)
    };
    std::vector<Wall> walls;
    struct Round {
        world::City::PieceOwner is;
        float score = 0.0f, dist = 1.0e9f;
        int rays = 0;
    };
    std::vector<Round> rounds;   // the domes met
    std::unordered_map<std::uint64_t, world::City::PieceOwner> owners;
    auto ownerOf = [&](std::uint64_t user) -> const world::City::PieceOwner& {
        auto at = owners.find(user);
        if (at == owners.end()) at = owners.emplace(user, city.pieceOwner(user)).first;
        return at->second;
    };
    const float th = std::tan(fovY * 0.5f), tw = th * aspect;
    const physics::World& pw = physics::world();
    auto alongOf = [](const Vec4& pl) { const float l = std::max(std::sqrt(pl.x * pl.x + pl.z * pl.z), 1e-4f); return Vec3{-pl.z / l, 0.0f, pl.x / l}; };
    // One ray, at (x, y) in rays across and up; `part` of a ray's share of the picture. The wall it met (-1 none), noted.
    auto look = [&](const Vec3& dir, float x, float y, float part) {
        const physics::RayHit hit = pw.castRay(cameraPos_, dir, kReach, true);
        if (!hit.hit) return -1;
        // What it is a side of, as the city's rigid bodies carry it (cityphysics.cpp, partUser): the material, and of a drawn piece its sides.
        const int material = static_cast<int>((hit.user >> 8) & 0xFFu);
        const bool piece = (hit.user & 0xFFu) == 1u && (hit.user >> 63) != 0u;
        const int sides = piece ? static_cast<int>((hit.user >> 56) & 31u) : 0;
        const bool glass = material == world::kMaterialGlass || material == world::kMaterialDarkGlass;
        if (sides > 8) {   // (a round tower: too many narrow sides for a mirror each, and one sharp among them looks broken; a dome has its cube)
            const world::City::PieceOwner& is = ownerOf(hit.user);
            if (!is.dome || is.radius < 3.0f) return -1;
            auto have = std::find_if(rounds.begin(), rounds.end(), [&](const Round& o) { return length(o.is.foot - is.foot) < 1.0f; });
            if (have == rounds.end()) have = rounds.insert(rounds.end(), Round{is});
            have->score += part * (glass ? 1.0f : 0.3f) * (1.2f - hit.distance / kReach) * 0.6f;
            have->dist = std::min(have->dist, hit.distance);
            ++have->rays;
            return -1;
        }
        // (a landmark's round or leaning piece is a box to the rigid bodies: the wall the ray met is not one that is drawn - its number says so)
        if ((hit.user & 0xFFu) == 6u && ((hit.user >> 32) & 0xFFFFu) == 1u) return -1;
        if (std::abs(hit.normal.y) > 0.75f) return -1;   // (a roof; a pyramid's side leans far)
        const Vec3 n = dot(hit.normal, dir) > 0.0f ? hit.normal * -1.0f : hit.normal;
        int at = -1;
        for (std::size_t k = 0; k < walls.size(); ++k) {
            const Vec4& pl = walls[k].plane;
            if (pl.x * n.x + pl.y * n.y + pl.z * n.z > 0.9999f && std::abs(dot(n, hit.point) + pl.w) < 0.12f) at = static_cast<int>(k);
        }
        if (at < 0) {
            at = static_cast<int>(walls.size());
            walls.push_back({});
            walls.back().plane = Vec4{n.x, n.y, n.z, -dot(n, hit.point)};
            walls.back().material = material;
            walls.back().facade = piece ? static_cast<int>((hit.user >> 48) & 0xFFu) : -1;
            walls.back().solid = sides >= 4 ? hit.user : 0u;
        }
        Wall& w = walls[static_cast<std::size_t>(at)];
        const std::uint64_t owner = ownerOf(hit.user).building;
        if (std::find(w.owners.begin(), w.owners.end(), owner) == w.owners.end()) w.owners.push_back(owner);
        // Worth its mirror by the picture it takes and by how much glass at that angle turns back.
        const float slant = 1.0f - std::min(1.0f, std::abs(dot(n, dir)));
        // (a wall of glass before a wall with windows in it)
        w.score += part * (glass ? 1.0f : 0.3f) * (1.2f - hit.distance / kReach) * (0.3f + slant * slant * slant * slant * slant);
        w.cells[std::clamp(static_cast<int>(y + 0.5f), 0, kUp - 1)] |= (1u << std::clamp(static_cast<int>(std::floor(x)), 0, kAcross - 1)) | (1u << std::clamp(static_cast<int>(std::ceil(x)), 0, kAcross - 1));
        ++w.rays;
        w.dist = std::min(w.dist, hit.distance);
        w.x0 = std::min(w.x0, x); w.x1 = std::max(w.x1, x);
        w.y0 = std::min(w.y0, y); w.y1 = std::max(w.y1, y);
        const float a = dot(alongOf(w.plane), hit.point);
        w.extent = Vec4{std::min(w.extent.x, a), std::max(w.extent.y, a), std::min(w.extent.z, hit.point.y), std::max(w.extent.w, hit.point.y)};
        return at;
    };
    auto through = [&](float x, float y) {
        const float nx = (x + 0.5f) / kAcross * 2.0f - 1.0f, ny = (y + 0.5f) / kUp * 2.0f - 1.0f;
        return normalize(basis.x * (nx * tw) + basis.y * (ny * th) - basis.z);
    };
    for (int y = 0; y < kUp; ++y) {
        int met[kAcross];
        for (int x = 0; x < kAcross; ++x) met[x] = look(through(static_cast<float>(x), static_cast<float>(y)), static_cast<float>(x), static_cast<float>(y), 1.0f);
        if (y % 2 != 0) continue;
        // Between two rays that met different things there may stand a wall seen nearly edge-on: halved down to a few pixels.
        for (int x = 0; x + 1 < kAcross; ++x) {
            if (met[x] == met[x + 1]) continue;
            float a = static_cast<float>(x), b = a + 1.0f;
            for (int step = 0; step < 4; ++step) {
                const float m = (a + b) * 0.5f;
                const int k = look(through(m, static_cast<float>(y)), m, static_cast<float>(y), b - a);
                if (k == met[x]) a = m;
                else if (k == met[x + 1]) b = m;
                else break;
            }
        }
    }
    // A wall that has its mirror is looked for where it is known to stand, so that a few pixels of it do not fall between the rays; and the part of
    // the picture it takes is its own outline's, not only the rays'.
    auto onPicture = [&](const Vec3& p, float& x, float& y) {
        const Vec3 r = p - cameraPos_;
        const float ahead = -dot(basis.z, r);
        if (ahead < 0.05f) return false;
        x = (dot(basis.x, r) / (ahead * tw) * 0.5f + 0.5f) * kAcross - 0.5f;
        y = (dot(basis.y, r) / (ahead * th) * 0.5f + 0.5f) * kUp - 0.5f;
        return true;
    };
    for (Mirror& m : mirror_) {
        if (m.strength <= 0.0f || m.extent.x > m.extent.y) continue;
        const Vec3 along = alongOf(m.plane), n{m.plane.x, m.plane.y, m.plane.z};
        // (the foot of the plane at that height and that far along)
        auto spot = [&](float u, float v) {
            const float a = m.extent.x + (m.extent.y - m.extent.x) * u, h = m.extent.z + (m.extent.w - m.extent.z) * v;
            const float flat = std::max(n.x * n.x + n.z * n.z, 1e-4f), out = -(m.plane.w + n.y * h) / flat;
            return Vec3{n.x * out + along.x * a, h, n.z * out + along.z * a};
        };
        int seenAt = -1;
        for (int i = 0; i < 24; ++i) {
            const Vec3 p = spot((static_cast<float>(i % 6) + 0.5f) / 6.0f, (static_cast<float>(i / 6) + 0.5f) / 4.0f);
            float x = 0.0f, y = 0.0f;
            if (!onPicture(p, x, y) || x < -0.5f || y < -0.5f || x > kAcross - 0.5f || y > kUp - 0.5f) continue;
            const int k = look(normalize(p - cameraPos_), x, y, 0.02f);
            if (k >= 0 && walls[static_cast<std::size_t>(k)].plane.x * n.x + walls[static_cast<std::size_t>(k)].plane.y * n.y + walls[static_cast<std::size_t>(k)].plane.z * n.z > 0.9999f &&
                std::abs(walls[static_cast<std::size_t>(k)].plane.w - m.plane.w) < 0.12f) seenAt = k;
        }
        if (seenAt < 0) continue;
        Wall& w = walls[static_cast<std::size_t>(seenAt)];
        w.rays += 3;
        for (int i = 0; i <= 8; ++i)
            for (int j = 0; j <= 8; ++j) {
                float x = 0.0f, y = 0.0f;
                if (!onPicture(spot(static_cast<float>(i) / 8.0f, static_cast<float>(j) / 8.0f), x, y)) continue;
                w.x0 = std::min(w.x0, x); w.x1 = std::max(w.x1, x);
                w.y0 = std::min(w.y0, y); w.y1 = std::max(w.y1, y);
            }
    }
    auto same = [](const Vec4& a, const Vec4& b) { return a.x * b.x + a.y * b.y + a.z * b.z > 0.9999f && std::abs(a.w - b.w) < 0.12f; };
    // One that has its mirror keeps it unless another is far ahead: three times, so that two never trade it to and fro.
    for (Wall& w : walls)
        for (int i = 0; i < kMirrors; ++i) if (wasLive[i] && same(mirror_[i].plane, w.plane)) w.score *= 3.0f;   // (not one that is fading: it has lost)
    std::sort(walls.begin(), walls.end(), [](const Wall& a, const Wall& b) { return a.score > b.score; });
    // The terraces, piers and bays of one building that face the same way within a few metres of each other are one wall with one picture (mass.frag
    // mirrored): each had its own, and the best three of a dozen got one. Theirs is the plane that has a mirror already, else the one furthest out.
    constexpr float kTerraces = 6.0f;
    {
        std::vector<Wall> merged;
        std::vector<char> gone(walls.size(), 0);
        for (std::size_t i = 0; i < walls.size(); ++i) {   // (the best first)
            if (gone[i]) continue;
            std::vector<std::size_t> members{i};
            const Vec4 seed = walls[i].plane;
            for (std::size_t k = i + 1; k < walls.size(); ++k) {
                if (gone[k]) continue;
                const Vec4& q = walls[k].plane;
                if (seed.x * q.x + seed.y * q.y + seed.z * q.z < 0.9998f || std::abs(q.w - seed.w) > kTerraces * 0.5f) continue;
                bool kin = false;
                for (std::uint64_t o : walls[k].owners) kin = kin || std::find(walls[i].owners.begin(), walls[i].owners.end(), o) != walls[i].owners.end();
                if (!kin) continue;
                gone[k] = 1;
                members.push_back(k);
            }
            std::size_t lead = i;
            bool held = false;
            for (std::size_t k : members) {
                bool has = false;
                for (int m = 0; m < kMirrors; ++m) has = has || (wasLive[m] && same(mirror_[m].plane, walls[k].plane));
                if (has && !held) lead = k, held = true;
                else if (!held && walls[k].rays * 8 >= walls[i].rays && walls[k].plane.w < walls[lead].plane.w) lead = k;
            }
            Wall w = walls[lead];
            for (std::size_t k : members) {
                if (k == lead) continue;
                const Wall& o = walls[k];
                w.score += o.score;
                w.rays += o.rays;
                w.dist = std::min(w.dist, o.dist);
                w.x0 = std::min(w.x0, o.x0); w.x1 = std::max(w.x1, o.x1);
                w.y0 = std::min(w.y0, o.y0); w.y1 = std::max(w.y1, o.y1);
                for (int y = 0; y < kUp; ++y) w.cells[y] |= o.cells[y];
                w.spread = std::max(w.spread, std::abs(o.plane.w - w.plane.w));
                if (!w.solid) w.solid = o.solid;
                for (std::uint64_t b : o.owners) if (std::find(w.owners.begin(), w.owners.end(), b) == w.owners.end()) w.owners.push_back(b);
            }
            merged.push_back(std::move(w));
        }
        walls.swap(merged);
        std::sort(walls.begin(), walls.end(), [](const Wall& a, const Wall& b) { return a.score > b.score; });
    }
    // By building: all of its walls that are seen have their mirrors, or (when they are too many) it goes without.
    struct Group {
        std::uint64_t building = 0;
        float score = 0.0f;
        std::vector<const Wall*> sides;
        std::vector<int> domes;
    };
    std::vector<Group> groups;
    auto groupOf = [&](std::uint64_t building) -> Group& {
        for (Group& g : groups) if (g.building == building) return g;
        groups.push_back({});
        groups.back().building = building;
        return groups.back();
    };
    auto heldWall = [&](const Wall& w) {
        for (int i = 0; i < kMirrors; ++i) if (wasLive[i] && same(mirror_[i].plane, w.plane)) return true;
        return false;
    };
    auto domeAt = [&](const Round& o) {
        for (int i = 0; i < kDomes; ++i) if ((dome_[i].strength > 0.0f || dome_[i].filled != 0) && length(dome_[i].foot - o.is.foot) < 1.0f) return i;
        return -1;
    };
    for (const Wall& w : walls) {
        if (w.rays < 2 && !heldWall(w)) continue;   // (a sliver: it would cost what a wall costs)
        for (std::uint64_t owner : w.owners) {
            Group& g = groupOf(owner);
            g.score += w.score;
            g.sides.push_back(&w);
        }
    }
    for (std::size_t k = 0; k < rounds.size(); ++k) {
        const int at = domeAt(rounds[k]);
        const bool held = at >= 0 && domeWasLive[at];
        if (rounds[k].rays < 3 && !held) continue;
        Group& g = groupOf(rounds[k].is.building);
        g.score += rounds[k].score * (held ? 3.0f : 1.0f);
        g.domes.push_back(static_cast<int>(k));
    }
    std::stable_sort(groups.begin(), groups.end(), [](const Group& a, const Group& b) { return a.score > b.score; });
    std::vector<const Wall*> chosen;
    std::vector<int> chosenDomes;
    int buildings = 0;
    auto isChosen = [&](const Wall* w) { return std::find(chosen.begin(), chosen.end(), w) != chosen.end(); };
    for (Group& g : groups) {
        if (buildings >= reflectBuildings_) break;
        std::vector<const Wall*>& sides = g.sides;
        int rays = 0;
        bool held = false, solid = false;
        for (const Wall* w : sides) {
            rays += w->rays;
            held = held || heldWall(*w);
            solid = solid || w->solid != 0u;
        }
        // A box of a building with setbacks and piers shows many planes; what counts is its few great faces.
        if (!solid && sides.size() > 1) {
            std::stable_sort(sides.begin(), sides.end(), [](const Wall* x, const Wall* y) { return x->score > y->score; });
            std::size_t keep = 1;
            while (keep < sides.size() && keep < 4 && sides[keep]->score > sides[0]->score * (heldWall(*sides[keep]) ? 0.1f : 0.15f)) ++keep;
            sides.resize(keep);
        }
        // (a wall it shares with one that has been taken is there already; a building the frame has no time for goes without as a whole, but the first)
        sides.erase(std::remove_if(sides.begin(), sides.end(), isChosen), sides.end());
        const bool shared = rays >= 3 && sides.empty() && g.domes.empty();
        const int left = mirrorBudget_ - static_cast<int>(chosen.size()) - (chosenDomes.empty() ? 0 : 2);
        const std::size_t room = static_cast<std::size_t>(std::max(left, 0));
        bool takes = rays >= 3 && room > 0 && !sides.empty();
        if (takes && !solid && sides.size() > room && buildings > 0) takes = false;
        if (takes && sides.size() > room) {
            // More sides than mirrors left (a spire from above shows five and more): it goes without the slivers, if slivers are all that is left
            // over - more of them for one that has its mirrors already, so that a side coming into view does not put the rest out and on again.
            std::stable_sort(sides.begin(), sides.end(), [](const Wall* x, const Wall* y) { return x->score > y->score; });
            int slivers = 0;
            for (std::size_t k = room; k < sides.size(); ++k) slivers += sides[k]->rays;
            if (solid && static_cast<float>(slivers) > static_cast<float>(rays) * (held ? 0.25f : 0.12f)) takes = false;
            else sides.resize(room);
        }
        if (takes) chosen.insert(chosen.end(), sides.begin(), sides.end());
        for (int k : g.domes)
            if (chosenDomes.size() < static_cast<std::size_t>(kDomes) && (!chosenDomes.empty() || static_cast<int>(chosen.size()) + 2 <= mirrorBudget_)) {
                chosenDomes.push_back(k);
                takes = true;
            }
        if (takes || shared) ++buildings;
    }
    // The domes' places: one that has its cube keeps it, a new one takes a free one.
    const Round* domeOf[kDomes] = {};
    for (int k : chosenDomes) {
        const Round& o = rounds[static_cast<std::size_t>(k)];
        const int at = domeAt(o);
        if (at >= 0) { domeOf[at] = &o; dome_[at].live = true; }
    }
    for (int k : chosenDomes) {
        const Round& o = rounds[static_cast<std::size_t>(k)];
        if (std::find(domeOf, domeOf + kDomes, &o) != domeOf + kDomes) continue;
        for (int i = 0; i < kDomes; ++i) {
            Dome& d = dome_[i];
            if (d.live || d.strength > 0.0f || d.filled != 0) continue;
            d.filled = d.halves = d.next = 0;
            d.foot = o.is.foot;
            d.radius = o.is.radius;
            d.height = o.is.height;
            d.ground = o.is.ground;
            d.live = true;
            domeOf[i] = &o;
            break;
        }
    }
    const Wall* of[kMirrors] = {};
    for (const Wall* take : chosen) {
        const Wall& w = *take;
        for (int i = 0; i < kMirrors; ++i)
            if (mirror_[i].strength > 0.0f && same(mirror_[i].plane, w.plane)) { of[i] = &w; mirror_[i].live = true; }
    }
    for (const Wall* take : chosen) {
        const Wall& w = *take;
        if (std::find(of, of + kMirrors, &w) != of + kMirrors) continue;
        for (int i = 0; i < kMirrors; ++i)
            if (!mirror_[i].live && mirror_[i].strength <= 0.0f) {
                mirror_[i].plane = w.plane;
                mirror_[i].extent = w.extent;
                mirror_[i].spread = 0.0f;
                mirror_[i].live = true;
                of[i] = &w;
                break;
            }
    }
    // One whose wall has lost its place is drawn on while it fades.
    for (int i = 0; i < kMirrors; ++i) {
        if (of[i] || mirror_[i].strength <= 0.0f) continue;
        for (const Wall& w : walls) if (same(mirror_[i].plane, w.plane)) of[i] = &w;
    }

    if (tell) {   // (which wall takes a mirror and which gives it up, and how it was seen then)
        static bool had[kMirrors] = {};
        static int frames = 0;
        ++frames;
        for (int i = 0; i < kMirrors; ++i) {
            if (mirror_[i].live == had[i]) continue;
            had[i] = mirror_[i].live;
            const Vec4& pl = mirror_[i].plane;
            const Wall* w = of[i];
            logMessage("mirror %d %s at frame %d: plane %.3f %.3f %.3f %.1f, eye %.2f m before it, %d rays, score %.2f, %.1f x %.1f of 28 x 16, material %d facade %d%s", i, mirror_[i].live ? "TAKEN" : "given up", frames,
                       static_cast<double>(pl.x), static_cast<double>(pl.y), static_cast<double>(pl.z), static_cast<double>(pl.w), static_cast<double>(dot(Vec3{pl.x, pl.y, pl.z}, cameraPos_) + pl.w),
                       w ? w->rays : 0, w ? static_cast<double>(w->score) : 0.0, w ? static_cast<double>(w->x1 - w->x0) : 0.0, w ? static_cast<double>(w->y1 - w->y0) : 0.0, w ? w->material : -1, w ? w->facade : -1, w && w->solid ? ", a many-sided one's" : "");
        }
    }

    auto terraceCells = [&](float spread) { return spread < 0.3f ? 0 : std::clamp(static_cast<int>(std::ceil(spread / 80.0f / tw * kAcross)), 1, 4); };
    lap(0);
    const Mat4 projection = mat4Perspective(fovY, aspect, nearPlane_, kFarPlane);
    const Mat4 view = mat4View(basis, cameraPos_);
    const Vec3 savedPos = cameraPos_;
    const bool savedInk = ink_;
    const world::MassSet* savedOwn = ownVehicle_;
    struct Pass {
        ViewSetup setup;
        int mirror = -1, dome = -1, side = 0;
        int x = 0, y = 0, w = 0, h = 0;   // the part of the layer that is drawn
        int viewW = 0, viewH = 0;
    };
    std::vector<Pass> passes;
    std::vector<Frustum> frusta;
    int layers = 0;
    for (int i = 0; i < kMirrors; ++i) if (of[i]) layers = i + 1;
    if (layers > 0 && !ensureMirrorLayers(layers)) for (Mirror& m : mirror_) m.strength = 0.0f;
    for (int i = 0; i < kMirrors; ++i) {
        Mirror& m = mirror_[i];
        const bool begins = m.strength <= 0.0f;
        m.strength = clampf(m.strength + (m.live ? dt : -dt) * 3.0f, 0.0f, 1.0f);
        if (!of[i] || m.strength <= 0.0f || mirrorTex_ == 0) {
            m.strength = 0.0f;
            continue;
        }
        const Vec3 n{m.plane.x, m.plane.y, m.plane.z};
        const float d = m.plane.w;
        const float over = dot(n, savedPos) + d;
        if (over < 0.02f) { m.strength = 0.0f; continue; }
        // The eye and the view turned over in the wall: a point of the wall lies at the same pixel in both, so the picture is looked up there, unscaled.
        Mat4 flip = mat4Identity();
        const float nv[3] = {n.x, n.y, n.z};
        for (int c = 0; c < 3; ++c)
            for (int r = 0; r < 3; ++r) flip.m[c * 4 + r] = (c == r ? 1.0f : 0.0f) - 2.0f * nv[r] * nv[c];
        for (int r = 0; r < 3; ++r) flip.m[12 + r] = -2.0f * d * nv[r];
        Pass pass;
        pass.mirror = i;
        ViewSetup& setup = pass.setup;
        setup.view = view * flip;
        setup.projection = projection;
        setup.eye = savedPos - n * (2.0f * over);
        setup.cameraBasis = basis;
        Mat4 turn = setup.view;
        turn.m[12] = turn.m[13] = turn.m[14] = 0.0f;
        m.viewProjRel = projection * turn;
        m.eye = setup.eye;
        // Only the part of the picture the wall takes, a ray's step over: culled and drawn no further.
        const Wall& w = *of[i];
        m.extent = Vec4{std::min(m.extent.x, w.extent.x), std::max(m.extent.y, w.extent.y), std::min(m.extent.z, w.extent.z), std::max(m.extent.w, w.extent.w)};
        // (and as much more as its terraces look beside their own place: mass.frag mirrored)
        m.spread = std::max(m.spread, w.spread);   // (kept: a few pixels of a terrace come and go between the rays)
        const float more = static_cast<float>(terraceCells(m.spread));
        const float u0 = clampf((w.x0 - 1.0f - more) / kAcross, 0.0f, 0.96f), u1 = clampf((w.x1 + 2.0f + more) / kAcross, u0 + 0.04f, 1.0f);
        const float v0 = clampf((w.y0 - 1.0f - more) / kUp, 0.0f, 0.93f), v1 = clampf((w.y1 + 2.0f + more) / kUp, v0 + 0.07f, 1.0f);
        m.rect = Vec4{u0, v0, u1, v1};
        Mat4 crop = mat4Identity();
        crop.m[0] = 1.0f / (u1 - u0);
        crop.m[5] = 1.0f / (v1 - v0);
        crop.m[12] = -(u0 + u1 - 1.0f) / (u1 - u0);
        crop.m[13] = -(v0 + v1 - 1.0f) / (v1 - v0);
        Frustum f;
        f.fromViewProj(crop * projection * setup.view);
        f.plane[4] = m.plane;
        m.drawn = true;
        // Whole within the first distance, at half the size beyond it (a little to spare, so that it does not go to and fro on the line).
        m.scale = w.dist < reflectFull_ * (!begins && m.scale > 0.75f ? 1.05f : 1.0f) ? 1.0f : 0.5f;
        pass.viewW = std::max(1, static_cast<int>(static_cast<float>(targetWidth_) * m.scale));
        pass.viewH = std::max(1, static_cast<int>(static_cast<float>(targetHeight_) * m.scale));
        pass.x = static_cast<int>(u0 * static_cast<float>(pass.viewW));
        pass.y = static_cast<int>(v0 * static_cast<float>(pass.viewH));
        pass.w = static_cast<int>(std::ceil(u1 * static_cast<float>(pass.viewW))) - pass.x;
        pass.h = static_cast<int>(std::ceil(v1 * static_cast<float>(pass.viewH))) - pass.y;
        passes.push_back(pass);
        frusta.push_back(f);
    }
    // The domes' cubes: a few sides a frame, the domes in turn; one that is new comes in when all six of its sides are there.
    {
        static const int sidesAFrame = std::getenv("MC_DOME_SIDES") ? std::atoi(std::getenv("MC_DOME_SIDES")) : 2;   // (development)
        bool any = false;
        for (const Dome& d : dome_) any = any || d.live;
        if (any && !ensureDomeLayers()) for (Dome& d : dome_) d.live = false, d.strength = 0.0f, d.filled = 0;
        for (int i = 0; i < kDomes; ++i) {
            Dome& d = dome_[i];
            d.strength = d.filled == 63 || !d.live ? clampf(d.strength + (d.live ? dt : -dt) * 3.0f, 0.0f, 1.0f) : d.strength;
            if (!d.live && d.strength <= 0.0f) d.filled = 0;   // (gone: its place is free)
        }
        static int turn = 0;
        for (int k = 0; k < sidesAFrame && any; ++k) {
            int i = -1;
            for (int t = 0; t < kDomes && i < 0; ++t) {
                const int c = (turn + 1 + t) % kDomes;
                if (dome_[c].live && domeOf[c]) i = c;
            }
            if (i < 0) break;
            turn = i;
            Dome& d = dome_[i];
            const int side = d.next;
            d.next = (d.next + 1) % 6;
            static constexpr Vec3 kAhead[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
            const Vec3 ahead = kAhead[side], up = side == 2 || side == 3 ? Vec3{0.0f, 0.0f, 1.0f} : Vec3{0.0f, 1.0f, 0.0f};
            Pass pass;
            pass.dome = i;
            pass.side = side;
            const Vec3 c = d.centre();
            // (nearer than this is the dome itself; under it, the roof of the drum it stands on)
            const float close = side == 3 ? c.y - d.foot.y + 1.0f : side == 2 ? std::max(d.height * 0.5f, 1.0f) : d.radius * 0.95f;
            pass.setup.cameraBasis = Basis{cross(ahead, up), up, ahead * -1.0f};
            pass.setup.view = mat4View(pass.setup.cameraBasis, c);
            pass.setup.projection = mat4Perspective(2.0f * std::atan(1.02f), 1.0f, close, kFarPlane);
            pass.setup.eye = c;
            const bool half = domeOf[i]->dist > reflectFull_;
            d.halves = half ? d.halves | (1 << side) : d.halves & ~(1 << side);
            d.filled |= 1 << side;
            pass.w = pass.h = pass.viewW = pass.viewH = half ? kDomeSize / 2 : kDomeSize;
            Frustum f;
            f.fromViewProj(pass.setup.projection * pass.setup.view);
            passes.push_back(pass);
            frusta.push_back(f);
        }
    }
    const int drawing = static_cast<int>(passes.size());
    // What they show is gathered and sent once, for all: what is in the one or the other, its distances judged from the eye itself (the way by the
    // wall is the longer one).
    if (drawing > 0) {
        world::VehicleLod lod{&frusta[0], drawing > 1 ? &frusta[1] : nullptr, vehicleLod_};
        lod.seconds = drawing - 1;
        lod.pixelAngle = 2.0f * th / static_cast<float>(std::max(targetHeight_, 1));
        lod.gpuCopies = true;
        city.collectVisible(frusta[0], savedPos, viewScale * 0.6f, lod, visible_);
        lap(1);
        ownVehicle_ = nullptr;
        for (const world::MassSet* extra : {savedOwn ? savedOwn : mirrorVehicle_, gameObjects_}) {
            if (!extra) continue;
            for (int tier = 0; tier < world::kTierCount; ++tier)
                for (int shape = 0; shape < gfx::kShapeCount; ++shape) {
                    const auto& bucket = extra->bucket[tier][shape];
                    visible_.instances[shape].insert(visible_.instances[shape].end(), bucket.begin(), bucket.end());
                }
        }
        if (arena_[0].ok()) {
            int budget = 2;   // (what stands behind the viewer gets its copy on the GPU too: the glass ahead shows it every frame)
            for (const world::UploadRef& up : visible_.toUpload) {
                if (budget-- <= 0) break;
                makeResident(up);
            }
        }
        pxCull_ = 0.0f;
        // The small pieces of the chunks round about: one chunk's a frame gets its cells; those not wanted for a few seconds go.
        ++mirrorFrame_;
        if (arena_[0].ok()) {
            for (const world::ResidentRef& r : visible_.resident) {
                if (r.half <= 0.0f || r.maxTier < 2 || r.dist >= 700.0f || detailCellsOf(r, false)) continue;
                detailCellsOf(r, true);
                break;
            }
            for (std::size_t i = 0; i < detailCells_.size();) {
                if (mirrorFrame_ - detailCells_[i]->used > 300) detailCells_.erase(detailCells_.begin() + static_cast<std::ptrdiff_t>(i));
                else ++i;
            }
        }
        listsInBlocks_ = arena_[0].ok();
        uploadInstances();
        lap(2);
        if (tell) for (int s = 0; s < gfx::kShapeCount; ++s) shapes[s] = visible_.instances[s].size();
    }
    const int fullW = targetWidth_, fullH = targetHeight_;
    // Each two to four times smaller and brought up with FidelityFX (the setting).
    const bool small = drawing > 0 && settings_.fsr != 0 && easuProgram_.valid() && rcasProgram_.valid() && ensureMirrorSmall();
    const int times = settings_.fsr_reflections + 2;   // how many times smaller, each way
    for (int k = 0; k < drawing; ++k) {
        const Pass& made = passes[static_cast<std::size_t>(k)];
        Pass pass = made;
        if (small) {
            pass.viewW = (made.viewW + times - 1) / times;
            pass.viewH = (made.viewH + times - 1) / times;
            const float sx = static_cast<float>(pass.viewW) / static_cast<float>(made.viewW), sy = static_cast<float>(pass.viewH) / static_cast<float>(made.viewH);
            // (two pixels more all round: the upscaling looks that far)
            pass.x = std::max(0, static_cast<int>(static_cast<float>(made.x) * sx) - 2);
            pass.y = std::max(0, static_cast<int>(static_cast<float>(made.y) * sy) - 2);
            pass.w = std::min(pass.viewW, static_cast<int>(std::ceil(static_cast<float>(made.x + made.w) * sx)) + 2) - pass.x;
            pass.h = std::min(pass.viewH, static_cast<int>(std::ceil(static_cast<float>(made.y + made.h) * sy)) + 2) - pass.y;
        }
        const ViewSetup& setup = pass.setup;
        static const bool whole = std::getenv("MC_MIRROR_WHOLE") != nullptr;   // (development: every chunk in every picture, to compare)
        if (arena_[0].ok()) buildResidentCommands(whole ? nullptr : &frusta[static_cast<std::size_t>(k)], setup.eye, 2.0f / (setup.projection.m[5] * static_cast<float>(pass.viewH)));   // (each picture only the chunks that stand in it)
        if (listsInBlocks_) cullLists(frusta[static_cast<std::size_t>(k)]);
        if (tell && every % 60 == 59)   // (what each picture holds)
            logMessage("mirror picture %d: wall at %.0f m, %d x %d; %zu masses drawn, %zu commands of the lists", k, static_cast<double>(pass.mirror >= 0 && of[pass.mirror] ? of[pass.mirror]->dist : 0.0f), pass.w, pass.h, residentDrawn_, listCmds_.size());
        lap(5);
        cameraPos_ = setup.eye;
        ink_ = false;
        mirrorPass_ = true;
        mirrorView_ = &frusta[static_cast<std::size_t>(k)];
        if (pass.mirror >= 0) {
            const Vec4& p = mirror_[pass.mirror].plane;
            clipPlane_ = Vec4{p.x, p.y, p.z, p.w - 0.05f};
            glBindFramebuffer(GL_FRAMEBUFFER, mirrorFbo_);
            glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, mirrorTex_, 0, pass.mirror);
        } else {
            clipPlane_ = Vec4{0.0f, 0.0f, 0.0f, 1.0f};
            glBindFramebuffer(GL_FRAMEBUFFER, domeFbo_);
            glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, domeTex_, 0, pass.dome * 6 + pass.side);
        }
        if (small) glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, mirrorSmall_, 0);
        glEnable(GL_SCISSOR_TEST);
        targetWidth_ = pass.viewW;
        targetHeight_ = pass.viewH;
        glViewport(0, 0, targetWidth_, targetHeight_);
        glScissor(pass.x, pass.y, pass.w, pass.h);
        const Vec3 air = sky_.fogColour + sky_.smokeColour * 0.6f;
        glDepthMask(GL_TRUE);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        static const bool unmasked = std::getenv("MC_MIRROR_UNMASKED") != nullptr;   // (development: the whole of each picture, to compare)
        if (pass.mirror >= 0 && of[pass.mirror] && !unmasked) {
            // Only where the wall is in view, a ray's step over: the rest of the picture is shut by a depth nothing passes, and left empty (alpha 0: the
            // glass there keeps its dull sheen, mass.frag mirrored).
            glClearColor(air.x, air.y, air.z, 0.0f);
            glClearDepth(0.0);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            glClearDepth(1.0);
            const std::uint32_t* met = of[pass.mirror]->cells;
            std::uint32_t open[kUp];
            for (int y = 0; y < kUp; ++y) {
                const std::uint32_t about = met[y] | (y > 0 ? met[y - 1] : 0u) | (y + 1 < kUp ? met[y + 1] : 0u);
                open[y] = (about | (about << 1) | (about >> 1)) & ((1u << kAcross) - 1u);
            }
            for (int step = terraceCells(mirror_[pass.mirror].spread); step > 0; --step) {
                std::uint32_t had[kUp];
                std::copy(open, open + kUp, had);
                for (int y = 0; y < kUp; ++y) {
                    const std::uint32_t about = had[y] | (y > 0 ? had[y - 1] : 0u) | (y + 1 < kUp ? had[y + 1] : 0u);
                    open[y] = (about | (about << 1) | (about >> 1)) & ((1u << kAcross) - 1u);
                }
            }
            auto px = [&](int c) { return static_cast<int>(static_cast<float>(c) / kAcross * static_cast<float>(pass.viewW)); };
            auto py = [&](int c) { return static_cast<int>(static_cast<float>(c) / kUp * static_cast<float>(pass.viewH)); };
            for (int y = 0; y < kUp; ++y) {
                int rows = 1;
                while (y + rows < kUp && open[y + rows] == open[y]) ++rows;
                for (int x = 0; x < kAcross; ++x) {
                    if (!(open[y] >> x & 1u)) continue;
                    int end = x;
                    while (end < kAcross && (open[y] >> end & 1u)) ++end;
                    const int ax = std::max(px(x), pass.x), bx = std::min(px(end), pass.x + pass.w), ay = std::max(py(y), pass.y), by = std::min(py(y + rows), pass.y + pass.h);
                    if (bx > ax && by > ay) {
                        glScissor(ax, ay, bx - ax, by - ay);
                        glClear(GL_DEPTH_BUFFER_BIT);
                    }
                    x = end;
                }
                y += rows - 1;
            }
            glScissor(pass.x, pass.y, pass.w, pass.h);
        } else {
            glClearColor(air.x, air.y, air.z, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        }
        lap(6);
        glFrontFace(pass.mirror >= 0 ? GL_CW : GL_CCW);   // (turned over, every face runs the other way round)
        glEnable(kClipDistance0);
        drawWorld(setup, city);
        glDisable(kClipDistance0);
        glFrontFace(GL_CCW);
        lap(3);
        drawLightSprites(setup);
        glDisable(GL_SCISSOR_TEST);
        if (small) {
            const int within[4] = {made.x, made.y, made.w, made.h};
            if (made.mirror >= 0) upscaleMirror(mirrorFbo_, mirrorTex_, made.mirror, pass.viewW, pass.viewH, made.viewW, made.viewH, within);
            else upscaleMirror(domeFbo_, domeTex_, made.dome * 6 + made.side, pass.viewW, pass.viewH, made.viewW, made.viewH, within);
        }
        lap(7);
        lap(4);
        mirrorPass_ = false;
        mirrorView_ = nullptr;
        targetWidth_ = fullW;
        targetHeight_ = fullH;
        clipPlane_ = Vec4{0.0f, 0.0f, 0.0f, 1.0f};
    }
    listsInBlocks_ = false;
    if (drawing > 0) {
        for (auto& row : residentRange_) for (ResidentRange& r : row) r = ResidentRange{};
        for (bool& u : residentUsed_) u = false;
        residentDrawn_ = 0;
    }
    cameraPos_ = savedPos;
    ink_ = savedInk;
    ownVehicle_ = savedOwn;

    if (tell && ++every % 60 == 0) {
        int whole = 0, halved = 0, domes = 0;
        for (const Mirror& m : mirror_) if (m.drawn) ++(m.scale > 0.75f ? whole : halved);
        for (const Dome& d : dome_) if (d.strength > 0.0f) ++domes;
        logMessage("mirrors: %d buildings; %d walls whole, %d at half the size, %d domes; %d pictures this frame (at most %d), %d layers", buildings, whole, halved, domes, drawing, mirrorBudget_, mirrorLayers_);
        logMessage("mirrors: %zu walls in reach; %d %.2f, %d %.2f; ms a frame - rays %.2f, gather %.2f, upload %.2f, draw calls %.2f, gpu %.2f; %zu instances, %zu on the gpu; frame gpu %.2f, scale %.2f", walls.size(),
                   of[0] ? of[0]->rays : 0, static_cast<double>(mirror_[0].strength), of[1] ? of[1]->rays : 0, static_cast<double>(mirror_[1].strength), spent[0] / 60, spent[1] / 60, spent[2] / 60,
                   spent[3] / 60, spent[4] / 60, visible_.massCount, visible_.resident.size(), static_cast<double>(gpuMilliseconds()), static_cast<double>(renderScale_));
        logMessage("mirrors: of the draw calls - commands %.2f, clearing %.2f, lights and upscaling %.2f; main thread ms, the last frame: camera screen %.2f, gather %.2f, upload %.2f, displays %.2f, near search %.2f", spent[5] / 60, spent[6] / 60, spent[7] / 60,
                   static_cast<double>(cpuMs_[0]), static_cast<double>(cpuMs_[1]), static_cast<double>(cpuMs_[2]), static_cast<double>(cpuMs_[3]), static_cast<double>(nearMs_));
        for (double& s : spent) s = 0.0;
        if (every % 240 == 0) for (int s = 0; s < gfx::kShapeCount; ++s) if (shapes[s] > 3000) logMessage("mirrors: shape %d %zu", s, shapes[s]);
    }
}

