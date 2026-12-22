#include "game/glass.hpp"

#include <algorithm>
#include <cmath>

namespace mc::game::glass {

namespace {

constexpr float kPi = 3.14159265f;

// The speeds are the game's calibration, not glass science.
const Material kMaterials[kTypes] = {
    // name              spider cracked white   width   length density whitening
    {"window",          {10.0f, 30.0f, 60.0f},  0.011f, 1.0f, 1.0f, 0.85f},
    {"skyscraper",      {20.0f, 50.0f, 100.0f}, 0.019f, 1.2f, 0.9f, 0.80f},
    {"facade",          {15.0f, 40.0f, 80.0f},  0.014f, 1.45f, 0.85f, 0.82f},
    {"entrance",        {20.0f, 50.0f, 90.0f},  0.017f, 0.85f, 1.3f, 0.85f},
    {"armored",         {40.0f, 100.0f, 160.0f}, 0.012f, 0.7f, 1.25f, 1.0f},
};

struct Rng {
    std::uint32_t s;
    float next() {   // 0..1
        s = s * 1664525u + 1013904223u;
        std::uint32_t x = s ^ (s >> 16);
        x *= 0x7feb352du;
        x ^= x >> 15;
        return static_cast<float>(x & 0xffffffu) / 16777216.0f;
    }
    float range(float a, float b) { return a + (b - a) * next(); }
    int count(float a, float b) { return static_cast<int>(range(a, b) + 0.5f); }
};

// Where segment p-q first crosses a segment of an earlier blow: a crack stops at a crack already there.
bool stopAt(const std::vector<Segment>& old, std::size_t n, float px, float py, float& qx, float& qy) {
    float best = 2.0f;
    for (std::size_t i = 0; i < n; ++i) {
        const Segment& s = old[i];
        if (s.width < 0.005f) continue;
        const float rx = qx - px, ry = qy - py, ux = s.bx - s.ax, uy = s.by - s.ay;
        const float den = rx * uy - ry * ux;
        if (std::fabs(den) < 1e-9f) continue;
        const float t = ((s.ax - px) * uy - (s.ay - py) * ux) / den;
        const float k = ((s.ax - px) * ry - (s.ay - py) * rx) / den;
        if (t > 0.02f && t < best && k >= 0.0f && k <= 1.0f) best = t;
    }
    if (best > 1.0f) return false;
    qx = px + (qx - px) * best;
    qy = py + (qy - py) * best;
    return true;
}

// One blow's cracks: radials of uneven length in kinked pieces, branches off them, broken rings between neighbours.
void oneBlow(const Record& r, int index, std::vector<Segment>& out) {
    const Blow& b = r.blows[static_cast<std::size_t>(index)];
    const Material& m = material(r.type);
    const int state = stateOf(r.type, b.severity);
    if (state == kWhole) return;
    Rng rng{r.seed + static_cast<std::uint32_t>(index) * 7919u};
    const float lo = m.speed[state - 1];
    const float hi = state < 3 ? m.speed[state] : m.speed[2] * 1.5f;
    const float k = std::clamp((b.severity - lo) / (hi - lo), 0.0f, 1.0f);   // how far into the state
    const float reach = (state == kSpider ? 0.45f + 0.55f * k : state == kCracked ? 2.5f + 1.3f * k : 4.2f + 1.4f * k) * m.length;
    int radials = state == kSpider ? rng.count(5.0f, 12.0f) : state == kCracked ? rng.count(12.0f, 22.0f) : rng.count(22.0f, 30.0f);
    radials = std::max(5, static_cast<int>(static_cast<float>(radials) * m.density));
    const float glance = std::min(1.0f, std::sqrt(b.gx * b.gx + b.gy * b.gy));
    const float way = std::atan2(b.gy, b.gx);
    const std::size_t older = out.size();
    const float width = m.width * (state == kSpider ? 0.75f : 1.0f);

    auto add = [&](float ax, float ay, float bx, float by, float w, float bright) { out.push_back({ax, ay, bx, by, w, bright, index}); };

    struct Ray {
        std::vector<float> x, y, rad;
    };
    std::vector<Ray> rays(static_cast<std::size_t>(radials));
    const float turn = rng.range(0.0f, 2.0f * kPi);
    for (int i = 0; i < radials; ++i) {
        float a = turn + (static_cast<float>(i) + rng.range(-0.38f, 0.38f)) * 2.0f * kPi / static_cast<float>(radials);
        const float along = std::cos(a - way);
        const float len = reach * rng.range(0.35f, 1.0f) * (1.0f + glance * (1.1f * along * along - 0.45f) + glance * 0.35f * along);
        const float step = std::max(0.07f, len / rng.range(5.0f, 9.0f));
        Ray& ray = rays[static_cast<std::size_t>(i)];
        float x = b.du, y = b.dv, run = 0.0f, dir = a;
        ray.x.push_back(x);
        ray.y.push_back(y);
        ray.rad.push_back(0.0f);
        while (run < len) {
            const float l = std::min(step * rng.range(0.6f, 1.4f), len - run + 0.01f);
            dir += (a - dir) * 0.6f + rng.range(-0.22f, 0.22f);
            float nx = x + std::cos(dir) * l, ny = y + std::sin(dir) * l;
            const bool met = stopAt(out, older, x, y, nx, ny);
            const float taper = (1.0f - 0.6f * run / len) * (state == kSpider ? 1.0f : 1.9f);
            add(x, y, nx, ny, width * taper, 1.0f - 0.35f * run / len);
            // A branch, leaving at an angle and dying out.
            if (run > 0.1f * len && rng.next() < (state == kSpider ? 0.28f : 0.34f)) {
                const float ba = dir + (rng.next() < 0.5f ? -1.0f : 1.0f) * rng.range(0.35f, 0.9f);
                float bx = nx, by = ny, bd = ba;
                const int parts = rng.count(1.0f, 3.0f);
                for (int j = 0; j < parts; ++j) {
                    const float bl = l * rng.range(0.4f, 0.9f);
                    bd += rng.range(-0.25f, 0.25f);
                    float cx = bx + std::cos(bd) * bl, cy = by + std::sin(bd) * bl;
                    const bool hit = stopAt(out, older, bx, by, cx, cy);
                    add(bx, by, cx, cy, width * 0.45f * taper, 0.7f);
                    bx = cx;
                    by = cy;
                    if (hit) break;
                }
            }
            x = nx;
            y = ny;
            run += l;
            ray.x.push_back(x);
            ray.y.push_back(y);
            ray.rad.push_back(std::hypot(x - b.du, y - b.dv));
            if (met) break;
        }
    }

    // Rings: chords from one radial to the next, wider apart further out, many left out.
    const int rings = state == kSpider ? rng.count(1.0f, 2.0f) : state == kCracked ? rng.count(4.0f, 6.0f) : rng.count(7.0f, 9.0f);
    auto at = [](const Ray& ray, float rad, float& x, float& y) {
        for (std::size_t i = 1; i < ray.rad.size(); ++i) {
            if (ray.rad[i] >= rad) {
                const float t = (rad - ray.rad[i - 1]) / std::max(1e-4f, ray.rad[i] - ray.rad[i - 1]);
                x = ray.x[i - 1] + (ray.x[i] - ray.x[i - 1]) * t;
                y = ray.y[i - 1] + (ray.y[i] - ray.y[i - 1]) * t;
                return true;
            }
        }
        return false;
    };
    for (int ring = 1; ring <= rings; ++ring) {
        const float f = static_cast<float>(ring) / static_cast<float>(rings + 1);
        const float base = reach * 0.65f * f * f + reach * 0.06f;
        for (int i = 0; i < radials; ++i) {
            if (rng.next() < 0.18f + 0.45f * f) continue;
            float x0, y0, x1, y1;
            if (!at(rays[static_cast<std::size_t>(i)], base * rng.range(0.82f, 1.18f), x0, y0)) continue;
            if (!at(rays[static_cast<std::size_t>((i + 1) % radials)], base * rng.range(0.82f, 1.18f), x1, y1)) continue;
            add(x0, y0, x1, y1, width * 0.5f, 0.75f);
        }
    }

    // Armoured glass breaks in its layers: a second, finer set inside, offset, seen through the first.
    if (r.type == kArmored) {
        for (int i = 0; i < radials * 3; ++i) {
            const float a = rng.range(0.0f, 2.0f * kPi), rr = reach * 0.55f * rng.next();
            const float x = b.du + 0.04f + std::cos(a) * rr, y = b.dv - 0.05f + std::sin(a) * rr;
            const float d = a + rng.range(-1.6f, 1.6f), l = reach * rng.range(0.05f, 0.14f);
            add(x, y, x + std::cos(d) * l, y + std::sin(d) * l, width * 0.35f, 0.45f);
        }
    }
}

float hash2(int x, int y, std::uint32_t seed) {
    std::uint32_t h = static_cast<std::uint32_t>(x) * 374761393u + static_cast<std::uint32_t>(y) * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<float>((h ^ (h >> 16)) & 0xffffffu) / 16777216.0f;
}

// Scattered points of spacing `s`: how near this point is to a border between two of them (m), and that fragment's own number.
void fragments(float x, float y, float s, std::uint32_t seed, float& edge, float& id) {
    const float qx = x / s, qy = y / s;
    const int cx = static_cast<int>(std::floor(qx)), cy = static_cast<int>(std::floor(qy));
    float d1 = 81.0f, d2 = 81.0f;
    for (int j = -1; j <= 1; ++j) {
        for (int i = -1; i <= 1; ++i) {
            const float dx = static_cast<float>(cx + i) + hash2(cx + i, cy + j, seed) - qx;
            const float dy = static_cast<float>(cy + j) + hash2(cx + i, cy + j, seed + 1u) - qy;
            const float d = dx * dx + dy * dy;
            if (d < d1) {
                d2 = d1;
                d1 = d;
                id = hash2(cx + i, cy + j, seed + 2u);
            } else if (d < d2) {
                d2 = d;
            }
        }
    }
    edge = (std::sqrt(d2) - std::sqrt(d1)) * s * 0.5f;
}

float smooth(float a, float b, float x) {
    const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

}  // namespace

const Material& material(int type) { return kMaterials[std::clamp(type, 0, static_cast<int>(kTypes) - 1)]; }

float severityOf(float energy) { return std::sqrt(std::max(0.0f, energy) * 2.0f / kReferenceMass) * 3.6f; }

int stateOf(int type, float severity) {
    const Material& m = material(type);
    return severity >= m.speed[2] ? kShattered : severity >= m.speed[1] ? kCracked : severity >= m.speed[0] ? kSpider : kWhole;
}

float energyOf(float severity) {
    const float v = severity / 3.6f;
    return 0.5f * kReferenceMass * v * v;
}

float halfExtent(int state) { return state >= kShattered ? 6.0f : state == kCracked ? 4.2f : 1.5f; }

float spread(int state) { return state >= kShattered ? 4.0f : state == kCracked ? 1.8f : 0.0f; }

Strike Book::strike(const float pos[3], const float normal[3], int type, float massKg, const float velocity[3], double time) {
    const float vn = -(velocity[0] * normal[0] + velocity[1] * normal[1] + velocity[2] * normal[2]);   // into the glass
    if (vn < 1.0f) return {};
    const float v2 = velocity[0] * velocity[0] + velocity[1] * velocity[1] + velocity[2] * velocity[2];
    const float vt2 = std::max(0.0f, v2 - vn * vn);
    // The wall does not give: the striker's own mass. Sliding along it counts a little.
    return hit(pos, normal, type, 0.5f * massKg * (vn * vn + 0.04f * vt2), velocity, time, true);
}

Strike Book::hit(const float pos[3], const float normal[3], int type, float energy, const float velocity[3], double time, bool contact) {
    const float v2 = velocity[0] * velocity[0] + velocity[1] * velocity[1] + velocity[2] * velocity[2];
    // The wall's own axes: t along it, up.
    const float th = std::hypot(normal[0], normal[2]);
    if (th < 0.3f) return {};
    const float tx = normal[2] / th, tz = -normal[0] / th;

    Record* at = nullptr;
    Blow where;
    for (Record& r : records) {
        const float dx = pos[0] - r.pos[0], dy = pos[1] - r.pos[1], dz = pos[2] - r.pos[2];
        const float dot = normal[0] * r.normal[0] + normal[1] * r.normal[1] + normal[2] * r.normal[2];
        const float off = dx * r.normal[0] + dy * r.normal[1] + dz * r.normal[2];
        const float du = dx * tx + dz * tz;
        if (dot > 0.9f && std::fabs(off) < 1.0f && std::hypot(du, dy) < 2.5f) {
            at = &r;
            where.du = du;
            where.dv = dy;
            break;
        }
    }
    if (!at) {
        if (severityOf(energy) < material(type).speed[0] * 0.5f) return {};   // (a touch leaves nothing)
        if (records.size() >= static_cast<std::size_t>(kMaxRecords)) records.erase(records.begin());
        records.emplace_back();
        at = &records.back();
        at->id = nextId++;
        at->seed = at->id * 2654435761u;
        for (int i = 0; i < 3; ++i) {
            at->pos[i] = pos[i];
            at->normal[i] = normal[i];
        }
        at->type = std::clamp(type, 0, static_cast<int>(kTypes) - 1);
    }

    const int before = stateOf(at->type, severityOf(at->energy));
    const bool sameBlow = contact && time - at->lastTime < 0.5 && time >= at->lastTime;
    at->lastTime = time;
    if (sameBlow) {
        if (energy <= at->lastEnergy) return {static_cast<int>(at - records.data()), before, before};
        at->energy += energy - at->lastEnergy;
    } else {
        at->energy += energy * (1.0f + 0.25f * static_cast<float>(before));   // cracked glass gives way sooner
    }
    at->lastEnergy = energy;
    const float speed = std::sqrt(v2);
    where.gx = speed > 0.1f ? (velocity[0] * tx + velocity[2] * tz) / speed : 0.0f;
    where.gy = speed > 0.1f ? velocity[1] / speed : 0.0f;
    where.severity = severityOf(at->energy);
    const int after = stateOf(at->type, where.severity);
    if (after != kWhole) {
        if (sameBlow && !at->blows.empty()) {
            at->blows.back().severity = where.severity;
        } else if (at->blows.size() < static_cast<std::size_t>(kMaxImpacts)) {
            at->blows.push_back(where);
        } else {
            at->blows.back().severity = where.severity;
        }
        ++at->version;
    }
    return {static_cast<int>(at - records.data()), before, after};
}

void fractures(const Record& r, std::vector<Segment>& out) {
    out.clear();
    for (int i = 0; i < static_cast<int>(r.blows.size()); ++i) oneBlow(r, i, out);
}

void raster(const Record& r, std::vector<std::uint8_t>& rgba) {
    constexpr int N = kTileSize;
    const int state = stateOf(r.type, severityOf(r.energy));
    const float half = halfExtent(state), px = 2.0f * half / static_cast<float>(N);
    const Material& m = material(r.type);
    std::vector<float> lit(N * N, 0.0f), dark(N * N, 0.0f);
    std::vector<Segment> segments;
    fractures(r, segments);
    auto draw = [&](std::vector<float>& into, const Segment& s, float shift, float widen, float level) {
        const float w = std::max(s.width * widen, px * 0.9f) * 0.5f;
        const float fade = std::min(1.0f, s.width / (px * 0.7f));   // finer than a texel: fainter, not fatter
        const float ax = s.ax + shift, ay = s.ay - shift, bx = s.bx + shift, by = s.by - shift;
        const int x0 = std::max(0, static_cast<int>((std::min(ax, bx) - w - px + half) / px));
        const int x1 = std::min(N - 1, static_cast<int>((std::max(ax, bx) + w + px + half) / px));
        const int y0 = std::max(0, static_cast<int>((std::min(ay, by) - w - px + half) / px));
        const int y1 = std::min(N - 1, static_cast<int>((std::max(ay, by) + w + px + half) / px));
        const float dx = bx - ax, dy = by - ay, l2 = std::max(1e-8f, dx * dx + dy * dy);
        for (int y = y0; y <= y1; ++y) {
            const float fy = (static_cast<float>(y) + 0.5f) * px - half;
            for (int x = x0; x <= x1; ++x) {
                const float fx = (static_cast<float>(x) + 0.5f) * px - half;
                const float t = std::clamp(((fx - ax) * dx + (fy - ay) * dy) / l2, 0.0f, 1.0f);
                const float d = std::hypot(fx - ax - dx * t, fy - ay - dy * t);
                const float c = std::clamp((w - d) / px + 0.5f, 0.0f, 1.0f) * level * fade;
                float& v = into[static_cast<std::size_t>(y * N + x)];
                v = std::max(v, c);
            }
        }
    };
    for (const Segment& s : segments) {
        draw(lit, s, 0.0f, 1.0f, s.bright);
        draw(dark, s, s.width * 0.9f, 1.3f, s.bright * 0.8f);
    }

    rgba.assign(static_cast<std::size_t>(N) * N * 4, 0);
    for (int y = 0; y < N; ++y) {
        const float fy = (static_cast<float>(y) + 0.5f) * px - half;
        for (int x = 0; x < N; ++x) {
            const float fx = (static_cast<float>(x) + 0.5f) * px - half;
            const std::size_t i = static_cast<std::size_t>(y * N + x);
            float crack = lit[i], white = 0.0f, hole = 0.0f;
            // Round each blow: the crushed spot; once cracked, stress whitening; once shattered, fragments all over.
            float nearest = 1e9f, crush = 0.0f;
            for (const Blow& b : r.blows) {
                const int s = stateOf(r.type, b.severity);
                if (s == kWhole) continue;
                const float d = std::hypot(fx - b.du, fy - b.dv);
                nearest = std::min(nearest, d);
                const float cr = (s == kSpider ? 0.06f : s == kCracked ? 0.22f : 0.55f) * (r.type == kEntrance ? 1.3f : 1.0f);
                crush = std::max(crush, 1.0f - smooth(cr * 0.4f, cr, d));
            }
            if (crush > 0.0f) {
                float edge = 0.0f, id = 0.0f;
                fragments(fx, fy, 0.045f, r.seed + 11u, edge, id);
                white = crush * (0.35f + 0.6f * id);
                crack = std::max(crack, crush * (1.0f - smooth(0.0f, std::max(px, 0.006f), edge)));
            }
            if (state == kCracked && nearest < 1.8f) {
                float edge = 0.0f, id = 0.0f;
                fragments(fx, fy, 0.24f, r.seed + 23u, edge, id);
                const float near = 1.0f - smooth(0.35f, 1.8f, nearest);
                crack = std::max(crack, near * 0.45f * (1.0f - smooth(0.0f, std::max(px, 0.008f), edge)));
                white = std::max(white, near * 0.3f * id);
            }
            if (state == kShattered) {
                float e1 = 0.0f, i1 = 0.0f, e2 = 0.0f, i2 = 0.0f, e3 = 0.0f, i3 = 0.0f;
                fragments(fx, fy, 0.34f, r.seed + 31u, e1, i1);
                fragments(fx, fy, 0.11f, r.seed + 41u, e2, i2);
                fragments(fx, fy, 0.90f, r.seed + 53u, e3, i3);
                const float fine = 1.0f - smooth(0.0f, std::max(px, 0.007f), e2);
                const float coarse = 1.0f - smooth(0.0f, std::max(px * 1.5f, 0.016f), e1);
                crack = std::max({crack, coarse * 0.85f, fine * 0.55f});
                // White from how densely it is broken: uneven, never one flat sheet.
                const float body = 0.40f + 0.22f * i2 + 0.2f * i3 + 0.12f * (i1 - 0.5f) + 0.18f * (1.0f - smooth(0.3f, 3.5f, nearest));
                white = std::max(white, std::clamp(body * m.whitening, 0.0f, 1.0f));
            }
            // Ordinary window glass, shattered, loses its middle; the others stay in the frame.
            if (state == kShattered && r.type == kWindow) {
                float edge = 0.0f, id = 0.0f;
                fragments(fx, fy, 0.3f, r.seed + 61u, edge, id);
                if (nearest < 0.55f + 0.5f * id) hole = 1.0f;
            }
            rgba[i * 4 + 0] = static_cast<std::uint8_t>(std::clamp(crack, 0.0f, 1.0f) * 255.0f);
            rgba[i * 4 + 1] = static_cast<std::uint8_t>(std::clamp(dark[i] * (1.0f - lit[i]), 0.0f, 1.0f) * 255.0f);
            rgba[i * 4 + 2] = static_cast<std::uint8_t>(std::clamp(white, 0.0f, 1.0f) * 255.0f);
            rgba[i * 4 + 3] = static_cast<std::uint8_t>(hole * 255.0f);
        }
    }
}

json::Value Book::toJson() const {
    json::Value arr = json::Value::array();
    for (const Record& r : records) {
        json::Value o = json::Value::object();
        o["id"] = static_cast<double>(r.id);
        o["seed"] = static_cast<double>(r.seed);
        o["x"] = r.pos[0];
        o["y"] = r.pos[1];
        o["z"] = r.pos[2];
        o["nx"] = r.normal[0];
        o["ny"] = r.normal[1];
        o["nz"] = r.normal[2];
        o["type"] = r.type;
        o["energy"] = r.energy;
        json::Value blows = json::Value::array();
        for (const Blow& b : r.blows) {
            json::Value j = json::Value::object();
            j["u"] = b.du;
            j["v"] = b.dv;
            j["gx"] = b.gx;
            j["gy"] = b.gy;
            j["s"] = b.severity;
            blows.push(j);
        }
        o["blows"] = blows;
        arr.push(o);
    }
    return arr;
}

Book Book::fromJson(const json::Value& v) {
    Book book;
    for (const json::Value& o : v.items()) {
        if (book.records.size() >= static_cast<std::size_t>(kMaxRecords)) break;
        Record r;
        r.id = static_cast<std::uint32_t>(o.get("id").asNumber());
        r.seed = static_cast<std::uint32_t>(o.get("seed").asNumber());
        r.pos[0] = o.get("x").asFloat();
        r.pos[1] = o.get("y").asFloat();
        r.pos[2] = o.get("z").asFloat();
        r.normal[0] = o.get("nx").asFloat();
        r.normal[1] = o.get("ny").asFloat();
        r.normal[2] = o.get("nz").asFloat(1.0f);
        r.type = std::clamp(o.get("type").asInt(), 0, static_cast<int>(kTypes) - 1);
        r.energy = o.get("energy").asFloat();
        for (const json::Value& j : o.get("blows").items()) {
            if (r.blows.size() >= static_cast<std::size_t>(kMaxImpacts)) break;
            r.blows.push_back({j.get("u").asFloat(), j.get("v").asFloat(), j.get("gx").asFloat(), j.get("gy").asFloat(), j.get("s").asFloat()});
        }
        r.version = 1;
        book.nextId = std::max(book.nextId, r.id + 1);
        book.records.push_back(std::move(r));
    }
    return book;
}

}  // namespace mc::game::glass
