// Prepended to every shader stage in the program (see gfx/shader.cpp).
// Holds the uniforms the whole frame shares and the maths that more than one
// shader needs: the sky model, the atmosphere integral, and the tone curve.
//
// Nothing here has a main(), and nothing here uses a derivative or a
// texture lookup other than textureLod, so it is legal in a vertex shader
// as well as a fragment one.

// ---------------------------------------------------------- the camera --
#ifdef MC_MULTIVIEW
// Both eyes in one pass (GL_OVR_multiview2, Renderer::drawMassesStereo): the view's own of each, by the view drawn.
uniform mat4  uViewProjMV[2];
uniform mat4  uViewProjRelMV[2];
uniform vec3  uViewEyeMV[2];
uniform vec3  uViewHeadMV[2];
#define uViewProj uViewProjMV[gl_ViewID_OVR]
#define uViewProjRel uViewProjRelMV[gl_ViewID_OVR]
#define uViewEye uViewEyeMV[gl_ViewID_OVR]
#define uViewHead uViewHeadMV[gl_ViewID_OVR]
#else
uniform mat4  uViewProj;
#endif
// The same, without the view's translation, and the eye it was taken from:
// geometry is placed relative to the eye (mcClip). Multiplied through the
// full matrix, a world position some ten kilometres out from the middle of
// the city was cancelled back down to the few hundred metres in front of
// the eye in single precision, which left a millimetre of error in clip
// space - more, beyond 300 m, than the depth between a wall and a screen or
// a vending machine three centimetres off it: they fought for the pixels in
// triangles.
#ifndef MC_MULTIVIEW
uniform mat4  uViewProjRel;
uniform vec3  uViewEye;
uniform vec3  uViewHead;   // a headset: the eye from uViewEye (ViewSetup::splitHead); else 0
#endif
// The planet is round: what is d metres off lies d * d / 2R lower than a flat world would have it (uDrop 1 / 2R; 0 over the city, where the
// difference is nothing and the pictures stay as they were).
uniform float uDrop;
vec4 mcClip(vec3 world) {
    vec3 rel = (world - uViewEye) - uViewHead;   // (in this order: the first difference is exact near the eye)
    rel.y -= dot(rel.xz, rel.xz) * uDrop;
    return uViewProjRel * vec4(rel, 1.0);
}
// Where the city's middle is in the coordinates being drawn in (0 while they are the city's own; far off when it is out of sight).
uniform vec2 uCityAt;
uniform vec3  uCameraPos;
// The radioactive sea: its picture (world/sea.hpp), how places lie in it, how strongly it shines (0 when it is too far to matter), and the light of it
// in the sky where the eye is.
uniform sampler2D uSeaMap;
uniform vec4 uSeaUv;
uniform vec4 uSeaOrg;
uniform vec3 uSeaSky;
vec2 mcSeaUv(vec2 xz) { return vec2(dot(xz, uSeaUv.xy), dot(xz, uSeaUv.zw)) + uSeaOrg.xy; }
uniform float uTime;
uniform vec2  uViewport;

// ------------------------------------------------------------- the sky --
uniform vec3  uSunDir;        // towards the sun
uniform vec3  uSunColour;     // linear radiance, already attenuated by the hour
uniform vec3  uMoonDir;
uniform vec3  uMoonColour;
uniform vec3  uZenith;
uniform vec3  uHorizon;
uniform vec3  uGroundBounce;  // light the city throws back up
uniform vec3  uFogColour;
uniform vec3  uSmokeColour;

// x clear-air density, y haze density, z smoke density, w smoke top (metres)
uniform vec4  uFog;
// x rain 0..1, y surface wetness 0..1, z dust 0..1, w lightning flash 0..1
uniform vec4  uWeather;
uniform float uCold;        // 0 mild, 1 snowing: the canopy mists over in the cold
// x daylight 0..1, y sunset 0..1, z stars 0..1, w cloud cover 0..1
uniform vec4  uSkyParams;
// x: how far the true horizon lies below level from the eye, radians; y: the
// share of the night sky's light that is the city's glow off the low haze.
uniform vec4  uSkyExtra;
// The mountains' shadow (render/terrainshadow.hpp): for each point of a grid
// over the land, the height above which the sun clears every ridge - in
// the left half of the texture, and the city's towers' in the right half;
// (x, y) the mountains' grid's half-width in metres and whether there is
// one yet, (z, w) the same for the city's.
uniform sampler2D uTerrainShadow;
uniform vec4  uTerrainShadowInfo;
uniform vec2  uWind;
uniform float uExposure;
uniform float uSmokeGlow;     // how strongly the city lights the smoke
uniform float uHazeHeight;    // the aerosol scale height, metres

// The two cloud decks and the ice above them, as the weather scenario set
// them. x base, y top, z cover, w type (0 flat, 1 heaped).
uniform vec4  uCloudLow;
uniform vec4  uCloudLowShape;   // x density, y feature size (km), z erosion, w unused
uniform vec4  uCloudMid;
uniform vec4  uCloudMidShape;
uniform vec2  uCirrus;          // x cover, y altitude
uniform float uAurora;          // 0..1
uniform float uMoonPhase;

// Spec 67. Up to this many furnace flares, as (x, y, z, intensity), so the
// wall's fires light the haze around them.
#define MC_MAX_FLARES 8
uniform int   uFlareCount;
uniform vec4  uFlares[MC_MAX_FLARES];

// Spotlights: the viewer's headlamps and the landing lamps of the vehicles
// coming down near it. Position and reach in metres; the direction the beam
// points and the cosine of its half-angle.
#define MC_MAX_LAMPS 16
uniform int   uLampCount;
uniform float uLampSpec;   // how much the lamps show as highlights (0 in the game, 1 on a cinematic stage)
uniform vec4  uLampPos[MC_MAX_LAMPS];
uniform vec4  uLampDir[MC_MAX_LAMPS];
uniform vec4  uLampColour[MC_MAX_LAMPS];   // rgb, and its intensity (1 the headlamps and the street lamps)

// ------------------------------------------------------------- the smog --
// Spec 4, and the thing a flat layer could never do: the smog is a volume.
// It is made inside the wall and held there, it banks up in the blocks and
// thins over the streets and the parks, it piles thicker towards the
// centre where the whole city's updraught carries it, and the wind drags
// it into curls rather than letting it lie level.
//
// What is in its way comes from a field the city builds from its resident
// skyline: one texel per 500 m cell, R the height of the local roofline,
// G how densely that cell is built.
uniform sampler2D uSmogField;
// x the field's -x,-z corner in metres, y its extent, z metres per unit of
// R, w the radius the smog is held inside.
uniform vec4  uSmogShape;
// The lid, metres: half the height of the tallest thing in the core. The
// smog never reaches above it, so there is always clear air over the city
// for the elevated highways to run through.
uniform float uSmogCeiling;
// How much of the city is awake now, against the level the buildings' lit
// windows were made at (City::cityLit).
uniform float uCityLit;
// The blackouts (the blocks round an EMP, Idea-46; a sector gone dark, Idea-9): up
// to three zones, each (x, z, radius, how far out its lights are: 1 all .. 0 none).
uniform vec4 uBlackout[3];
// How much of the city's own light there is at a point: 1 where the grid is up, 0
// in the middle of a zone that is out, easing back to 1 over its outer third.
float mcPower(vec3 w) {
    float p = 1.0;
    for (int i = 0; i < 3; ++i) {
        vec4 z = uBlackout[i];
        if (z.z <= 0.0) continue;
        float d = length(w.xz - z.xy);
        p = min(p, 1.0 - z.w * (1.0 - smoothstep(z.z * 0.65, z.z, d)));
    }
    return p;
}
// The radius round the eye the city is built out to in blocks, metres; past
// it the towers stand on a bare floor under the floor fog, uFloorFog metres
// deep (mcFloorFogDepth).
uniform float uCityBuilt;
uniform float uFloorFog;
// How much of the floor fog there is for the light: 1 by day, none in the
// dark of the night.
uniform float uFloorFogDay;

const float MC_PI = 3.14159265359;

// ------------------------------------------------------------- helpers --

float mcHash11(float p) {
    p = fract(p * 0.1031);
    p *= p + 33.33;
    return fract(p * (p + p));
}

float mcHash12(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

vec2 mcHash22(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.xx + p3.yz) * p3.zy);
}

float mcHash13(vec3 p) {
    p = fract(p * 0.1031);
    p += dot(p, p.zyx + 31.32);
    return fract((p.x + p.y) * p.z);
}

float mcValueNoise3(vec3 p) {
    vec3 i = floor(p);
    vec3 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = mix(mcHash13(i), mcHash13(i + vec3(1, 0, 0)), f.x);
    float b = mix(mcHash13(i + vec3(0, 1, 0)), mcHash13(i + vec3(1, 1, 0)), f.x);
    float c = mix(mcHash13(i + vec3(0, 0, 1)), mcHash13(i + vec3(1, 0, 1)), f.x);
    float d = mix(mcHash13(i + vec3(0, 1, 1)), mcHash13(i + vec3(1, 1, 1)), f.x);
    return mix(mix(a, b, f.y), mix(c, d, f.y), f.z);
}

float mcValueNoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = mcHash12(i);
    float b = mcHash12(i + vec2(1.0, 0.0));
    float c = mcHash12(i + vec2(0.0, 1.0));
    float d = mcHash12(i + vec2(1.0, 1.0));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

float mcFbm(vec2 p, int octaves) {
    float sum = 0.0;
    float amp = 0.5;
    for (int i = 0; i < 6; ++i) {
        if (i >= octaves) break;
        sum += mcValueNoise(p) * amp;
        p *= 2.03;
        amp *= 0.5;
    }
    return sum;
}

float mcLuminance(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }

// The light a reactor leak throws on what is round it. A pool of glowing
// coolant lights the ground and the walls near it blue; the fire flares do
// not light surfaces, so only the negative (Cherenkov) slots count here.
vec3 mcLeakLight(vec3 worldPos, vec3 normal) {
    vec3 light = vec3(0.0);
    for (int i = 0; i < MC_MAX_FLARES; ++i) {
        if (i >= uFlareCount) break;
        if (uFlares[i].w >= 0.0) continue;
        vec3 toLeak = uFlares[i].xyz - worldPos;
        float d2 = dot(toLeak, toLeak);
        float facing = clamp(dot(normal, toLeak * inversesqrt(max(d2, 1e-4))) * 0.7 + 0.3,
                             0.0, 1.0);
        light += vec3(0.22, 0.52, 1.0) * (-uFlares[i].w) * facing * 900.0 / (900.0 + d2 * 2.5);
    }
    return light;
}

// How bright a lamp is off its axis: a hot centre fading smoothly to
// nothing well outside the nominal half-angle, as a real reflector does,
// rather than a disc with an edge. `c` is the cosine of the angle off the
// axis, `edge` the cosine of the half-angle.
float mcLampCone(float c, float edge) {
    float outer = edge - (1.0 - edge) * 1.3;
    float t = clamp((c - outer) / max(1.0 - outer, 1e-4), 0.0, 1.0);
    return t * t * t * (3.0 - 2.0 * t);
}

// What the spotlights throw on a surface: a cone with a soft edge, falling
// off with distance, on the faces turned towards it.
vec3 mcLampLight(vec3 worldPos, vec3 normal) {
    vec3 light = vec3(0.0);
    for (int i = 0; i < MC_MAX_LAMPS; ++i) {
        if (i >= uLampCount) break;
        vec3 toP = worldPos - uLampPos[i].xyz;
        float reach = uLampPos[i].w;
        float d2 = dot(toP, toP);
        if (d2 > reach * reach || d2 < 1e-4) continue;
        float d = sqrt(d2);
        vec3 l = toP / d;
        float edge = uLampDir[i].w;
        float cone = mcLampCone(dot(l, uLampDir[i].xyz), edge);
        if (cone <= 0.0) continue;
        float facing = max(dot(normal, -l), 0.0);
        // The inverse square: a face twice as far gets a quarter of the
        // light. The power goes with the reach - a lamp meant to light
        // further is a stronger lamp - and a small core keeps the face right
        // at the glass finite. The reach only fades the last of it out.
        float power = 0.012 * reach * reach;
        float fall = power / (d2 + 16.0) * (1.0 - smoothstep(reach * 0.75, reach, d));
        light += uLampColour[i].rgb * (uLampColour[i].w * cone * facing * fall);
    }
    return light;
}


// The spotlights' highlights: the same cones, a GGX lobe of roughness `a2` (alpha squared) towards the eye. What makes a wet
// floor, a puddle, a painted hull or a canopy show the lamps over it rather than only their light.
vec3 mcLampSpecular(vec3 worldPos, vec3 normal, vec3 toEye, float a2) {
    vec3 light = vec3(0.0);
    for (int i = 0; i < MC_MAX_LAMPS; ++i) {
        if (i >= uLampCount) break;
        vec3 toP = worldPos - uLampPos[i].xyz;
        float reach = uLampPos[i].w;
        float d2 = dot(toP, toP);
        if (d2 > reach * reach || d2 < 1e-4) continue;
        float d = sqrt(d2);
        vec3 l = toP / d;
        float cone = mcLampCone(dot(l, uLampDir[i].xyz), uLampDir[i].w);
        if (cone <= 0.0) continue;
        float ndl = max(dot(normal, -l), 0.0);
        if (ndl <= 0.0) continue;
        vec3 h = normalize(toEye - l);
        float ndh = max(dot(normal, h), 0.0);
        float den = ndh * ndh * (a2 - 1.0) + 1.0;
        float D = a2 / max(3.14159265 * den * den, 1e-5);
        float power = 0.012 * reach * reach;
        float fall = power / (d2 + 16.0) * (1.0 - smoothstep(reach * 0.75, reach, d));
        light += uLampColour[i].rgb * (uLampColour[i].w * cone * ndl * fall * min(D, 400.0) * 0.25);
    }
    return light;
}
// A colour that is safe to put in the frame. One NaN or infinite pixel from
// a degenerate normal is invisible on its own, but the bloom chain averages
// it into its neighbours mip by mip and it comes out as a black square -
// the square that flashed on the windshield near buildings. Replaced by
// black and capped, so a single bad fragment stays a single pixel.
vec3 mcFinite(vec3 c) {
    if (any(isnan(c)) || any(isinf(c))) return vec3(0.0);
    return min(c, vec3(64000.0));
}

vec3 mcSRGBToLinear(vec3 c) {
    // The cheap approximation: the instance colours are art direction, not
    // measurements, and the exact curve is not worth a pow() per channel.
    return c * (c * (c * 0.305306011 + 0.682171111) + 0.012522878);
}

// --------------------------------------------------------- the sky dome --

// The sunset on cloud. A deck stands high, so the sun reaches it after it has left the ground (by the dip of the horizon at its height), and then it comes
// from below, through the whole depth of the air: amber, then deep red, on the sun's side; rose and violet away from it. `sunThere` is the sun's height as
// seen from the deck; the result is how much of the effect there is, and `glow` its light.
float mcCloudDusk(vec3 dir, float height, out vec3 glow) {
    float sunThere = uSunDir.y + sqrt(max(height, 0.0) * 3.14e-7);
    float dusk = smoothstep(-0.09, 0.005, sunThere) * (1.0 - smoothstep(0.07, 0.30, sunThere));
    vec2 flat_ = dir.xz / max(length(dir.xz), 1e-4);
    vec2 sunFlat = uSunDir.xz / max(length(uSunDir.xz), 1e-4);
    float toward = clamp(dot(flat_, sunFlat) * 0.5 + 0.5, 0.0, 1.0);
    vec3 near_ = mix(vec3(1.0, 0.13, 0.06), vec3(1.0, 0.52, 0.14), smoothstep(-0.01, 0.13, sunThere));
    vec3 away = mix(vec3(0.42, 0.20, 0.52), vec3(0.95, 0.40, 0.45), smoothstep(-0.03, 0.10, sunThere));
    float side = toward * toward * toward;
    float scale = max(dot(uHorizon, vec3(0.2126, 0.7152, 0.0722)), 0.035);
    glow = mix(away, near_, side) * scale * (1.7 + 3.2 * side * side);
    return dusk;
}

// One cloud deck, drawn where the ray crosses its base. `deck` is
// (base, top, cover, type) and `shape` is (density, feature size in km,
// erosion, unused), straight off the weather scenario.
vec3 mcApplyCloudDeck(vec3 col, vec3 dir, float up, vec4 deck, vec4 shape) {
    float cover = deck.z;
    if (cover < 0.012) return col;

    // A deck is at a height, and which side of it you are on decides
    // everything. Projecting it onto the sky dome regardless - which is
    // what this used to do - means it never passes below you however high
    // you climb, and at forty kilometres the whole sky is still cloud.
    float base = deck.x;
    float top = max(deck.y, base + 60.0);
    float camY = uCameraPos.y;
    // The plane the ray should be tested against: the base from below, the
    // top from above.
    float plane = camY < base ? base : top;
    bool inside = camY >= base && camY <= top;

    // Looking the wrong way for the side you are on: no deck there at all.
    if (!inside) {
        if (camY < base && up <= 0.012) return col;
        if (camY > top && up >= -0.012) return col;
    }

    // Where the ray crosses that plane. Inside the deck there is no
    // crossing to find, so the sample is taken just ahead of the camera.
    // A signed floor: substituting a positive epsilon for a small
    // negative slope flips the ray and finds a crossing that is not there.
    float slope = abs(up) < 1e-4 ? (up < 0.0 ? -1e-4 : 1e-4) : up;
    float toPlane = inside ? 900.0 : (plane - camY) / slope;
    toPlane = clamp(toPlane, 60.0, 260000.0);
    vec2 hit = uCameraPos.xz + dir.xz * toPlane;

    float featureKm = max(shape.y, 0.2);
    // Metres to feature units, so a cloud the scenario calls two
    // kilometres across is two kilometres across on the ground.
    vec2 planar = hit * (0.001 / featureKm);
    vec2 drift = uWind * uTime * 0.00035 / featureKm;

    float broad = mcFbm(planar * 0.5 + drift, 5);
    float detail = mcFbm(planar * 2.1 - drift * 1.6, 4);
    // A heaped cloud has its detail eaten into the edges of the broad
    // shape; a flat one is almost all broad shape (spec 84's types).
    float heaped = deck.w;
    float density = mix(broad, broad * 0.68 + detail * 0.32, heaped);
    density -= detail * shape.z * heaped * 0.25;

    float lo = mix(0.60, 0.20, cover);
    float mask = smoothstep(lo, lo + mix(0.30, 0.10, cover), density);
    mask *= cover;
    // Edge-on at the plane's own horizon the deck thins to nothing, and
    // beyond that there is simply no crossing. Inside it, it is all there
    // is to see in every direction.
    if (inside) {
        mask = mix(mask, 1.0, 0.65) * cover;
    } else {
        mask *= smoothstep(0.012, 0.085, abs(up));
    }
    if (mask < 0.004) return col;

    // Lit from the sun's side and dark underneath, more so the deeper the
    // deck is: a towering cloud has a black base, a thin one does not.
    float depth = clamp((deck.y - deck.x) / 4000.0, 0.0, 1.0);
    float lit = clamp(dot(normalize(vec3(dir.x, max(up, 0.06), dir.z)), uSunDir) * 0.5 + 0.5,
                      0.0, 1.0);
    lit = pow(lit, mix(1.0, 2.4, depth));
    vec3 cloudLit = uSunColour * 0.013 + uHorizon * 0.95;
    vec3 cloudDark = mix(uHorizon, vec3(0.04, 0.045, 0.055), 0.55 + depth * 0.35) *
                     (0.22 + uSkyParams.x * 0.55);
    vec3 cloud = mix(cloudDark, cloudLit, lit * (1.0 - 0.6 * cover));
    // The evening: the thin edges and the hollows of the deck's underside catch the most, its thick hearts stay dark against them.
    vec3 glow;
    float dusk = mcCloudDusk(dir, base, glow);
    if (dusk > 0.0) {
        float thin = 1.0 - smoothstep(lo, lo + 0.34, density);
        float catching = (0.35 + 0.9 * thin) * (0.45 + 1.1 * detail);
        catching *= 0.45 + 1.1 * smoothstep(0.32, 0.72, broad);   // (the deck's own heaps and gaps, so a shut sky is not one flat colour)
        cloud = mix(cloud, glow * catching, dusk * mix(0.9, 0.6, depth) * (1.0 - cover * 0.35));
    }
    // Spec 86: at night the underside of a deck picks up the city, which
    // is why an overcast night is brighter than a clear one.
    // Only from underneath: a deck seen from above the city's haze is lit
    // by the sky, not the streets.
    cloud += uSmokeColour * (2.0 + depth * 2.0) * (uCameraPos.y < base ? 1.0 : 0.12);
    return mix(col, cloud, mask * mix(0.75, 0.96, shape.x));
}

// Spec 51: one more light source in the sky. Marched as a volume between
// 95 and 320 km: each curtain is a thin sheet standing on a folded line,
// sharp along its lower edge where the oxygen glows green and fading up
// into red and violet. The vertical combing is what makes the eye read it
// as falling plasma rather than a painted band.
float mcAuroraNoise(float x) { return mcValueNoise(vec2(x, 7.31)) * 2.0 - 1.0; }

vec3 mcAurora(vec3 dir) {
    if (uAurora <= 0.004 || dir.y < 0.02) return vec3(0.0);
    const int kSteps = 36;
    const float kLow = 95.0, kHigh = 320.0;   // kilometres
    float dy = max(dir.y, 0.03);
    float dh = (kHigh - kLow) / float(kSteps);
    float ds = dh / dy;
    // Jittered from the direction, not the pixel: this file is shared with
    // the vertex stage, where gl_FragCoord does not exist.
    float jitter = mcHash12(dir.xz * 997.0);
    float t = uTime * 0.6;
    vec3 col = vec3(0.0);

    for (int i = 0; i < kSteps; ++i) {
        float h = kLow + (float(i) + jitter) * dh;
        float dist = (h - uCameraPos.y * 0.001) / dy;
        vec2 p = dir.xz * dist;              // km; flat earth is fine up there
        float e = 0.0;
        float lowEdge = 0.0;
        // Two rows of curtains, one offset between the other, each on its
        // own slowly folding line.
        for (int k = 0; k < 2; ++k) {
            float zz = p.y + float(k) * 130.0;
            float cell = floor(zz / 260.0);
            float zl = zz - cell * 260.0 - 130.0;
            float fk = mcHash12(vec2(cell, float(k) + 3.0)) * 50.0;
            float lit = mcHash12(vec2(cell, float(k) + 11.0));
            if (lit < 0.18) continue;        // some rows are dark
            float x = p.x * 0.9 + fk * 37.0;
            float zc = 55.0 * sin(x * 0.0065 + t * 0.02 + fk)
                     + 40.0 * mcAuroraNoise(x * 0.012 + t * 0.03 + fk)
                     + 12.0 * mcAuroraNoise(x * 0.05 - t * 0.05 + fk);
            float dz = abs(zl - zc);
            float sheet = exp(-dz * dz / 55.0) *
                          smoothstep(-0.45, 0.25, mcAuroraNoise(x * 0.004 + fk + t * 0.004)) * lit;
            if (sheet < 0.002) continue;
            // The lower edge wanders a little: sharp below, soft above.
            float base = 102.0 + 14.0 * mcAuroraNoise(x * 0.02 + fk * 7.0);
            float profile = smoothstep(base - 2.0, base + 2.5, h) *
                            exp(-max(h - base, 0.0) / (40.0 + 30.0 * fract(fk)));
            float r1 = mcAuroraNoise(x * 0.45 + t * 0.4 + fk * 19.0) * 0.5 + 0.5;
            float r2 = mcAuroraNoise(x * 1.3 - t * 0.9 + fk * 3.0) * 0.5 + 0.5;
            float rays = 0.25 + 0.75 * pow(r1, 3.0) + 0.35 * pow(r2, 4.0);
            float s = sheet * profile * rays;
            e += s;
            lowEdge += s * smoothstep(base + 6.0, base, h);
        }
        if (e <= 0.0) continue;
        // Colour by height: green oxygen low down, red where the air is
        // thin, a violet fringe along the very bottom.
        vec3 c = mix(vec3(0.12, 1.0, 0.38), vec3(0.85, 0.12, 0.35), smoothstep(150.0, 240.0, h));
        c = mix(c, vec3(0.55, 0.25, 1.0), smoothstep(250.0, 310.0, h) * 0.6);
        col += (c * e + vec3(0.5, 0.2, 0.9) * lowEdge * 0.35) * ds;
    }
    return col * uAurora * 0.0030 * smoothstep(0.0, 0.08, dir.y);
}

// The cheap sky: the gradient, the sun, the moon and the stars, with no
// cloud and no aurora. This is what the reflections in glass and wet
// asphalt sample, where marching a cloud deck per fragment per building
// would cost more than everything else in the frame put together.
vec3 mcSkyColourFast(vec3 dir) {
    float up = clamp(dir.y, -1.0, 1.0);
    float t = pow(clamp(up * 0.5 + 0.5, 0.0, 1.0), 0.55);
    vec3 col = mix(uHorizon, uZenith, smoothstep(0.42, 0.95, t));
    col = mix(mix(uFogColour, uGroundBounce, 0.45), col, smoothstep(-0.08, 0.05, up));
    float sunDot = max(dot(dir, uSunDir), 0.0);
    col += uSunColour * (pow(sunDot, 5.0) * 0.55 + pow(sunDot, 180.0) * 2.4) *
           (0.04 + uSkyParams.y * 0.09);
    col += uMoonColour * pow(max(dot(dir, uMoonDir), 0.0), 4.0) * 0.08;
    col += uSeaSky * exp(-max(up, 0.0) * 2.2);
    // An overcast sky reflects as a flat grey, which is most of what makes
    // a dull day look dull in the windows.
    return mix(col, uHorizon * 0.9 + uSmokeColour * 2.0, uSkyParams.w * 0.6);
}

// Spec 86, 87, 88. A gradient between the zenith and the horizon with the
// sun's own glow added, the moon behind it, and stars that only show where
// the cloud lets them.
// How much of the city's glow off the low haze lies along a direction,
// relative to the average seen from the street (1). The glow is light the
// haze throws back, and the haze hangs low: looking up from the street
// through all of it the zenith is lit and the horizon more so; climb out
// of it and the sky overhead goes back to the night's own dark, the glow
// lying below and round the horizon.
float mcCityGlowAlong(vec3 dir) {
    const float kGlowHeight = 1200.0;   // the glowing haze's scale height
    float elev = dir.y + uSkyExtra.x;
    float aboveEye = exp(-max(uCameraPos.y, 0.0) / kGlowHeight);
    float looking = aboveEye * clamp(0.35 / max(elev, 0.06), 0.0, 1.8);
    // Below the horizon it is the lit layer itself, seen from above.
    return mix(looking, 1.0, smoothstep(0.02, -0.06, elev));
}

vec3 mcSkyColour(vec3 dir) {
    float dip = uSkyExtra.x;
    // Level is not the horizon from height: the gradient, the glow below it
    // and everything set against it are moved down by the dip.
    float up = clamp(dir.y + dip, -1.0, 1.0);
    // Pulled towards the horizon so the gradient is tight near the ground,
    // which is where the eye reads the time of day from.
    float t = pow(clamp(up * 0.5 + 0.5, 0.0, 1.0), 0.55);
    vec3 col = mix(uHorizon, uZenith, smoothstep(0.42, 0.95, t));

    // Below the horizon the sky is replaced by the city's own glow coming
    // back up off the haze (spec 86).
    col = mix(mix(uFogColour, uGroundBounce, 0.45), col, smoothstep(-0.08, 0.05, up));
    // At night most of that sky is the city's glow, and how much of it
    // there is depends on where the eye is in the haze making it.
    float glow = mcCityGlowAlong(dir);
    col *= 1.0 - uSkyExtra.y + uSkyExtra.y * glow;

    float sunDot = max(dot(dir, uSunDir), 0.0);
    // A tight disc inside a broad halo: the halo is what actually makes the
    // sunset read.
    float halo = pow(sunDot, 5.0) * 0.55 + pow(sunDot, 180.0) * 2.4;
    col += uSunColour * halo * (0.04 + uSkyParams.y * 0.09);
    // Spec 88: the whole sky warms towards the sun's side at dusk.
    col += uSunColour * pow(sunDot, 1.6) * uSkyParams.y * 0.012;
    // The sun itself: a disc a third of a degree across and far brighter
    // than anything else in the frame, darker at its limb, in a tight
    // bright aureole - which is what the bloom turns into glare. It sets
    // behind the true horizon, wherever the eye's height puts that.
    float risen = smoothstep(-0.003, 0.003, up);
    float sunAng = length(dir - uSunDir);
    if (sunAng < 0.05) {
        float r = sunAng / 0.0055;
        float disc = 1.0 - smoothstep(0.8, 1.0, r);
        float limb = sqrt(max(1.0 - r * r, 0.0));
        col += uSunColour * (disc * mix(0.5, 1.0, limb) * 40.0 + exp(-sunAng / 0.006) * 1.5) * risen;
    }

    // The moon: a disc as small as the sun's, grey-white and not blue -
    // moonlight only looks blue on what it lights - going amber low down,
    // with a soft glow round it in hazy air.
    float moonDot = max(dot(dir, uMoonDir), 0.0);
    float moonLight = dot(uMoonColour, vec3(0.333)) * 1.3;
    vec3 moonTint = mix(vec3(1.0, 0.62, 0.36), vec3(1.0, 0.97, 0.92),
                        smoothstep(0.0, 0.25, uMoonDir.y + dip));
    float moonAng = length(dir - uMoonDir);
    float moonDisc = 1.0 - smoothstep(0.0048, 0.0058, moonAng);
    col += moonTint * moonLight * (moonDisc * 55.0 + exp(-moonAng / 0.02) * 0.6) *
           smoothstep(-0.003, 0.003, up);
    col += uMoonColour * pow(moonDot, 4.0) * 0.08;

    // Stars: a sparse hash field, dimmed by cloud and by the city's glow
    // near the horizon.
    if (uSkyParams.z > 0.002) {
        vec3 sd = dir * 180.0;
        vec3 cell = floor(sd);
        float star = mcHash13(cell);
        float bright = smoothstep(0.9965, 1.0, star);
        if (bright > 0.0) {
            vec3 offset = fract(sd) - 0.5;
            float d = length(offset);
            float twinkle = 0.65 + 0.35 * sin(uTime * (1.5 + star * 5.0) + star * 40.0);
            float horizonFade = smoothstep(0.02, 0.35, up);
            col += vec3(0.85, 0.9, 1.0) * bright * smoothstep(0.42, 0.0, d) * twinkle *
                   uSkyParams.z * horizonFade * 3.0 *
                   (1.0 - uSkyExtra.y * min(glow, 1.0) * 0.75);   // washed out by the glow
        }
    }

    // Spec 83, 84. The cloud decks, from the weather scenario. Each one is
    // drawn where the ray crosses its base: the further from straight up,
    // the further it travels to get there, which is what gives a deck its
    // perspective and makes it read as a ceiling rather than a wall.
    col = mcApplyCloudDeck(col, dir, up, uCloudLow, uCloudLowShape);
    col = mcApplyCloudDeck(col, dir, up, uCloudMid, uCloudMidShape);

    // Cirrus: thin ice, high up, combed into streaks by the wind.
    if (uCirrus.x > 0.01 && up > 0.0) {
        vec2 planar = dir.xz / max(up + 0.05, 0.05) * (uCirrus.y * 0.0004);
        vec2 drift = uWind * uTime * 0.0004;
        // Stretched hard along one axis, which is what makes ice cloud
        // look combed rather than lumpy.
        vec2 combed = vec2(planar.x * 0.22, planar.y * 2.2) + drift;
        float veil = mcFbm(combed, 5);
        float mask = smoothstep(0.52 - uCirrus.x * 0.42, 0.86 - uCirrus.x * 0.3, veil);
        mask *= smoothstep(0.0, 0.2, up) * uCirrus.x;
        float lit = clamp(dot(dir, uSunDir) * 0.5 + 0.5, 0.0, 1.0);
        vec3 ice = mix(uHorizon, uSunColour * 0.02 + uZenith, lit);
        vec3 iceGlow;
        float iceDusk = mcCloudDusk(dir, 8000.0, iceGlow);
        ice = mix(ice, iceGlow * (0.6 + 0.8 * veil), iceDusk * 0.85);
        col = mix(col, ice * 1.25 + uSmokeColour * 1.2, mask * 0.55);
    }

    col += mcAurora(dir);

    // A storm flash lights the whole dome for a frame or two.
    col += vec3(0.8, 0.85, 1.0) * uWeather.w * 1.6;
    return col;
}

// ------------------------------------------------------ the atmosphere --

// The optical depth of a layer whose density falls off exponentially with
// height, integrated along the segment from `a` to `b`.
float mcHeightFog(float ya, float yb, float density, float scaleHeight, float distance) {
    if (density <= 0.0 || distance <= 0.0) return 0.0;
    float h = max(scaleHeight, 1.0);
    float ea = exp(-max(ya, 0.0) / h);
    float eb = exp(-max(yb, 0.0) / h);
    float dy = yb - ya;
    // Where the ray is level the exponential integral degenerates, so the
    // flat case is handled directly rather than dividing by nothing.
    float mean = abs(dy) < 0.5 ? ea : (ea - eb) * h / dy;
    return density * mean * distance;
}

// The height a shadow grid gives at a point: `half` the grid's half-width,
// `side` 0 for the left half of the texture (the mountains), 1 for the
// right (the city). Clamped to its own half, so the filtering never reaches
// into the other grid. "No shadow" off the grid.
float mcShadowGridAt(vec2 xz, float half_, float side) {
    vec2 g = (xz - uCityAt) / (2.0 * half_) + 0.5;
    if (any(lessThan(g, vec2(0.0))) || any(greaterThan(g, vec2(1.0)))) return -100000.0;
    // The grid's points sit on the texels' centres.
    vec2 uv = (g * 511.0 + 0.5) / 512.0;
    uv.x = (uv.x + side) * 0.5;
    return textureLod(uTerrainShadow, uv, 0.0).r;
}

// How much of the sun reaches a point: none below the height the grids
// give there - past the mountains, and past the towers between it and the
// sun - all of it a little above. The edges are soft by the sun's own size
// over the distance to what casts them, and by the grids' coarseness (200
// m for the mountains, 50 m for the city); a little allowance keeps a roof
// from shading itself.
float mcTerrainSun(vec3 p) {
    float sun = 1.0;
    if (uTerrainShadowInfo.y > 0.5) {
        float s = mcShadowGridAt(p.xz, uTerrainShadowInfo.x, 0.0);
        sun *= smoothstep(s - 50.0, s + 70.0, p.y + 30.0);
    }
    if (uTerrainShadowInfo.w > 0.5) {
        float s = mcShadowGridAt(p.xz, uTerrainShadowInfo.z, 1.0);
        sun *= smoothstep(s - 10.0, s + 10.0, p.y + 8.0);
    }
    return sun;
}

// The mountains' shadow alone, and what it takes from the sky's light too while the sun is low: the sun's side of the sky - most of its light then - is
// behind the same mountains.
float mcDuskShade(vec3 p) {
    if (uTerrainShadowInfo.y < 0.5 || uSkyParams.y <= 0.0) return 1.0;
    float s = mcShadowGridAt(p.xz, uTerrainShadowInfo.x, 0.0);
    return 1.0 - 0.45 * uSkyParams.y * (1.0 - smoothstep(s - 50.0, s + 90.0, p.y + 30.0));
}

// How much smog there is at a point in the city, relative to uFog.z.
// A headset has two eyes' worth of pixels and a tighter deadline: the air is worked out more coarsely there (Renderer::setAirLight).
uniform float uAirLight;
float mcSmogDensity(vec3 p) {
    // Held inside the wall. There is nothing outside it making smoke, and
    // the greenbelt and the desert air beyond are clear; what haze they
    // have is the clear-air term, which is handled separately.
    float radius = length(p.xz - uCityAt);
    float wall = max(uSmogShape.w, 1.0);
    float inside = 1.0 - smoothstep(wall * 0.84, wall, radius);
    if (inside <= 0.0) return 0.0;

    // The lid. Whatever the column underneath is doing, the smog stops at
    // half the height of the tallest tower in the core; the last quarter
    // of that is a soft shoulder so it thins out rather than ending on a
    // line.
    float lid = 1.0 - smoothstep(uSmogCeiling * 0.76, uSmogCeiling, p.y);
    if (lid <= 0.0) return 0.0;

    // Thicker towards the centre: the city's own updraught carries it in
    // and up, so the core sits under much the deepest column of it.
    float toCentre = 1.0 - clamp(radius / wall, 0.0, 1.0);
    float centre = 0.40 + toCentre * toCentre * 2.3;

    // What is in its way, from the city's field.
    vec2 uv = (p.xz - uCityAt - uSmogShape.x) / max(uSmogShape.y, 1.0);
    vec2 field = textureLod(uSmogField, uv, 0.0).rg;
    float roof = field.r * uSmogShape.z;
    float built = field.g;

    // The blocks hold it in. Where they are tall and close together the
    // column reaches much higher than it does over open ground, because
    // there is nowhere sideways for it to go; over a park or a street it
    // settles back down. That is the whole difference between smog and a
    // fog layer, and it is why the roofline has to be known here.
    float base = max(uFog.w, 4.0);
    float scale = base * (1.0 + built * (0.6 + min(roof, 420.0) / 420.0 * 1.5));
    float profile = exp(-max(p.y, 0.0) / scale);

    // The wind drags it into curls, sheared by height so the top of it
    // trails behind the bottom. That shear is most of what makes it read
    // as moving air rather than as a fog machine left on.
    vec3 drift = vec3(uWind.x, 0.0, uWind.y) * uTime;
    vec3 q = (p - drift * 0.035) * 0.0042;
    q.y *= 3.2;
    float swirl = uAirLight > 0.5 ? mcValueNoise3(q) : mix(mcValueNoise3(q), mcValueNoise3(q * 2.9 + 11.0), 0.42);
    // Among the blocks the air is broken up far more than over open
    // ground, so the curls bite hardest where there is something to break
    // them against.
    float curl = mix(0.78, 0.34, built) + swirl * mix(0.44, 1.30, built);

    // 0.58 holds the whole thing to about what the flat layer used to
    // come to over an average block, so the weather scenarios' densities
    // still mean what they were tuned to mean.
    return profile * centre * inside * lid * curl * 0.58;
}

// The optical depth of the smog between two points. Marched, because the
// density is a field now and there is no closed form left to integrate.
float mcSmogDepth(vec3 a, vec3 b) {
    if (uFog.z <= 0.0) return 0.0;
    // The band worth marching at all. A ray that stays well above the
    // roofs costs nothing, which is what keeps this affordable.
    float ceiling = min(max(uFog.w, 4.0) * 16.0, uSmogCeiling);
    if (a.y > ceiling && b.y > ceiling) return 0.0;
    vec3 delta = b - a;
    float span = length(delta);
    if (span < 0.001) return 0.0;
    vec3 dir = delta / span;

    // Clipped to the band, so the samples are spent where the smog is.
    float t0 = 0.0;
    float t1 = span;
    if (abs(dir.y) > 1e-4) {
        float crossing = (ceiling - a.y) / dir.y;
        if (dir.y > 0.0) {
            t1 = min(t1, max(crossing, 0.0));
        } else {
            t0 = max(t0, min(crossing, span));
        }
    }
    if (t1 <= t0) return 0.0;

    // The samples are spaced geometrically rather than evenly. All the
    // structure that can actually be seen - the curls, the bank against a
    // block, the clear air over a park - is in the first few hundred
    // metres; spread evenly over kilometres the samples average it into
    // the flat wash the layered version used to be. Marching past a few
    // kilometres is wasted anyway: the depth has saturated long before.
    int kSteps = uAirLight > 0.5 ? 3 : 6;
    float reach = min(t1 - t0, 9000.0);
    // Always half way along each stretch. A random offset by the place boiled with the eye's least movement, and smoothed over the ground it
    // lay on the city as brown blots.
    float span2 = exp2(float(kSteps)) - 1.0;
    float sum = 0.0;
    float previous = 0.0;
    for (int i = 0; i < kSteps; ++i) {
        float at = (exp2(float(i) + 0.5) - 1.0) / span2 * reach;
        sum += mcSmogDensity(a + dir * (t0 + at)) * (at - previous);
        previous = at;
    }
    return uFog.z * sum;
}

// How deep the floor fog lies, metres: the setting from the street, and
// deeper the higher the eye - to 150 m from four kilometres up - so that
// from altitude it is a sea of cloud with relief enough to read, the
// tallest towers standing out of it, and not a white sheet.
// How tall its heads stand: fixed in the world, never with the eye, so the
// cloud's shape holds still as the vehicle moves and climbs; tall enough to
// read as a bank of cloud from high over the city.
float mcFloorFogHeight() {
    return max(uFloorFog, 150.0);
}
// How far the climb has drawn the fog in over the city: none below 400 m,
// where it lies only out past the built blocks; all of it from 4 km, where
// it has the whole city under it.
float mcFloorFogClimb() {
    return smoothstep(400.0, 4000.0, uCameraPos.y);
}
// The floor fog: a low cloud lying in the outer city, where the blocks are
// not built and the towers stand on a bare floor (mcApplyAtmosphere).
//
// Milk up to two metres over the highest of the city's ground (which rolls
// a few metres either way), thinning above to a twentieth at uFloorFog -
// on average. It is not a smooth sheet: it lies in puffs and banks a few
// tens of metres to a few hundred across that drift with the air, some
// heaped up well over the layer and some thinned to wisps, so the edge
// nearest the eye is semi-transparent cloud. And it does not start at a
// line: it thickens over a long stretch from well inside the built radius
// to well outside it.
// The top of the fog at a place: rounded heads with sharp creases between
// them (billowed noise, at three sizes), heaped higher where a bank lies.
// `crease` is how far down in the creases this is, for their shading.
// The heads and banks are fixed in the world, drifting only with the wind:
// the depth of the fog changes with the eye's height, but only how high
// they stand - were their size to follow it too, every climb would slide
// and reshape the whole field.
float mcFogTop(vec2 xz, out float crease, out float thick) {
    const float kMilkTop = 6.0;   // two metres over the highest city ground
    float H = mcFloorFogHeight();
    // Fixed in the world: the pattern does not drift or move. Value noise
    // sits on a square lattice, and with every scale on the same one the
    // cloud showed rows and columns from high up; so the whole field is
    // bent by a slow, long wave first, and each scale is turned its own
    // way at its own wavelength - the billows run every way, waving.
    vec2 warp = vec2(mcValueNoise(xz / 2300.0 + 3.1), mcValueNoise(xz / 2300.0 + 17.7)) - 0.5;
    warp += (vec2(mcValueNoise(xz / 610.0 + 9.4), mcValueNoise(xz / 610.0 + 23.2)) - 0.5) * 0.3;
    vec2 q = xz + warp * 900.0;
    const mat2 r1 = mat2(0.80, -0.60, 0.60, 0.80);
    const mat2 r2 = mat2(0.34, -0.94, 0.94, 0.34);
    const mat2 r3 = mat2(-0.52, -0.85, 0.85, -0.52);
    const mat2 r4 = mat2(0.97, 0.26, -0.26, 0.97);
    float bank = mcValueNoise(r1 * q / 1700.0) * 0.65 + mcValueNoise(r2 * q / 5300.0 + 7.3) * 0.35;
    // Where the bank is thin the fog thins with it, to a veil the streets
    // show through: from above, the sea of cloud has its gaps.
    thick = mix(0.12, 1.0, smoothstep(0.22, 0.6, bank));
    // And it comes in clumps, cells some hundreds of metres across with
    // thin veils between them, as low cloud does: a continuous sheet from
    // above read as snow on the ground, not as cloud over it.
    float cells = mcValueNoise(r3 * q / 650.0 + 31.0) * 0.7 + mcValueNoise(r1 * q / 260.0 + 47.0) * 0.3;
    thick *= mix(0.03, 1.0, smoothstep(0.32, 0.62, cells));
    // A billow is 1 - |2n - 1|: round on top, folded sharp at the bottom.
    // No scale finer than a hundred metres or so: from the heights the
    // cloud is seen from, finer ones are grain - a snowfield, not cloud.
    float huge = 1.0 - abs(mcValueNoise(r3 * q / 870.0 + 1.7) * 2.0 - 1.0);
    float big = 1.0 - abs(mcValueNoise(r4 * q / 330.0 + 3.1) * 2.0 - 1.0);
    float mid = 1.0 - abs(mcValueNoise(r2 * q / 140.0 + 5.3) * 2.0 - 1.0);
    huge = sqrt(huge);     // rounder heads
    big = sqrt(big);
    mid = sqrt(mid);
    crease = 1.0 - (huge * 0.5 + big * 0.5) * (0.6 + 0.4 * mid);
    return kMilkTop + H * (0.1 + 0.9 * smoothstep(0.2, 0.85, bank) +
                           0.45 * huge + 0.35 * big + 0.18 * mid);
}

// `growth` 0 at the fog's near edge, 1 where it is whole: at its edge it
// is a low, even haze over the ground, and only further in does it stand up
// into heads, clumps and gaps - as fog does, thinnest and plainest where it
// is thinning away.
float mcFloorFogDensity(vec3 p, float scale, float growth, out float heightFrac) {
    const float kMilkTop = 6.0;
    float H = mcFloorFogHeight();
    float crease, thick;
    float top = mcFogTop(p.xz, crease, thick);
    top = kMilkTop + (top - kMilkTop) * mix(0.1, 1.0, growth);
    thick = mix(0.3, thick, growth);
    // A body of cloud with a top - soft only over a tenth of its depth -
    // rather than a haze thinning upwards: that is what reads as cloud from
    // above. A little haze is lifted off the heads.
    float soft = max(H * 0.1, 2.0);
    float body = 1.0 - smoothstep(top - soft, top + soft, p.y);
    float haze = exp(-max(p.y - top, 0.0) / max(H * 0.25, 2.0)) * 0.06;
    heightFrac = clamp((p.y - kMilkTop) / max(top - kMilkTop, 1.0), 0.0, 1.0);
    return (body * 1.1 + haze) * thick;
}

// The fog between a and b: its optical depth, and in `upper` how high in
// the layer what is seen of it lies, 0 (deep, shaded) to 1 (the lit tops).
// Marched in a few jittered steps over the part of the line that is both in
// the layer's height and out where it lies.
float mcFloorFogDepth(vec3 a, vec3 b, out float upper, out float below) {
    upper = 0.0;
    below = 0.5;
    if (uFloorFog <= 0.0 || uFloorFogDay <= 0.0) return 0.0;
    // Per metre in the cloud: about a hundred metres' sight in it, so its
    // top is soft and the towers fade into it rather than standing on a
    // hard white floor.
    const float kDense = 0.035;
    float scale = max((mcFloorFogHeight() - 2.0) / 3.0, 0.25);
    float top = 6.0 + mcFloorFogHeight() * 2.2;   // the tallest heads
    float bottom = -12.0;
    if ((a.y > top && b.y > top) || (a.y < bottom && b.y < bottom)) return 0.0;

    // The line, clipped to the layer's height.
    vec3 d = b - a;
    float t0 = 0.0, t1 = 1.0;
    if (abs(d.y) > 1e-4) {
        float ta = (top - a.y) / d.y, tb = (bottom - a.y) / d.y;
        t0 = max(t0, min(ta, tb));
        t1 = min(t1, max(ta, tb));
    }
    // Where it lies at all: a mask round the eye, by the distance in three
    // dimensions - clear out to three kilometres, full at four - so climbing
    // takes the eye away from it just as flying away does, and from four
    // kilometres up the whole city lies under it. Nothing of it is nearer.
    const float kFogStart = 3000.0, kFogFull = 4000.0;
    float span = length(d);
    if (span > 1e-3) t0 = max(t0, kFogStart / span);
    if (t1 <= t0) return 0.0;

    const int kSteps = 12;
    float len = length(d) * (t1 - t0);
    float dt = len / float(kSteps);
    // Fixed to the point looked at, not to the eye, so it does not crawl.
    const float jitter = 0.5;   // (the middle of each step: an offset by the place boiled or lay in blots)
    float tau = 0.0, hsum = 0.0;
    vec3 seen = vec3(0.0);
    bool found = false;
    for (int i = 0; i < kSteps; ++i) {
        float t = mix(t0, t1, (float(i) + jitter) / float(kSteps));
        vec3 p = a + d * t;
        // Only over the city: it thins away before the wall.
        float ramp = 1.0 - smoothstep(uSmogShape.w * 0.7, uSmogShape.w, length(p.xz - uCityAt));
        if (ramp <= 0.0) continue;
        float hf;
        float growth = smoothstep(kFogStart, kFogFull + 1500.0, length(p - uCameraPos));
        float rho = mcFloorFogDensity(p, scale, growth, hf) * ramp;
        tau += rho * dt;
        hsum += rho * dt * hf;
        // Where the eye has gone far enough into it to be seeing its
        // surface: that is the point the light is worked out at.
        if (!found && kDense * tau > 0.4) {
            seen = p;
            found = true;
        }
    }
    upper = tau > 1e-5 ? hsum / tau : 0.0;
    // How much of the light from above and from the sun reaches that point
    // through the fog over it: a head's crown and sunward side take it, its
    // far side and the hollows between heads do not. Two steps toward the
    // light, which is enough to round every head.
    if (found) {
        // Lit by the slope of the top where the eye meets it: a head's side
        // to the sun takes the light, the far side and the creases between
        // heads stay in the sky's shade.
        float H = mcFloorFogHeight();
        // Over a span that grows with the distance, so a far field shades by
        // its big heads instead of flickering with heads too small to see.
        float e = clamp(length(seen - uCameraPos) * 0.004, 5.0, 40.0);
        float c0, c1, c2, k0, k1, k2;
        float h0 = mcFogTop(seen.xz, c0, k0);
        float hx = mcFogTop(seen.xz + vec2(e, 0.0), c1, k1);
        float hz = mcFogTop(seen.xz + vec2(0.0, e), c2, k2);
        vec3 n = normalize(vec3(h0 - hx, e, h0 - hz));
        vec3 L = normalize(uSunDir + vec3(0.0, 0.15, 0.0));
        // Against how a flat top would take it, and strongly: a high sun
        // barely changes plain Lambert over a gentle head, but the heads
        // shadow each other and that is what gives a sea of cloud its relief.
        float facing = clamp(0.62 + (dot(n, L) - L.y) * 2.0, 0.0, 1.0);
        float inside = clamp((h0 - seen.y) / max(H * 0.4, 1.0), 0.0, 1.0);   // seen from within
        upper = clamp(facing * (1.0 - c0 * 0.7) * (1.0 - inside * 0.6), 0.0, 1.0);
        // And plain near its edge, where it has not grown its relief.
        upper = mix(0.55, upper, smoothstep(kFogStart, kFogFull + 1500.0, length(seen - uCameraPos)));
        // At night the light is the streets', from underneath: how much of
        // it comes up through the fog under the point the eye meets - the
        // fog from the street to there, as thick as the bank is - so the
        // thin veils and the gaps glow and the heads stand dark over them;
        // brighter over the lit streets than over the dark blocks.
        float under = max(seen.y - 2.0, 0.0) * k0;
        float streets = mix(0.35, 1.35, mcValueNoise(seen.xz / 70.0)) * mix(0.6, 1.0, mcValueNoise(seen.xz / 260.0 + 3.7));
        below = exp(-under * 0.09) * streets;
    }
    // How much of it is seen goes by how far off the eye meets its surface:
    // none at three kilometres, all of it at four, smoothly between. Built
    // into the density instead, the milk is so dense that even its first
    // trace stood up as a solid wall at three kilometres.
    float meet = found ? length(seen - uCameraPos) : length(a + d * t1 - uCameraPos);
    float shown = smoothstep(kFogStart, kFogFull, meet) * uFloorFogDay;
    float cover = (1.0 - exp(-kDense * tau)) * shown;
    return -log(max(1.0 - cover, 1e-4));
}


// Spec 4, 84, 85, 86. Everything between the eye and a surface: clear air,
// the city's haze, and the permanent smoke along the ground. Returns the
// surface colour with the atmosphere applied.
vec3 mcPlainAir(vec3 colour, vec3 worldPos) {
    vec3 delta = worldPos - uCameraPos;
    float dist = length(delta);
    if (dist < 0.001) return colour;
    vec3 dir = delta / dist;

    // Clear air: uniform, with a long scale height so it only matters over
    // kilometres - the mountains and the desert.
    float tau = mcHeightFog(uCameraPos.y, worldPos.y, uFog.x, 3000.0, dist);
    // The city's own haze, which hangs much lower.
    tau += mcHeightFog(uCameraPos.y, worldPos.y, uFog.y, uHazeHeight, dist);
    // Rain and dust cut the distance you can see hard (spec 85).
    tau += dist * (uWeather.x * 0.00035 + uWeather.z * 0.00045);
    // The desert beyond the mountains is dry: a fifth of the haze, by how much of the way (its two ends) lies out there.
    tau *= 1.0 - 0.4 * (smoothstep(40000.0, 50000.0, length(uCameraPos.xz - uCityAt)) + smoothstep(40000.0, 50000.0, length(worldPos.xz - uCityAt)));

    float transmittance = exp(-tau);

    // The in-scattered colour: the fog takes the sun's side, which is what
    // makes a hazy sunset read as depth rather than as a grey wash.
    float sunAmount = max(dot(dir, uSunDir), 0.0);
    // In shadow - of the mountains, or of the towers between the air and
    // the sun - the air on the way has no sun to scatter. Judged at four
    // points along the way (over the first eight kilometres, where the
    // haze that shows it is), which is what draws the towers' shadows as
    // darker shafts through a hazy evening.
    float lit = 0.0;
    float span = min(dist, 8000.0);
    int airSuns = uAirLight > 0.5 ? 2 : 4;
    for (int k = 0; k < airSuns; ++k) {
        lit += mcTerrainSun(uCameraPos + dir * (span * (float(k) + 0.5) / float(airSuns))) * (4.0 / float(airSuns));
    }
    vec3 sunInAir = uSunColour * (lit * 0.25);
    vec3 scatter = mix(uFogColour, sunInAir * 0.055 + uFogColour,
                       pow(sunAmount, 6.0) * (0.35 + uSkyParams.y * 0.5));
    // At dusk the air in shadow is plainly darker than the air still in the sun: the mountains' shadows lie across the haze.
    scatter *= 1.0 - 0.42 * uSkyParams.y * (1.0 - lit * 0.25);
    colour = mix(scatter, colour, transmittance);

    // Spec 4. The smog: dense, never quite clearing, banked up against the
    // blocks, thickest over the centre, and at night lit from underneath
    // by everything in the street.
    float smokeTau = mcSmogDepth(uCameraPos, worldPos);
    float smokeT = exp(-smokeTau);
    vec3 smoke = uSmokeColour * 1.3;
    // At night the smog has no light but the city's, from under it: it glows over the built blocks and their streets and lies dark over a park,
    // a yard, the river. Far off a line of sight passes over too many of them for one to tell.
    float smogNight = (1.0 - smoothstep(-0.10, 0.08, uSunDir.y)) * (1.0 - smoothstep(1500.0, 5000.0, dist));
    if (smogNight > 0.0 && smokeTau > 0.0) {
        float under = textureLod(uSmogField, (worldPos.xz - uCityAt - uSmogShape.x) / max(uSmogShape.y, 1.0), 0.0).g;
        smoke *= mix(1.0, 0.30 + 0.70 * under, smogNight);
    }
    // Spec 67: a furnace firing lights the smoke around it.
    for (int i = 0; i < MC_MAX_FLARES; ++i) {
        if (i >= uFlareCount) break;
        // The smog lit round the light, so the glow is as wide as the smog
        // it lights - tens of metres - whatever the distance it is seen
        // from, and only where the line of sight passes near it before it
        // reaches the surface. Measured as an angle, as it was, it was a
        // fixed-size disc in the sky wherever the source was, even behind a
        // building - a blue sun over a reactor leak.
        vec3 toFlare = uFlares[i].xyz - uCameraPos;
        float flareDist = length(toFlare);
        float along = dot(toFlare, dir);
        bool leak = uFlares[i].w < 0.0;
        float reachR = leak ? 30.0 : 55.0;
        if (along <= 0.0 || along > dist + reachR) continue;
        float miss = length(toFlare - dir * along);
        float lit = exp(-(miss * miss) / (reachR * reachR));
        float falloff = 1.0 / (1.0 + flareDist * flareDist * 0.0000012);
        // A negative power is a reactor leak: Cherenkov blue, not fire.
        vec3 flareColour = leak ? vec3(0.22, 0.52, 1.0) : vec3(1.0, 0.42, 0.12);
        smoke += flareColour * abs(uFlares[i].w) * lit * falloff * 0.7;
    }
    colour = mix(smoke, colour, smokeT);

    // The floor fog over the outer city: where the blocks are not built,
    // only the towers stand on a bare floor, and a low fog lies over it to
    // say what the floor cannot. Milk at two metres, thinning to nothing at
    // uFloorFog metres.
    float upper, below;
    float floorTau = mcFloorFogDepth(uCameraPos, worldPos, upper, below);
    if (floorTau > 0.0) {
        // Lit as cloud is: the heads take the sun on their tops and glow
        // with it looking towards it, the hollows between them stay in the
        // grey of the haze, and at night the streets light it from below.
        float sunUp = smoothstep(-0.05, 0.12, uSunDir.y) * (1.0 - uSkyParams.w * 0.7);
        float towardSun = pow(max(dot(dir, uSunDir), 0.0), 4.0);
        // In shade, the sky's light (and the city's, from under it at night);
        // where a head faces the sun, the sun's on top of that.
        vec3 deep = uFogColour * 0.34 + mix(uHorizon, uZenith, 0.5) * 0.16 + uSmokeColour * 0.9;
        // Whether the sun reaches the fog where the eye meets it: at its top
        // along the ray (from above), or where the ray ends (from inside) -
        // not the ground under it. In a tower's shadow the fog has only the
        // sky's light, and with the sun low that is most of its light gone:
        // the towers lay long grey bands across a sunlit sea of fog.
        float fogTop = 6.0 + mcFloorFogHeight() * 1.2;
        vec3 seenAt = worldPos;
        if (uCameraPos.y > fogTop && dir.y < -0.001) {
            seenAt = uCameraPos + dir * min((uCameraPos.y - fogTop) / -dir.y, dist);
        }
        float shade = mcTerrainSun(seenAt);
        // (The sun on the cloud at the scale it lights the rest of the world:
        // the city's surfaces take about 0.16 of it times their albedo, and a
        // cloud's is about three quarters; a little more looking toward it,
        // where the cloud scatters forward. Brighter, it was a snowfield.)
        vec3 lit = deep + uFogColour * 0.25 * shade +
                   uSunColour * shade * (0.09 + 0.08 * towardSun) * sunUp;
        vec3 milk = mix(deep, lit, upper);
        milk *= mix(mix(1.0, 0.55, sunUp), 1.0, shade);
        // At night it is not milk: the sky gives it almost nothing, and the
        // city lights it from beneath through however much of it lies
        // between - structure, not a flat glow.
        float night = 1.0 - smoothstep(-0.12, 0.06, uSunDir.y);
        vec3 fromBelow = uFogColour * 0.12 + mix(uHorizon, uZenith, 0.5) * 0.06 + uSmokeColour * (0.12 + 1.2 * below);
        milk = mix(milk, fromBelow, night);
        colour = mix(milk, colour, exp(-floorTau));
    }
    return colour;
}

// ---------------------------------------------------------- the radioactive sea --
// The air over it (world/sea.hpp): up to some ten kilometres of it shine by themselves, blue, strongest at the water, in a haze that lies lower and
// reaches a little way inland. What the eye gets of it along a way `len` metres long, and in `pass` how much of what is behind comes through.
const vec3 MC_SEA_BLUE = vec3(0.055, 0.31, 1.0);
vec3 mcSeaAir(vec3 dir, float len, out float pass) {
    pass = 1.0;
    if (uSeaOrg.z <= 0.0) return vec3(0.0);
    vec2 a = mcSeaUv(uCameraPos.xz);
    vec2 b = vec2(dot(dir.xz, uSeaUv.xy), dot(dir.xz, uSeaUv.zw));
    // The ground falls away under a straight way: how high it runs is c + m t + k t t.
    float c = max(uCameraPos.y, 0.0), m = dir.y, k = max(uDrop * dot(dir.xz, dir.xz), 1e-13);
    float t0 = 0.0, t1 = len;
    const float kTop = 15000.0;
    float disc = m * m - 4.0 * k * (c - kTop);
    if (disc <= 0.0) return vec3(0.0);
    float q = -0.5 * (m + (m < 0.0 ? -1.0 : 1.0) * sqrt(disc));
    float r1 = q / k, r2 = (c - kTop) / (abs(q) > 1e-9 ? q : 1e-9);
    t0 = max(t0, min(r1, r2));
    t1 = min(t1, max(r1, r2));
    if (len > 1.0e6 && m < 0.0) {   // (nothing drawn there: down to the ground)
        float low = m * m - 4.0 * k * c;
        if (low > 0.0) t1 = min(t1, 2.0 * c / (-m + sqrt(low)));
    }
    // Within the sea's picture.
    vec2 inv = 1.0 / (abs(b) + 1e-12) * vec2(b.x < 0.0 ? -1.0 : 1.0, b.y < 0.0 ? -1.0 : 1.0);
    vec2 e0 = -a * inv, e1 = (1.0 - a) * inv;
    vec2 lo = min(e0, e1), hi = max(e0, e1);
    t0 = max(t0, max(lo.x, lo.y));
    t1 = min(t1, min(hi.x, hi.y));
    if (t1 <= t0) return vec3(0.0);

    // By day the sun lights the haze and the dust in it, and the shine is lost in that.
    vec3 dusty = uFogColour * vec3(1.04, 0.97, 0.86);
    vec3 sum = vec3(0.0);
    float clear = exp(-t0 / 420000.0);
    const int kSteps = 14;
    float from = t0;
    for (int i = 0; i < kSteps; ++i) {
        float s = float(i + 1) / float(kSteps);
        float to = t0 + (t1 - t0) * s * s;
        float at = 0.5 * (from + to), km = (to - from) * 0.001;
        float y = max(c + m * at + k * at * at, 0.0);
        vec4 here = textureLod(uSeaMap, a + b * at, 0.0);
        float tau = here.g * exp(-y / 1900.0) * km / 26.0;
        float shine = here.r * exp(-y / 3300.0) * km / 26.0 * uSeaOrg.z;
        float through = exp(-tau);
        float mean = tau > 1e-3 ? (1.0 - through) / tau : 1.0;
        sum += pass * clear * (MC_SEA_BLUE * shine * mean + dusty * (1.0 - through));
        pass *= through;
        clear *= exp(-km / 420.0 * exp(-y / 8000.0));
        from = to;
    }
    return sum;
}

// The light of it on what faces it: the slopes round it, by how near and how high they are.
vec3 mcSeaLight(vec3 at, vec3 normal) {
    if (uSeaOrg.z <= 0.0) return vec3(0.0);
    vec2 to = textureLod(uSeaMap, mcSeaUv(at.xz), 0.0).ba;
    float strength = length(to);
    if (strength < 0.002) return vec3(0.0);
    float facing = max(dot(normal, normalize(vec3(to.x, strength * 0.12, to.y))), 0.0);
    return MC_SEA_BLUE * (uSeaOrg.z * strength * (0.12 + 0.88 * facing) * exp(-max(at.y, 0.0) / 30000.0) * (12.0 + 75.0 * smoothstep(0.0, 9000.0, at.y)));   // (the higher it stands the more of the sea it sees)
}

// The swell of the open sea: long waves from a few sides, none of them regular. Metres, 0 at the highest crest; `slope` its slopes.
float mcSwellAt(vec2 q, float t, out vec2 slope) {
    slope = vec2(0.0);
    float h = 0.0;
    float bend = mcValueNoise(q / 870.0) * 9.0 + mcValueNoise(q / 310.0 + 17.0) * 3.0;
    float length_ = 610.0, tall = 1.7, turn = 0.5;
    for (int i = 0; i < 5; ++i) {
        vec2 d = vec2(cos(turn), sin(turn));
        float k = 6.2831853 / length_;
        float f = k * dot(q, d) - sqrt(9.81 * k) * t + bend * (0.6 + 0.3 * float(i));
        float set_ = 0.45 + 1.1 * mcValueNoise(q / (length_ * 3.1) + float(i) * 11.0);
        h += tall * set_ * (sin(f) - 1.0);
        slope += d * (k * tall * set_ * cos(f));
        length_ *= 0.66;
        tall *= 0.64;
        turn += 1.1 + 0.9 * float(i);
    }
    return h;
}

float mcSwell(vec2 q, out vec2 slope) { return mcSwellAt(q, uTime, slope); }

// The great waves: walls of water that run in towards the shore, one every kilometre and a half, most of them low, some high, a few enormous.
// Each is uneven along its length, steep in front and long behind. uSeaWave: xy the way they run, z how high (0: none), w debug.
uniform vec4 uSeaWave;
float mcRogue(vec2 q, float t, out vec2 slope) {
    slope = vec2(0.0);
    if (uSeaWave.z <= 0.0) return 0.0;
    vec2 d = uSeaWave.xy;
    float across = dot(q, vec2(-d.y, d.x));
    float x = dot(q, d) - 24.0 * t + (mcValueNoise(vec2(across / 700.0, 3.0)) - 0.5) * 260.0;
    float n = floor(x / 1500.0), u = x - (n + 0.5) * 1500.0;   // metres from this one's crest, ahead of it positive
    float pick = mcHash12(vec2(mod(n, 97.0), 7.0));
    float tall = pick < 0.45 ? 6.0 : pick < 0.78 ? 17.0 : 44.0;
    tall *= (0.5 + mcValueNoise(vec2(across / 430.0 + mod(n, 31.0) * 13.0, 0.5))) * uSeaWave.z;
    float wide = u > 0.0 ? 0.4 * tall + 16.0 : 1.9 * tall + 70.0;
    float g = u / wide, h = tall * exp(-g * g);
    slope = d * (-2.0 * g / wide * h);
    return h;
}

// What stands in the sea near by, as the water feels it (render/seaworks bakes it from the structures' own members): r against a side of one,
// g in the wake behind, b heaped up before it, a how stirred (falling away outward).
uniform sampler2D uObstacle;
uniform vec4 uObstacleBox;   // the corner x, z; 1 / its side; on
vec4 mcObstacle(vec2 xz) {
    if (uObstacleBox.w <= 0.0) return vec4(0.0);
    vec2 uv = (xz - uObstacleBox.xy) * uObstacleBox.z;
    vec2 edge = min(uv, 1.0 - uv);
    if (min(edge.x, edge.y) <= 0.0) return vec4(0.0);
    return textureLod(uObstacle, uv, 0.0) * smoothstep(0.0, 0.08, min(edge.x, edge.y));
}

vec3 mcApplyAtmosphere(vec3 colour, vec3 worldPos) {
    vec3 seen = mcPlainAir(colour, worldPos);
    if (uSeaOrg.z <= 0.0) return seen;
    vec3 way = worldPos - uCameraPos;
    way.y -= dot(way.xz, way.xz) * uDrop;
    float len = length(way);
    if (len < 1.0) return seen;
    float pass;
    vec3 shine = mcSeaAir(way / len, len, pass);
    return seen * pass + shine;
}


// ------------------------------------------------------- the tone curve --

// ACES, fitted. Keeps a neon sign from clipping to white while leaving the
// shadows deep enough that night still reads as night (spec 86).
vec3 mcToneMap(vec3 x) {
    const float a = 2.51, b = 0.03, c = 2.43, d = 0.59, e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

vec3 mcLinearToSRGB(vec3 c) {
    return mix(c * 12.92, 1.055 * pow(max(c, vec3(0.0)), vec3(1.0 / 2.4)) - 0.055,
               step(vec3(0.0031308), c));
}

// A cheap ordered dither, applied just before the 8-bit write. Without it
// the night sky's gradient bands badly.
vec3 mcDither(vec3 colour, vec2 fragCoord) {
    float n = mcHash12(fragCoord) - 0.5;
    return colour + n * (1.0 / 255.0);
}

// ------------------------------------------------------- the NOIR print --
// NOIR prints the picture as a cheap comic book does, in eight inks: white,
// black, and six colours kept for a few things - a sign, a fire, a beacon,
// the grass of the dead. Those write their ink into the scene's second
// target (premultiplied: the ink times how much of it, that much in alpha);
// the composite matches it to the nearest ink and prints it two-tone, the
// rest black and white. Only near the eye: past a kilometre the city is
// printed black and white whatever it is.
const vec3 MC_INK_YELLOW = vec3(1.0, 0.86, 0.0);
const vec3 MC_INK_ORANGE = vec3(1.0, 0.45, 0.0);
const vec3 MC_INK_RED = vec3(0.9, 0.04, 0.05);
const vec3 MC_INK_BLUE = vec3(0.04, 0.24, 0.9);   // police blue
const vec3 MC_INK_INDIGO = vec3(0.24, 0.04, 0.5);
const vec3 MC_INK_GREEN = vec3(0.03, 0.3, 0.1);   // dark green
const vec3 MC_INK_WHITE = vec3(1.0);

// world::MassInk: 1 its own colour (left to the composite to match), 2 on
// the colours themselves.
vec3 mcInkColour(int code, vec3 own) {
    if (code == 2) return MC_INK_RED;
    if (code == 3) return MC_INK_BLUE;
    if (code == 4) return MC_INK_YELLOW;
    if (code == 5) return MC_INK_ORANGE;
    if (code == 6) return MC_INK_INDIGO;
    if (code == 7) return MC_INK_GREEN;
    float m = max(max(own.r, own.g), max(own.b, 1e-4));
    return own / m;
}

// How much of its ink a thing keeps at `dist` metres from the eye.
float mcInkReach(float dist) { return 1.0 - smoothstep(900.0, 1000.0, dist); }
