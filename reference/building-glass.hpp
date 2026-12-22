// Damage to the buildings' glass. A pane is struck: what the blow does goes by its energy (the mass and the speed into the glass), the kind of
// glass, and what the pane has taken already. What is kept is small - where, what glass, how much energy, and each blow - and the cracks are
// made from that again, the same every time (seeded). The shader (shaders/mass.frag) draws them on the panes round the spot.
#pragma once

#include <cstdint>
#include <vector>

#include "core/json.hpp"

namespace mc::game::glass {

enum Type { kWindow = 0, kSkyscraper, kFacade, kEntrance, kArmored, kTypes };
enum State { kWhole = 0, kSpider, kCracked, kShattered };

struct Material {
    const char* name;
    float speed[3];    // km/h at the reference mass that brings on each state
    float width;       // a main crack's width, m
    float length;      // how far its cracks run, times the usual
    float density;     // how many cracks, times the usual
    float whitening;   // how white the finest breakage turns it
};
const Material& material(int type);

constexpr float kReferenceMass = 2700.0f;    // kg: the player's vehicle empty, what the speeds above are for
constexpr int kMaxRecords = 512;
constexpr int kMaxImpacts = 6;
constexpr int kTileSize = 512;

struct Blow {
    float du = 0.0f, dv = 0.0f;   // m from the record's spot, along the wall and up it
    float gx = 0.0f, gy = 0.0f;   // the glance: the way it slid across the wall, 0 (square on) .. 1 long
    float severity = 0.0f;        // km/h at the reference mass, all the pane had taken by then
};

struct Record {
    std::uint32_t id = 0, seed = 0, version = 0;
    float pos[3] = {0, 0, 0};
    float normal[3] = {0, 0, 1};
    int type = kWindow;
    float energy = 0.0f;       // J taken in all
    float lastEnergy = 0.0f;   // of the blow now going on (a contact lasts several frames)
    double lastTime = -1e9;
    std::vector<Blow> blows;
};

float severityOf(float energy);                  // km/h at the reference mass
float energyOf(float severity);                  // J: the reverse (rounds and blasts are given as the ram that does the same)
int stateOf(int type, float severity);
float halfExtent(int state);                     // m: half the side of the square the cracks are drawn in
float spread(int state);                         // m: how far a blow reaches into the neighbouring panes

struct Strike {
    int index = -1;                  // the record (-1: too slight to matter)
    int before = kWhole, after = kWhole;
};

struct Book {
    std::vector<Record> records;
    std::uint32_t nextId = 1;

    // `normal` is the wall's, out of it; `velocity` the striker's; `time` in seconds, any origin.
    Strike strike(const float pos[3], const float normal[3], int type, float massKg, const float velocity[3], double time);
    // The same by the energy taken. `contact`: a touch going on over several frames, counted once; else every call is a blow of its own.
    Strike hit(const float pos[3], const float normal[3], int type, float energy, const float velocity[3], double time, bool contact);
    json::Value toJson() const;
    static Book fromJson(const json::Value& v);
};

struct Segment {
    float ax, ay, bx, by;   // m from the spot
    float width;            // m
    float bright;           // 0..1
    int blow;               // which blow made it
};
void fractures(const Record& r, std::vector<Segment>& out);
// kTileSize squared RGBA over +-halfExtent(state): r the lit crack, g its dark edge, b white breakage, a a hole.
void raster(const Record& r, std::vector<std::uint8_t>& rgba);

}  // namespace mc::game::glass
