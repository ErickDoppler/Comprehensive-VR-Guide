// The inside of the vehicle. Spec 101 and 102: a glass canopy that
// responds to the city outside it, instruments that read against both a
// noon sky and a neon street, and a frame that never takes more of the
// view than it has to.

in vec3 vWorld;
in vec3 vNormal;
in vec3 vLocal;
in vec3 vNormalLocal;
in vec2 vUV;
in vec4 vColour;
flat in vec4 vParams;

uniform float uGlassPass;   // 1 while drawing the canopy, 0 for the shell
// 1 when the cabin is seen from outside, through the hull's glass: then it
// is part of the world, not the cockpit layer (alpha 0) the HUD and the
// speed blur leave alone.
uniform float uOutside;
uniform float uRainOnGlass; // 0..1, separate from the weather so it can lag
// The glass, in the vehicle's frame: where the eye is, where the sun and
// moon are, how hard the air runs over it (0 parked, 1 flat out), and
// up to eight marks of damage - each a direction from the eye and a size
// in metres, then its kind (0 scratches, 1 spider, 2 bullet hole, 3 burst),
// a seed and how far it has healed.
uniform vec3 uEyeLocal;
uniform vec3 uCubeCentre;   // where the cabin's cubemap was taken from, in the vehicle's frame
uniform vec3 uSunLocal;
uniform vec3 uMoonLocal;
uniform float uGlassFlow;
// The water on the glass (render/canopyrain.hpp): its elements, the cells
// they are listed under, and the lists; the microdroplets and the film.
uniform sampler2D uDropData;
uniform sampler2D uDropCells;
uniform sampler2D uDropIndex;
// The soot on the glass (render/canopyrain.hpp): optical depth by direction
// from the eye, yaw [-pi, pi] across, pitch [-1.3, 1.5] up.
uniform sampler2D uSootMap;
uniform float uSootOn;

// How much of a mark is still to heal at `r` from its middle, while the
// crew mends it: from the outer edge of the damage in to the impact point
// (GlassDamageModel.docx 12.3, a crack's growth P(g) = P0 + g (P1 - P0)
// run backwards, g = 1 - healed): the tips of the cracks close first, the
// spider's centre last - not the whole mark fading at once.
float healFront(float r, float reach, float healedFrac) {
    float front = reach * (1.0 - healedFrac);
    float soft = reach * 0.05 + 0.0005;
    return 1.0 - smoothstep(front - soft, front, r);
}
uniform int uDropCount;
uniform float uGlassMicro;
uniform float uGlassFilm;
uniform int uGlassMarkCount;
// The damage on the glass, up to 2000 marks, a row of uMarkData each: its
// place on the inside of the glass (vehicle frame) and size in metres; the
// glass's outward normal there and which pane it is in; its kind, seed,
// how far it has healed and its stage. A grid over them (uMarkOrigin, cells
// of uMarkCell metres, uMarkDims of them) lists for each cell the marks
// that can reach into it: uMarkCells the first and the count, uMarkIndex
// the marks.
uniform sampler2D uMarkData;
uniform sampler2D uMarkCells;
uniform sampler2D uMarkIndex;
uniform vec3 uMarkOrigin;
uniform float uMarkCell;
uniform vec3 uMarkDims;
// The scene behind the canopy, copied before it is drawn, so broken glass
// and raindrops can show it bent; and the size of the image.
uniform sampler2D uBackdrop;
uniform float uBackdropOn;
// The vehicle's placing, for turning directions in its frame into the world.
uniform mat4 uModel;
// The cabin as its glass sees it: a cubemap from the eye along the
// vehicle's axes, the cabin's light in colour and its distance from the eye
// in alpha (0 where there is none, out through the glass).
uniform samplerCube uCabinCube;
uniform float uCabinCubeOn;
// The cabin from the sun: a depth map of the shell, in the vehicle's frame,
// for the shadows the frames, the sill and the dash cast inside it.
uniform sampler2DShadow uCabinShadow;
uniform mat4 uCabinShadowMatrix;
uniform float uCabinLightOn;
// Drawing the shell into the shadow map (depth only) or into the cubemap
// (alpha is the distance from the eye).
uniform float uDepthOnly;
uniform float uCubeDistance;
// How much of the sun's disc the world leaves in view (one texel).
uniform sampler2D uSunVisible;
// The eye in the world (the cockpit is drawn about it, so uCameraPos is
// nought here), for whether the vehicle is in the mountains' shadow.
uniform vec3 uEyeWorld;
uniform vec2 uViewSize;
// The screens: their contents side by side, the camera picture, and
// whether each is there yet (x the contents, y the picture).
uniform sampler2D uDisplays;
// The three screens, as (centre, half-width, half-height) in the vehicle's
// frame, for their reflection in the glass; none when uScreenCount is 0.
uniform int uScreenCount;
uniform vec3 uScreenC[3];
uniform vec3 uScreenU[3];
uniform vec3 uScreenV[3];
uniform sampler2D uCameraFeed;
uniform float uFeedThermal;   // 1: the thermal camera - white hot
uniform vec2 uDisplayState;
// The control under the pointer: a rectangle in the vehicle's frame, and
// 1 while pointed at, 2 while pressed.
uniform vec3 uHoverCentre;
uniform vec3 uHoverU;
uniform vec3 uHoverV;
uniform float uHoverGlow;

// Two outputs, for the canopy's blend: what a surface sends to the eye, and
// (the glass only) what it lets through of the scene behind it.
layout(location = 0, index = 0) out vec4 fragColour;
layout(location = 0, index = 1) out vec4 fragTransmit;
uniform float uSheet;   // 1: the cockpit on a sheet of its own (a headset): the alpha is then how much of the world shows through

const int CK_PANEL = 0;
const int CK_FRAME = 1;
const int CK_INSTRUMENT = 2;
const int CK_GLASS = 3;
const int CK_FABRIC = 4;
const int CK_DISPLAY = 5;
const int CK_LIGHT = 6;


// The alpha a surface writes: 0 in the cockpit view (it moves with the eye,
// so the composite leaves it out of the speed smear), 1 seen from outside,
// and its distance from the eye while drawn into the cabin's cubemap.
float outsideAlpha() {
    return uCubeDistance > 0.5 ? length(vWorld - uCameraPos) : uOutside;
}

// How much of the sun reaches a point of the cabin: it comes in only through
// the glass, so the frames, the sill, the roof and the dash shade what is
// behind them (the shadow map of the shell). Softened over a few texels.
float cabinSun(vec3 p, vec3 n) {
    if (uCabinLightOn < 0.5) return 1.0;
    vec4 c = uCabinShadowMatrix * vec4(p + n * 0.006, 1.0);
    vec3 s = c.xyz / c.w * 0.5 + 0.5;
    if (any(lessThan(s.xy, vec2(0.0))) || any(greaterThan(s.xy, vec2(1.0)))) return 1.0;
    const float kTexel = 1.0 / 1024.0;
    float lit = 0.0;
    for (int j = -1; j <= 1; ++j) {
        for (int i = -1; i <= 1; ++i) {
            lit += texture(uCabinShadow, vec3(s.xy + vec2(float(i), float(j)) * kTexel * 1.5, s.z - 0.0008));
        }
    }
    return lit / 9.0;
}

// GGX microfacet specular for the sun, with Schlick's Fresnel and Smith's
// shadowing: the response of a dielectric surface - plastic, paint, rubber,
// fabric - of the given roughness, as radiance per unit of irradiance.
float cabinSpecular(vec3 n, vec3 v, vec3 l, float roughness) {
    vec3 h = normalize(v + l);
    float a = roughness * roughness;
    float a2 = a * a;
    float noh = max(dot(n, h), 0.0);
    float nov = max(dot(n, v), 1e-3);
    float nol = max(dot(n, l), 0.0);
    float d = noh * noh * (a2 - 1.0) + 1.0;
    float D = a2 / max(3.14159 * d * d, 1e-6);
    float k = (roughness + 1.0) * (roughness + 1.0) / 8.0;
    float G = nov / (nov * (1.0 - k) + k) * nol / (nol * (1.0 - k) + k);
    float F = 0.04 + 0.96 * pow(1.0 - max(dot(h, v), 0.0), 5.0);
    return D * G * F / max(4.0 * nov * nol, 1e-4) * nol;
}

// The light the screens throw on the cabin round them: each an area of its
// average colour, falling off with the square of the distance and with the
// angle on both sides.
vec3 screenLight(vec3 p, vec3 n) {
    vec3 sum = vec3(0.0);
    for (int s = 0; s < 3; ++s) {
        if (s >= uScreenCount) break;
        vec3 C = uScreenC[s];
        vec3 sn = normalize(cross(uScreenU[s], uScreenV[s]));
        if (dot(sn, uEyeLocal - C) < 0.0) sn = -sn;
        vec3 d = C - p;
        float d2 = dot(d, d);
        vec3 l = d * inversesqrt(max(d2, 1e-6));
        float area = 4.0 * length(uScreenU[s]) * length(uScreenV[s]);
        float cosS = max(dot(sn, -l), 0.0);
        float cosP = max(dot(n, l), 0.0);
        vec3 average = mcSRGBToLinear(clamp(textureLod(uDisplays, vec2((float(s) + 0.5) / 3.0, 0.5), 9.0).rgb, 0.0, 1.0));
        sum += average * 0.9 / max(uExposure, 0.05) * area * cosS * cosP / (3.14159 * d2 + area);
    }
    return sum;
}

// ------------------------------------------------- the glass's optics --
// The canopy is acrylic (PMMA). Its index, with the little dispersion it
// has across red, green and blue (Cauchy fit for PMMA - estimates good to
// the third decimal), and its thickness (an estimate for a canopy of this
// size; configurable here).
const float kGlassN = 1.490;
const vec3 kGlassNrgb = vec3(1.4875, 1.4910, 1.4970);
const vec3 kLambdaUm = vec3(0.650, 0.530, 0.450);   // the wavelengths those stand for
const float kGlassThickness = 0.010;

// What fraction of the light inside the glass a thin gap in it reflects -
// a crack's air gap, or a delamination's - for light meeting it at cosI,
// across a gap gapUm micrometres wide filled with a medium of index nGap
// (air 1.0; water 1.33 when rain has got into it), red, green and blue.
//  - Beyond the critical angle the first face reflects totally; but across
//    a gap narrower than about a wavelength some of the light tunnels
//    through to the far side (frustrated total internal reflection), so a
//    tight crack is only a partial mirror. Transmission across the gap
//    taken as exp(-2 kappa g), kappa the evanescent wave's decay rate.
//  - Below it, the two faces of the gap reflect as a thin film: the Airy
//    sum, with the phase between the two reflections set by the gap's
//    optical thickness against the wavelength - the interference colours
//    of a thin gap. A gap wider than the light's coherence (a few
//    micrometres for daylight) averages out to the incoherent sum.
vec3 gapReflectance(float cosI, float gapUm, float nGap) {
    vec3 R;
    float sinI2 = max(1.0 - cosI * cosI, 0.0);
    for (int c = 0; c < 3; ++c) {
        float n = kGlassNrgb[c] / nGap;
        float lambda = kLambdaUm[c] / nGap;          // in the gap's medium
        float sinT2 = n * n * sinI2;
        if (sinT2 >= 1.0) {
            float kappa = 6.2832 / lambda * sqrt(sinT2 - 1.0);
            R[c] = 1.0 - exp(-2.0 * kappa * gapUm);
        } else {
            float cosT = sqrt(1.0 - sinT2);
            // Fresnel, unpolarised, from the glass into the gap.
            float rs = (n * cosI - cosT) / (n * cosI + cosT);
            float rp = (cosI - n * cosT) / (cosI + n * cosT);
            float r1 = 0.5 * (rs * rs + rp * rp);
            float phase = 12.566 * gapUm * cosT / lambda;
            float coherent = 2.0 * r1 * (1.0 - cos(phase)) / max(1.0 + r1 * r1 - 2.0 * r1 * cos(phase), 1e-5);
            float incoherent = 2.0 * r1 / (1.0 + r1);
            R[c] = mix(coherent, incoherent, smoothstep(1.5, 4.0, gapUm));
        }
    }
    return clamp(R, 0.0, 1.0);
}

// From a point on the glass along a direction (both in the vehicle's
// frame), into the cabin: marched against how far the cabin is from the eye
// in each direction (the cubemap's alpha). The first step further from the
// eye than the cabin there has gone into it; that surface is what is seen.
// A ray that passes behind something the eye cannot see past has met the
// cabin somewhere the probe cannot see: it takes the cabin's dim average
// there (a limit of a probe at the eye). False when the ray meets nothing -
// it leaves through the dome.
bool traceCabin(vec3 p, vec3 dir, float rough, out vec3 seen) {
    seen = vec3(0.0);
    if (uCabinCubeOn < 0.5) return false;
    const int kSteps = 18;
    const float kReach = 4.5;
    float prevT = 0.0;
    for (int i = 1; i <= kSteps; ++i) {
        float t = kReach * pow(float(i) / float(kSteps), 1.7);
        vec3 d = p + dir * t - uCubeCentre;
        float wall = textureLod(uCabinCube, d, 0.0).a;
        if (wall > 0.0 && length(d) >= wall) {
            float a = prevT, b = t;
            for (int k = 0; k < 4; ++k) {
                float m = 0.5 * (a + b);
                vec3 dm = p + dir * m - uCubeCentre;
                float wm = textureLod(uCabinCube, dm, 0.0).a;
                if (wm > 0.0 && length(dm) >= wm) b = m; else a = m;
            }
            vec3 dh = p + dir * b - uCubeCentre;
            float wh = textureLod(uCabinCube, dh, 0.0).a;
            float onSurface = 1.0 - smoothstep(0.06, 0.25, length(dh) - wh);
            vec3 cabin = textureLod(uCabinCube, dh, rough * 30.0).rgb;
            vec3 unseen = textureLod(uCabinCube, dh, 6.0).rgb * 0.5;
            seen = mix(unseen, cabin, onSurface);
            return true;
        }
        prevT = t;
    }
    return false;
}

// The light arriving from out in the world along a direction (vehicle
// frame): what the frame already shows that way, where that direction is
// on the screen - towers, the city's lights, the sun as drawn - and
// otherwise the sky, with the sun's disc smeared by `rough`. (Screen space
// for the world is a documented limit: what is off the screen is sky.)
vec3 worldAlong(vec3 dirLocal, float rough) {
    vec3 w = normalize(mat3(uModel) * dirLocal);
    if (uBackdropOn > 0.5) {
        vec4 clip = uViewProj * vec4(w, 0.0);
        if (clip.w > 1e-4) {
            vec2 uv = clip.xy / clip.w * 0.5 + 0.5;
            if (all(greaterThan(uv, vec2(0.002))) && all(lessThan(uv, vec2(0.998)))) {
                vec4 b = textureLod(uBackdrop, uv, 0.0);
                if (b.a > 0.5) return b.rgb;          // the world, not the cockpit
            }
        }
    }
    vec3 sky = mcSkyColourFast(w);
    float sunHere = smoothstep(-0.003, 0.003, w.y + uSkyExtra.x) * (1.0 - uSkyParams.w * 0.7) *
                    mcTerrainSun(uEyeWorld);
    float spread = max(0.0055, rough * 0.4);
    float ang = length(w - uSunDir);
    sky += uSunColour * 40.0 * (0.0055 * 0.0055) / (2.0 * spread * spread) *
           exp(-ang * ang / (2.0 * spread * spread)) * sunHere;
    return sky;
}

// Whatever lies along a direction from a point on the glass: the cabin if
// the ray meets it, the world if it leaves through the dome.
vec3 radianceAlong(vec3 p, vec3 dir, float rough) {
    vec3 cabin;
    if (traceCabin(p, dir, rough, cabin)) return cabin;
    return worldAlong(dir, rough);
}

// The same, cheaply, for the small reflectors - crack faces and the parted
// plies - of which a shattered patch has one or more in every pixel: the
// cabin's cubemap looked up along the direction as if from the eye, not
// marched from the glass. The glass is a metre or less from the eye, so
// what this loses is parallax a hairline face cannot show; it saves the
// 22-step march per face, which in a shattered patch cost a frame its
// rate.
vec3 radianceAlongNear(vec3 dir, float rough) {
    if (uCabinCubeOn > 0.5) {
        vec4 c = textureLod(uCabinCube, dir, 0.0);
        if (c.a > 0.0) return textureLod(uCabinCube, dir, 1.5 + rough * 20.0).rgb;
    }
    return worldAlong(dir, rough);
}

// One crack inside the glass, met by the eye's ray. The crack stands on a
// line in the glass (2D, in the mark's frame t1/t2: `tangent`, and the
// pixel's signed distance from it, `delta`, metres), opens at one surface -
// the inner (radial cracks, which start on the side bent into tension) or
// the outer (`opensOuter`: the ring cracks round an impact) - and runs
// `depth` of the way through, leaning by `tilt` from upright.
//  - Where the pixel sees it, and how wide, follows from the refracted ray,
//    the thickness and the angle of view: a hairline edge-on, a ribbon
//    seen obliquely.
//  - Once the blow has passed, the glass springs back and the crack's faces
//    close up again, touching over most of the depth; only near the mouth,
//    held apart by the chips knocked out there, is it still open (estimated:
//    the gap falls as exp(-f / 0.12) over the fraction f of the depth). Across
//    a gap narrower than a wavelength the light tunnels straight through
//    (gapReflectance), so the deep part of the face is clear and only a
//    thin band near the opening reflects: the line is thin.
//  - What that band shows is whatever its mirrored ray finds once out of
//    the glass: through the outer face the world and the sun, through the
//    inner face the cabin, its screens and lamps. Where the mirrored ray is
//    trapped between the glass's faces it carries light guided along inside
//    the sheet, as in a fibre: sunlight and skylight that cracks and chips
//    have turned into the sheet, strongest when it runs the way the sun's
//    light runs along the glass, and tinted the faint blue-green of light
//    that has crossed a long path of glass.
//  - Where the crack meets its opening surface, the edge is chipped: a
//    narrow core that scatters the light falling on it every way, white,
//    the line the eye reads as the crack.
// Adds the light it sends to the eye to `light` and the share of the view
// it takes to `reflected`; returns how much of the pixel it covers.
const vec3 kGlassEdgeTint = vec3(0.80, 0.93, 1.0);   // estimate: long paths through window glass
float crackFace(float delta, vec2 tangent, vec3 t1, vec3 t2, vec3 P, vec3 Nout, vec3 dg, float sMax,
                float tilt, float depth, float opensOuter, float gapUm, float nGap, float rough,
                float footprint, float weight, inout vec3 light, inout vec3 reflected) {
    vec2 perp2 = vec2(-tangent.y, tangent.x);
    vec3 perp3 = t1 * perp2.x + t2 * perp2.y;
    perp3 = normalize(perp3 - Nout * dot(perp3, Nout));
    vec3 nC = normalize(perp3 * cos(tilt) + Nout * sin(tilt));
    float dn = dot(dg, nC);
    float dgN = max(dot(dg, Nout), 0.05);
    float c = max(cos(tilt), 0.2), s = sin(tilt);
    // The face spans depths hA..hB through the glass, opening at h0.
    float h0 = opensOuter > 0.5 ? kGlassThickness : 0.0;
    float hA = opensOuter > 0.5 ? kGlassThickness * (1.0 - depth) : 0.0;
    float hB = opensOuter > 0.5 ? kGlassThickness : kGlassThickness * depth;
    // The eye's ray reaches depth h at s = h / dgN along it, and is on the
    // face where delta = (h0 sin(tilt) - (h / dgN) dn) / cos(tilt).
    float dA = (h0 * s - hA / dgN * dn) / c;
    float dB = (h0 * s - hB / dgN * dn) / c;
    const float kHackle = 0.00003;                       // the face's own roughness
    float lo = min(dA, dB) - kHackle, hi = max(dA, dB) + kHackle;
    float cover = clamp((min(hi, delta + footprint * 0.5) - max(lo, delta - footprint * 0.5)) / footprint, 0.0, 1.0);
    // The chipped edge at the opening surface: where the ray crosses that
    // surface, a core some 80 um wide.
    float dCore = (h0 * s - h0 / dgN * dn) / c;
    const float kCore = 0.00008;
    float core = clamp((min(dCore + kCore, delta + footprint * 0.5) - max(dCore - kCore, delta - footprint * 0.5)) /
                       footprint, 0.0, 1.0);
    cover *= weight;
    core *= weight;
    if (cover <= 0.0 && core <= 0.0) return 0.0;

    float sunOn = smoothstep(-0.06, 0.05, uSunDir.y + uSkyExtra.x) * (1.0 - uSkyParams.w * 0.7) *
                  mcTerrainSun(uEyeWorld);
    if (cover > 0.0) {
        // How far into the crack this pixel looks, and how wide it is open there.
        float hHit = abs(dn) > 1e-4 ? (h0 * s - delta * c) / dn * dgN : h0;
        hHit = clamp(hHit, hA, hB);
        float f = abs(hHit - h0) / max(hB - hA, 1e-6);
        float gap = gapUm * exp(-f / 0.12);
        vec3 R = gapReflectance(abs(dn), gap, nGap);
        vec3 dr = reflect(dg, nC);
        vec3 seen = vec3(0.0);
        vec3 outDir = refract(dr, dot(dr, Nout) > 0.0 ? -Nout : Nout, kGlassN);
        if (dot(outDir, outDir) > 1e-6) {
            seen = dot(dr, Nout) > 0.0 ? worldAlong(outDir, rough) : radianceAlongNear(outDir, rough);
        } else {
            // Trapped: light guided along the sheet. Estimates (kGuidedSky,
            // kCouple) for how much skylight and sunlight the damage turns
            // into the sheet; the sun's share largest when its light runs
            // the way this light comes from, and with the sun low across
            // the glass, which gives its light the most run along it.
            const float kGuidedSky = 0.05;
            const float kCouple = 0.10;
            vec3 from = -(dr - Nout * dot(dr, Nout));
            vec3 sunRun = -(uSunLocal - Nout * dot(uSunLocal, Nout));
            float along = dot(from, from) > 1e-8 && dot(sunRun, sunRun) > 1e-8 ?
                          max(dot(normalize(from), normalize(sunRun)), 0.0) : 0.0;
            float across = 1.0 - abs(dot(uSunLocal, Nout));
            seen = (mcSkyColourFast(normalize(mat3(uModel) * Nout)) * kGuidedSky +
                    uSunColour * 0.1 * sunOn * kCouple * along * along * across + uSmokeColour * kGuidedSky) *
                   kGlassEdgeTint;
        }
        light += seen * R * cover;
        reflected += R * cover;
    }
    if (core > 0.0) {
        // The chips scatter what falls on them: the sky through the glass,
        // the sun when it is out, the city's glow and the cabin's light.
        // Albedo 0.5, white (an estimate).
        vec3 falling = mix(uHorizon, uZenith, 0.5) + uSmokeColour * 1.5 +
                       uSunColour * 0.1 * sunOn * (0.3 + 0.7 * abs(dot(uSunLocal, Nout)));
        light += falling * 0.5 * vec3(0.95, 0.98, 1.0) * core;
        reflected += vec3(core);
    }
    return max(cover, core);
}

// The direction of radial crack k of a web, in the web's own frame: evenly
// round, each nudged, and bunched towards one side (an oblique hit) by a
// slow wave - kept gentle enough (amplitude x order under one) that the
// order of the cracks round the centre never changes, so neighbours never
// cross and the concentric cracks can span between them.
float webRayAngle(float seed, int k, int rays, float warpAmp, float warpM, float warpPh) {
    vec2 h = mcHash22(vec2(seed * 1.71 + float(k) * 1.91, 7.7));
    float base = (float(k) + 0.5 + (h.x - 0.5) * 0.9) / float(rays) * 6.2832;
    return base + warpAmp * sin(base * warpM + warpPh);
}

// One straight piece of crack in a web: from `from` along `ang` for `len`
// (the web's frame - turned by `spin`, drawn out by the impact's stretch),
// seen from the pixel at q. Its signed distance and direction are carried
// back to the glass's own metres and its face is traced (crackFace). `jag`
// steps the line sideways in short irregular steps - the way a concentric
// crack runs between two radial ones; a radial crack, a fast fracture
// front, has none. The ends close (the gap narrows to the crack's tip).
float webSegment(vec2 q, vec2 from, float ang, float len, float jag, float seed,
                 float spin, vec2 sdir, vec2 sperp, float stretch,
                 vec3 t1, vec3 t2, vec3 P, vec3 Nout, vec3 dg, float sMax,
                 float tilt, float depth, float opensOuter, float gapUm, float nGap, float rough, float footprint, float weight,
                 inout vec3 light, inout vec3 reflected) {
    vec2 d = vec2(cos(ang), sin(ang));
    vec2 rel = q - from;
    float t = dot(rel, d);
    if (t < -0.003 || t > len + 0.003) return 0.0;
    float dW = rel.x * d.y - rel.y * d.x;          // across, towards (d.y, -d.x)
    if (jag > 0.0) dW += (mcValueNoise(vec2(t * 110.0, seed)) - 0.5) * jag;
    if (abs(dW) > 0.03 + footprint * 2.0) return 0.0;
    float phiW = ang - spin;
    vec2 pW = vec2(sin(phiW), -cos(phiW));
    vec2 gL = sdir * (pW.x / stretch) + sperp * pW.y;
    float scale = max(length(gL), 1e-4);
    vec2 nL = gL / scale;
    float ends = smoothstep(-0.003, 0.0, t) * (1.0 - smoothstep(len, len + 0.003, t));
    return crackFace(dW / scale, vec2(nL.y, -nL.x), t1, t2, P, Nout, dg, sMax, tilt, depth, opensOuter, gapUm, nGap, rough,
                     footprint, weight * ends, light, reflected);
}

void main() {
    fragTransmit = vec4(0.0);
    int material = int(vParams.x * 15.0 + 0.5);
    // Into the cabin's shadow map: depth only, and the glass casts none.
    if (uDepthOnly > 0.5) {
        if (material == CK_GLASS) discard;
        fragColour = vec4(0.0);
        return;
    }
    float gloss = vParams.y;
    float emission = vParams.z;
    float wear = vParams.w;

    vec3 N = normalize(vNormal);
    // Turned to face the eye, whichever way the triangle happens to be
    // wound: everything in here is seen from the inside.
    if (dot(N, uCameraPos - vWorld) < 0.0) N = -N;
    vec3 V = normalize(uCameraPos - vWorld);
    vec3 albedo = mcSRGBToLinear(vColour.rgb);

    if (material == CK_GLASS) {
        if (uGlassPass < 0.5) discard;

        // Everything about the canopy is worked out on the dome itself, in
        // the vehicle's frame: where on it this is (as yaw and pitch from
        // the eye, and as arc length in metres), its true curved normal,
        // and where the eye and the sun are.
        vec3 P = vLocal;
        vec3 Pd = normalize(P);
        // The glass's own curvature, as modelled: barrel, dome, windows.
        vec3 Nout = -normalize(vNormalLocal);
        vec3 Nin = -Nout;
        vec3 Vl = normalize(uEyeLocal - P);
        float yaw = atan(Pd.x, -Pd.z);
        float pitch = asin(clamp(Pd.y, -1.0, 1.0));
        vec2 arc = vec2(yaw * 1.1, pitch * 0.95);             // metres across the dome
        // How much glass one pixel covers: every fine line here is drawn
        // no thinner than that, and dimmed rather than broken up when it is
        // smaller, so nothing sparkles.
        float footprint = max(length(fwidth(P)), 1e-5);
        // What the glass does to the view through it, where it does
        // anything: a shift in the screen, a shading, and how much of the
        // pixel it governs (0 clear, 1 the bent view entirely).
        vec2 shift = vec2(0.0);
        float shade = 1.0;
        float region = 0.0;
        // Light the glass itself scatters or reflects towards the eye, which
        // adds to the view through it rather than covering it.
        vec3 additive = vec3(0.0);
        // What the glass lets through of the view behind it, colour by colour.
        vec3 transmit = vec3(1.0);

        // ---- the glass: an optical shell (docs: "Canopy light") ----
        // Two faces of acrylic a centimetre apart. From inside, the eye sees
        // through it the world behind - dimmed by what the two faces reflect
        // and tinted by what the acrylic absorbs on the way through - and in
        // it whatever lies along the mirrored ray: the cabin, where that ray
        // meets the cabin, and where it leaves through the dome, the sky and
        // the sun beyond it. Nothing is put on the glass that the glass
        // could not show from where it is.
        vec3 T = normalize(cross(vec3(0.0, 1.0, 0.0), Nout) + vec3(1e-4, 0.0, 0.0));
        vec3 B = cross(Nout, T);
        float cosI = clamp(dot(Nin, Vl), 0.0, 1.0);
        const float kF0 = 0.04;                   // acrylic, n = 1.49
        float Fface = kF0 + (1.0 - kF0) * pow(1.0 - cosI, 5.0);
        // Both faces, with the light going back and forth between them.
        float F = 2.0 * Fface / (1.0 + Fface);
        // The path through the acrylic, bent on the way in: longer at a
        // glancing angle, so the tint deepens towards the edges of the view.
        float cosT = sqrt(max(1.0 - (1.0 - cosI * cosI) / (1.49 * 1.49), 0.05));
        const float kThickness = 0.010;
        const vec3 kAbsorb = vec3(5.0, 4.2, 6.5);  // per metre: a faint warm grey
        transmit = exp(-kAbsorb * kThickness / cosT);

        float sunUp = smoothstep(-0.06, 0.05, uSunDir.y + uSkyExtra.x) * (1.0 - uSkyParams.w * 0.85) *
                      mcTerrainSun(uEyeWorld);
        vec3 lightColour = uSunColour * sunUp + uMoonColour * 0.2;
        float rake = pow(1.0 - abs(dot(uSunLocal, Nout)), 2.0);
        float ahead = pow(max(dot(-Vl, uSunLocal), 0.0), 6.0);
        float scratchLight = (rake * 0.7 + ahead * 1.6) * sunUp;

        // ---- dirt, laid along the dome ----
        // A film the air lays as it runs back over the canopy, and the rain
        // leaves as it dries: streaked along the flow and round the barrel
        // of the dome - so in the dome's own coordinates, the angle round
        // its long axis and the distance along it - and heavier low down,
        // towards the sill and the frames, where it collects. Far too thin
        // to see in itself; only the sun shining through it shows it.
        float around = atan(P.x, P.y + 0.6) * 0.9;         // metres round the barrel
        float alongFlow = P.z;
        float streak = mcFbm(vec2(around * 26.0, alongFlow * 2.2), 3);
        float blotch = mcFbm(vec2(around, alongFlow) * 5.0 + 3.1, 3);
        float low = 1.0 - smoothstep(0.05, 0.6, vUV.y);         // height above the glass's foot
        float dirt = 0.12 + smoothstep(0.4, 0.8, streak * 0.55 + blotch * 0.45) * (0.35 + 0.65 * low);
        float film = dirt;

        // ---- what the glass reflects ----
        vec3 R = reflect(-V, N);
        vec3 Rl = reflect(-Vl, Nin);
        vec3 Rw = normalize(mat3(uModel) * Rl);
        float rough = 0.015 + dirt * 0.03;
        vec3 env = mcSkyColourFast(Rw);        // the sky that way, for the water on the glass
        // Whatever lies along the mirrored ray: the cabin where the ray meets
        // it (traceCabin), and where it leaves through the dome untouched,
        // the world that way - the sky, the sun's disc smeared a little by
        // the dirt (which over the curve of the dome draws out into an arc),
        // and the frame's own picture of the city where that is on screen.
        vec3 seen = radianceAlong(P, Rl, rough);
        vec3 colour = seen;
        float alpha = F;

        // ---- light the wear scatters ----
        // The sun shining through the dirt film towards the eye: strongly
        // forward, so only round the sun - a soft, uneven glow that follows
        // the streaks - and nothing anywhere else.
        float towardSun = dot(-Vl, uSunLocal);
        float haloLight = smoothstep(-0.06, 0.05, uSunDir.y + uSkyExtra.x) * (1.0 - uSkyParams.w * 0.7) *
                          texture(uSunVisible, vec2(0.5)).r *     // nothing lights it if a tower hides the sun
                          mcTerrainSun(uEyeWorld);                // or the mountains do
        const float kG = 0.75;
        float hg = (1.0 - kG * kG) / (12.566 * pow(1.0 + kG * kG - 2.0 * kG * towardSun, 1.5));
        vec3 sunE = uSunColour * 0.314 * haloLight;          // the shading's own scale
        additive += sunE * hg * dirt * 0.03 / max(cosI, 0.2);
        // Scratches: few, and seen only against a bright light. A scratch
        // scatters the light that meets it into a cone round its own line,
        // so it shows when it lies square across (sun + eye) in the plane of
        // the glass: round the sun, the few that lie across the line to it
        // light up and gather into arcs; anywhere else, nothing.
        vec3 g = uSunLocal + Vl;
        vec2 gp = vec2(-dot(g, T), dot(g, B));
        float gLen = length(gp);
        float lineLight = 1.8 * exp(-gLen / 0.12);
        if (haloLight > 0.01 && lineLight > 0.004) {
            vec2 across2 = gp / max(gLen, 1e-4);
            const float kCell = 0.012;
            vec2 q = arc / kCell;
            vec2 cell = floor(q);
            float lines = 0.0;
            for (int n = 0; n < 9; ++n) {
                vec2 id = cell + vec2(float(n % 3 - 1), float(n / 3 - 1));
                vec2 h = mcHash22(id + 3.7);
                vec2 h2 = mcHash22(id + 11.3);
                if (h2.y < 0.8) continue;                       // most of the glass is clean
                vec2 dir = vec2(cos(h.x * 6.2832), sin(h.x * 6.2832));
                float square = 1.0 - smoothstep(0.015, 0.06, abs(dot(dir, across2)));
                if (square <= 0.0) continue;
                vec2 rel = (q - (id + 0.1 + h2 * 0.8)) * kCell;
                float along = dot(rel, dir);
                float dist = abs(dot(rel, vec2(-dir.y, dir.x)));
                float len = 0.004 + h.y * 0.009;
                const float width = 0.00008;
                lines += (1.0 - smoothstep(width, width + footprint, dist)) *
                         min(1.0, (width * 2.0 + footprint * 0.15) / footprint) *
                         (1.0 - smoothstep(len * 0.5, len, abs(along))) * square * (0.4 + 0.6 * h.y);
            }
            additive += sunE * 3.2 * lines * lineLight;
        }

        // ---- water on the glass ----
        // The drops are simulated (render/canopyrain.cpp) and found here by
        // direction from the eye: beads, the wet trails they leave, and the
        // splashes of rain that hits at speed. A bead is a spherical cap of
        // water - a lens that shows the scene around it small and upside
        // down, dark at its steep rim, with a point of light on the side
        // toward the sun. Under them, microdroplets too many to track.
        // What the water does to whatever is behind it here (the cracks):
        vec2 dropBend = vec2(0.0);
        float dropCover = 0.0, dropSpec = 0.0;
        if (uDropCount > 0 || uGlassMicro > 0.01) {
            // The direction sphere's own frame here, and how a step across
            // it maps to pixels: the lensing is done in pixels, so a drop
            // bends the view the same way at any distance.
            vec3 Ty = vec3(cos(yaw), 0.0, sin(yaw));
            vec3 Tp = vec3(-sin(yaw) * sin(pitch), cos(pitch), cos(yaw) * sin(pitch));
            vec3 dPx = dFdx(Pd), dPy = dFdy(Pd);
            mat2 J = mat2(dot(dPx, Ty), dot(dPx, Tp), dot(dPy, Ty), dot(dPy, Tp));
            float det = J[0][0] * J[1][1] - J[1][0] * J[0][1];
            mat2 Jinv = abs(det) > 1e-14 ? inverse(J) : mat2(0.0);
            float pixelAngle = sqrt(abs(det)) + 1e-6;   // radians a pixel spans

            float H = 0.0;           // the tallest water here, in its own radii
            vec2 G = vec2(0.0);      // its slope
            vec2 qOff = vec2(0.0);   // where this is from that drop's centre
            float beadCover = 0.0, trailWet = 0.0, splash = 0.0;
            float beadR = 0.0;      // how far out in its bead this is, 0..1
            // The soot each kind carries (rain that fell through smoke).
            float beadSoot = 0.0, trailSoot = 0.0, splashSoot = 0.0;
            if (uDropCount > 0) {
                ivec2 cell = ivec2(floor((yaw + 3.14159265) / (6.2831853 / 512.0)),
                                   floor((pitch + 1.3) / (2.8 / 256.0)));
                cell.x = (cell.x % 512 + 512) % 512;
                if (cell.y >= 0 && cell.y < 256) {
                    vec2 sc = texelFetch(uDropCells, cell, 0).xy;
                    int start = int(sc.x + 0.5);
                    int n = min(int(sc.y + 0.5), 24);
                    for (int k = 0; k < 24; ++k) {
                        if (k >= n) break;
                        int at = start + k;
                        int e = int(texelFetch(uDropIndex, ivec2(at % 1024, at / 1024), 0).r + 0.5);
                        vec4 A = texelFetch(uDropData, ivec2((e * 2) % 512, (e * 2) / 512), 0);
                        vec4 B = texelFetch(uDropData, ivec2((e * 2 + 1) % 512, (e * 2 + 1) / 512), 0);
                        float dyaw = yaw - A.x;
                        dyaw -= 6.2831853 * floor((dyaw + 3.14159265) / 6.2831853);
                        vec2 d = vec2(dyaw * cos(pitch), pitch - A.y);
                        float aa = max(A.z, 1e-6);
                        // Its kind with its soot riding on it: kind + 0.4 soot.
                        float es = clamp((B.w - floor(B.w + 0.5)) / 0.4, 0.0, 1.0);
                        if (B.w < 0.5) {
                            // A bead, drawn out along its run into a teardrop:
                            // full at the head, narrowing behind.
                            vec2 dir = B.xy, perp = vec2(-dir.y, dir.x);
                            vec2 q = vec2(dot(d, dir) / B.z, dot(d, perp)) / aa;
                            q.y *= q.x < 0.0 ? 1.0 + (B.z - 1.0) * 0.5 * min(-q.x, 1.0) : 1.0;
                            float r2 = dot(q, q);
                            if (r2 >= 1.0) continue;
                            // Smaller than a pixel it fades rather than flickers.
                            float px = clamp(aa / pixelAngle, 0.0, 8.0);
                            float soft = clamp(1.6 / max(px, 0.2), 0.02, 1.0);
                            float c = (1.0 - smoothstep(1.0 - soft, 1.0, r2)) * smoothstep(0.25, 1.2, px);
                            beadCover = max(beadCover, c);
                            float h = A.w * (1.0 - r2) * (1.0 - r2);
                            if (h > H) {
                                H = h;
                                vec2 gq = -4.0 * A.w * (1.0 - r2) * q;
                                G = dir * (gq.x / B.z) + perp * gq.y;
                                qOff = d;
                                beadR = sqrt(r2);
                                beadSoot = es;
                            }
                        } else if (B.w < 1.5) {
                            // A trail: a thin film along the way the drop went.
                            float t = clamp(dot(d, B.xy), 0.0, B.z);
                            vec2 off = d - B.xy * t;
                            float r2 = dot(off, off) / (aa * aa);
                            if (r2 >= 1.0) continue;
                            trailWet = max(trailWet, A.w / 0.18 * (1.0 - r2));
                            trailSoot = max(trailSoot, es);
                            float h = A.w * (1.0 - r2);
                            if (h > H) {
                                H = h;
                                G = -2.0 * A.w * off / aa;
                                qOff = vec2(0.0);
                            }
                        } else {
                            // A splash: a flash where the drop burst, and a
                            // ring of spray flung out from it, gone in a blink.
                            float rr = length(d) / aa;
                            float ang = atan(d.y, d.x);
                            float ring = exp(-pow((rr - 1.0) * 3.5, 2.0));
                            float spray = smoothstep(0.5, 0.85, mcValueNoise(vec2(ang * 7.0 + B.x, B.x)));
                            float core = (1.0 - smoothstep(0.0, 0.35, rr)) * (1.0 - B.y) * (1.0 - B.y);
                            splash = max(splash, A.w * (ring * spray * 0.45 + core * 1.6));
                            splashSoot = max(splashSoot, es);
                        }
                    }
                }
            }

            // Microdroplets: cells of about three millimetres, most of them
            // holding a tiny bead fixed where it landed.
            if (uGlassMicro > 0.01 && H <= 0.0) {
                float cellAngle = 0.0045 / max(length(P), 0.3);
                vec2 m = vec2(yaw * cos(pitch), pitch) / cellAngle;
                vec2 ci = floor(m);
                vec2 h2 = mcHash22(ci + 0.5);
                if (h2.x < uGlassMicro * 0.9) {
                    vec2 dd = fract(m) - 0.5 - (mcHash22(ci + 7.3) - 0.5) * 0.4;
                    float rad = 0.14 + 0.16 * h2.y;
                    float r2 = dot(dd, dd) / (rad * rad);
                    float px = rad * cellAngle / pixelAngle;
                    // Too fine to resolve, they are a faint veil over the
                    // view rather than beads.
                    float veil = uGlassMicro * (1.0 - smoothstep(0.4, 1.4, px));
                    colour += (uSmokeColour * 1.2 + env * 0.06) * veil * 0.5;
                    alpha = clamp(alpha + veil * 0.025, 0.0, 1.0);
                    if (r2 < 1.0) {
                        H = 0.35 * (1.0 - r2) * (1.0 - r2);
                        G = -4.0 * 0.35 * (1.0 - r2) * dd / rad;
                        qOff = dd * cellAngle;
                        beadR = sqrt(r2);
                        beadCover = max(beadCover, (1.0 - smoothstep(0.6, 1.0, r2)) * smoothstep(0.3, 1.2, px) * 0.3);
                    }
                }
            }

            float slope = length(G);
            // The surface of the water, facing outwards.
            vec3 Nd = normalize(Nout - (Ty * G.x + Tp * G.y));
            if (beadCover > 0.0) {
                // A lens: the scene round the drop, small and upside down.
                // It takes in a wide view and turns it over: the city below
                // shows in the top of the bead, the sky in the bottom.
                vec2 sampleParam = -qOff * 30.0;
                vec2 pix = Jinv * sampleParam;
                pix = clamp(pix, vec2(-140.0), vec2(140.0));
                dropBend = vec2(-sampleParam.x, sampleParam.y) * 1.1 * beadCover;
                if (uBackdropOn > 0.5) {
                    shift += pix / uViewSize * beadCover;
                    region = max(region, beadCover);
                    // Dark where its rim is too steep to see through, a little
                    // brighter where it gathers the light in the middle.
                    float rim = smoothstep(0.62, 0.97, beadR);
                    shade *= mix(1.0, mix(1.1, 0.5, rim), beadCover);
                    // A drop full of soot is dark: it absorbs what it would
                    // have shown.
                    shade *= mix(1.0, 1.0 - 0.85 * beadSoot, beadCover);
                } else {
                    vec3 lensed = mcSkyColourFast(normalize(R + vec3(-qOff * 40.0, 0.0)));
                    colour = mix(colour, lensed * 0.45 + uSmokeColour * 1.6, beadCover * 0.7);
                    colour = mix(colour, vec3(0.012), beadCover * beadSoot * 0.7);
                    alpha = clamp(alpha + beadCover * beadSoot * 0.3, 0.0, 1.0);
                    alpha = clamp(alpha + beadCover * 0.4, 0.0, 1.0);
                }
                // A point of light on the side toward the sun, and a softer
                // patch opposite it where the drop brings the light to a
                // focus; much stronger looking toward the sun.
                vec3 mirrorSun = reflect(-uSunLocal, Nout);
                float spot = pow(max(dot(Nd, uSunLocal), 0.0), 90.0);
                float focus = pow(max(dot(Nd, -mirrorSun), 0.0), 30.0) * 0.35;
                float ahead = pow(max(dot(-Vl, uSunLocal), 0.0), 4.0);
                dropSpec = (spot + focus) * (0.4 + 2.5 * ahead) * sunUp * beadCover;
                float moonSpot = pow(max(dot(Nd, uMoonLocal), 0.0), 90.0) * step(0.0, uMoonLocal.y);
                dropSpec += moonSpot * 0.15 * beadCover;
            }
            if (trailWet > 0.0 && beadCover < 0.5) {
                // A wet track bends the view only a little, and catches the sky.
                vec2 pix = Jinv * (-G * 0.004);
                if (uBackdropOn > 0.5) {
                    shift += clamp(pix, vec2(-6.0), vec2(6.0)) / uViewSize * trailWet;
                    region = max(region, trailWet * 0.7);
                    shade *= 1.0 - 0.04 * trailWet;
                    shade *= 1.0 - 0.35 * trailSoot * trailWet;
                }
                colour += env * 0.05 * trailWet;
            }
            dropCover = max(beadCover, trailWet * 0.5);
            // A splash at speed: a burst of light off the flattening water.
            if (splash > 0.0) {
                vec3 flash = lightColour * 0.6 + uSmokeColour * 3.0 +
                             vec3(0.55, 0.62, 0.72) * 0.08 / max(uExposure, 0.35);
                colour += flash * splash * (1.0 - 0.8 * splashSoot);
                alpha = clamp(alpha + splash * 0.45, 0.0, 1.0);
            }
            // The thin film over everything: a little more sky in the glass.
            colour += env * 0.03 * uGlassFilm;
            alpha = clamp(alpha + uGlassFilm * 0.015, 0.0, 1.0);
        }

        // ---- soot ----
        // Soot left on the outside by rain that fell through smoke: black,
        // absorbing what is seen through it - a little more of the blue -
        // in grains, not a smooth tint. It stays until the glass is washed.
        vec3 sootT = vec3(1.0);
        if (uSootOn > 0.5) {
            float tau = texture(uSootMap, vec2((yaw + 3.14159265) / 6.2831853, (pitch + 1.3) / 2.8)).r;
            tau *= 0.6 + 0.8 * mcValueNoise(vec2(yaw * cos(pitch), pitch) * 900.0);
            sootT = exp(-max(tau, 0.0) * vec3(0.9, 1.0, 1.12));
        }

        // ---- damage ----
        // Broken acrylic is still acrylic: a crack is not a mark on the
        // surface but a face inside the shell - a thin gap of air between
        // two faces of glass, standing roughly upright on its line and
        // running some of the way or all the way through. The eye's ray,
        // bent on entering the glass, meets it or not; where it does, the
        // gap reflects (totally beyond the critical angle, as a thin film
        // with its interference colours where it is narrow), and what it
        // reflects is whatever lies along the mirrored ray once it is out of
        // the glass: the sky, the sun, the city's lights, the cabin and its
        // screens. Side light lights a crack exactly when its face is turned
        // to send it to the eye. Round an impact the plies have parted: a
        // gap parallel to the surface, reflecting the same way. The shards
        // between cracks are tilted a little, each its own way, and bend the
        // view through them. Marks are a direction from the eye and a size;
        // their kinds are scratches, a spider with long cracks, a bullet hole
        // in a dense web, and a burst that fills a whole panel.
        float hole = 0.0, scratched = 0.0, milk = 0.0, crackCover = 0.0;
        vec3 crackLight = vec3(0.0), crackReflect = vec3(0.0);
        // The eye's ray inside the glass, and how far it runs through it.
        vec3 dg = refract(-Vl, Nin, 1.0 / kGlassN);
        float sMax = kGlassThickness / max(dot(dg, Nout), 0.05);
        // Rain that has got into a crack fills the gap with water, which
        // narrows the step in index - wet cracks fade.
        float nGap = mix(1.0, 1.33, clamp(uWeather.y * 0.5 + dropCover * 0.8, 0.0, 1.0));
        // Which pane this glass is: a crack stops at its pane's edge.
        int myPane = int(vParams.w * 7.0 + 0.5);
        int markFirst = 0, markNear = 0;
        if (uGlassMarkCount > 0) {
            ivec3 dims = ivec3(uMarkDims + 0.5);
            ivec3 g = ivec3(floor((P - uMarkOrigin) / uMarkCell));
            if (all(greaterThanEqual(g, ivec3(0))) && all(lessThan(g, dims))) {
                int c = g.x + dims.x * (g.y + dims.y * g.z);
                vec2 listed = texelFetch(uMarkCells, ivec2(c % 512, c / 512), 0).rg;
                markFirst = int(listed.x + 0.5);
                markNear = int(listed.y + 0.5);
            }
        }
        for (int k = 0; k < markNear; ++k) {
            int j = markFirst + k;
            int i = int(texelFetch(uMarkIndex, ivec2(j % 1024, j / 1024), 0).r + 0.5);
            vec4 markPlace = texelFetch(uMarkData, ivec2(0, i), 0);
            vec4 markFace = texelFetch(uMarkData, ivec2(1, i), 0);
            vec4 markState = texelFetch(uMarkData, ivec2(2, i), 0);
            vec3 mp = markPlace.xyz;
            float size = markPlace.w;
            vec3 mn = markFace.xyz;
            if (int(markFace.w + 0.5) != myPane) continue;
            float kind = markState.x;
            float seed = markState.y;
            float healedFrac = clamp(markState.z, 0.0, 1.0);
            float healed = healedFrac >= 0.999 ? 0.0 : 1.0;
            // A shattered patch's stage, 1 to 3: how finely it broke.
            float stage = clamp(markState.w, 1.0, 3.0);
            // Its pieces' share of the finest break: a twelfth, a half, all.
            float facetShare = stage < 1.5 ? 1.0 / 12.0 : (stage < 2.5 ? 0.5 : 1.0);
            vec3 fromMark = P - mp;
            // Out of reach of everything it draws: a web reaches 1.9 sizes
            // in its own frame, and that frame is drawn out up to 2.1 times
            // along the blow (stretch, below) - so 4 sizes. Any closer and
            // the long side of an oblique web was cut off on a circle.
            if (dot(fromMark, fromMark) > size * size * 16.0 + 0.0004) continue;
            // The glass's own plane at the mark: metres along it.
            vec3 t1 = cross(abs(mn.y) < 0.95 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0), mn);
            t1 = normalize(t1);
            vec3 t2 = cross(mn, t1);
            vec2 lp = vec2(dot(fromMark, t1), dot(fromMark, t2));
            // Seen through a raindrop, a crack is bent by the drop's lens.
            lp += dropBend;
            float r = length(lp);
            float a = atan(lp.y, lp.x);
            if (kind < 0.5) {
                // Scratches: a handful of long straight grooves in the
                // surface, faint until light rakes across them.
                if (r > size * 1.2) continue;
                healed *= healFront(r, size * 1.2, healedFrac);
                for (int k = 0; k < 5; ++k) {
                    vec2 h = mcHash22(vec2(seed, float(k) * 3.7));
                    float ang = h.x * 3.1416;
                    vec2 dir = vec2(cos(ang), sin(ang));
                    vec2 rel = lp - (h - 0.5) * size;
                    float dist = abs(dot(rel, vec2(-dir.y, dir.x)));
                    float len = size * (0.4 + h.y * 0.6);
                    float w = 0.00035;
                    scratched += (1.0 - smoothstep(w, w + footprint, dist)) *
                                 min(1.0, (w * 2.0 + footprint * 0.2) / footprint) *
                                 (1.0 - smoothstep(len * 0.8, len, abs(dot(rel, dir)))) * healed;
                }
                continue;
            }
            if (kind > 4.5) {
                // Paint on the outside of the glass (a hazard team's marker
                // foam): an opaque yellow splat with a ragged edge, seen from
                // inside by its back - the little light that gets through it,
                // tinted, and what the sun and moon put on it. It dries and
                // flakes off from its rim (healedFrac).
                float edge = size * (0.7 + 0.45 * mcValueNoise(vec2(a * 2.5, seed)));
                if (r > edge * 1.3) continue;
                healed *= healFront(r, edge * 1.3, healedFrac);
                if (healed <= 0.0) continue;
                float cover = (1.0 - smoothstep(edge * 0.82, edge, r)) * healed;
                float grain = mcValueNoise(lp * 260.0 + seed);
                vec3 paint = vec3(0.95, 0.76, 0.06) * (0.8 + 0.2 * grain);
                crackReflect += vec3(cover * 0.92);
                crackLight += paint * cover * (0.05 + 0.35 * lightColour);
                crackCover = max(crackCover, cover);
                region = max(region, cover);
                continue;
            }
            if (kind > 3.5) {
                // A laser burn: the glass melted through its outer plies in
                // a blistered, browned patch, sooted at its rim, the view
                // through it smeared; a crazed ring where it cooled fast.
                float burnR = size * (0.8 + 0.4 * mcValueNoise(vec2(a * 2.0, seed)));
                if (r > burnR * 1.3) continue;
                healed *= healFront(r, burnR * 1.3, healedFrac);
                if (healed <= 0.0) continue;
                float burnt = (1.0 - smoothstep(burnR * 0.45, burnR, r)) * healed;
                float soot = (1.0 - smoothstep(burnR * 0.8, burnR * 1.3, r)) * healed;
                float blister = mcValueNoise(lp * 900.0 + seed);
                shift += (vec2(blister, mcValueNoise(lp * 900.0 + seed + 5.0)) - 0.5) * 0.012 * burnt;
                shade *= mix(1.0, 0.3 + 0.25 * blister, soot);
                milk += burnt * 0.45;
                vec3 browned = vec3(0.16, 0.09, 0.04) * (0.5 + 0.5 * blister);
                crackLight += browned * burnt * 0.6;
                crackReflect += vec3(burnt * 0.35);
                crackCover = max(crackCover, burnt * 0.5);
                float ringD = abs(r - burnR * 0.95);
                crackCover += (1.0 - smoothstep(0.0006, 0.0006 + footprint, ringD)) * soot * 0.6;
                region = max(region, soot);
                continue;
            }
            if (kind > 1.5 && kind < 2.5) {
                // A bullet hole, as a round through glass leaves one. Seen
                // against the light it is mostly dark: every fracture face
                // turns the light behind it away, so the cracks, the crushed
                // ring round the hole and the shards are dark lines and
                // flecks, and only the odd face catches the light and shines.
                // The hole itself is clear.
                //
                // No two are alike (the reference photographs): each rolls
                // its own character - a neat hole with a few short spikes, a
                // clean cone of rippled shell-shaped petals, a dense black
                // crush shedding shards, a star of a few long wedge cracks -
                // and every proportion of it.
                vec2 hs0 = mcHash22(vec2(seed * 1.37 + 0.11, 11.1));
                vec2 hs1 = mcHash22(vec2(seed * 2.11 + 0.37, 23.7));
                vec2 hs2 = mcHash22(vec2(seed * 3.19 + 0.83, 41.9));
                vec2 hs3 = mcHash22(vec2(seed * 0.71 + 0.29, 53.3));
                float dense = hs0.x * hs0.x;                       // how crushed: mostly a little, now and then black
                float coneK = 2.0 + 3.8 * hs0.y;                   // the cone, in hole radii
                float ripples = hs1.x > 0.45 ? hs1.x : 0.0;        // the shell petals' ripple lines, or none
                int nRays = 8 + int(hs1.y * hs1.y * 52.0);         // short radial cracks round the cone
                int nLong = 1 + int(hs2.x * 7.99);                 // long cracks out into the glass
                int nRings = int(hs2.y * 3.99);                    // ring cracks
                float wedge = 0.4 + 1.4 * hs3.x;                   // how thick the cracks start
                float ragged = 0.08 + 0.4 * hs3.y * hs3.y;         // how torn the hole's edge
                float debris = hs0.x * 0.7 + hs3.y * 0.3;          // shards thrown round it

                // Stage 2: a heavy round's, 20 mm across.
                float holeBase = markState.w > 1.5 ? 0.010 : 0.0045;
                float coneR = min(holeBase * coneK, size * 0.8);
                float reachH = max(size * 1.1, coneR * 1.4);
                if (r > reachH * 1.05) continue;
                healed *= healFront(r, reachH, healedFrac);
                if (healed <= 0.0) continue;
                vec3 fallingH = mix(uHorizon, uZenith, 0.5) + uSmokeColour * 1.5 +
                                uSunColour * 0.1 * sunUp * (0.3 + 0.7 * abs(dot(uSunLocal, Nout)));
                // Dark where a face turns the light away; bright where one
                // catches it. `cov` of the pixel, `shine` 0 dark .. 1 bright.
                float darkH = 0.0, lightH = 0.0;

                // The hole: torn round its edge.
                float edgeN = mcValueNoise(vec2(a * 2.0 + seed, seed)) + 0.5 * mcValueNoise(vec2(a * 6.0, seed * 1.7));
                float holeR = holeBase * (1.0 + ragged * (edgeN - 0.75) * 1.4);
                float inside = (1.0 - smoothstep(holeR - footprint, holeR + footprint, r)) * healed;
                hole = max(hole, inside);

                // The crushed ring at its edge: dark, finely broken, as thick
                // as the glass was crushed.
                float crushW = holeBase * (0.25 + 1.6 * dense);
                float crush = (1.0 - smoothstep(holeR + crushW * 0.5, holeR + crushW, r)) * step(holeR, r);
                if (crush > 0.0) {
                    float grain = mcValueNoise(lp * 2600.0 + seed) * 0.6 + mcValueNoise(lp * 900.0 - seed) * 0.4;
                    darkH = max(darkH, crush * (0.45 + 0.5 * grain) * (0.5 + 0.5 * dense));
                    lightH = max(lightH, crush * step(0.82, grain) * 0.8);
                }

                // The cone: shell-shaped petals, their outline scalloped,
                // with the ripples of the crack front across them.
                float uP = (a + 3.1416) / 6.2832 * float(nRays);
                float sec = floor(uP);
                vec2 hp = mcHash22(vec2(mod(sec, float(nRays)) + seed * 3.1, 5.3));
                float rc = coneR * (0.7 + 0.45 * hp.x) * (0.88 + 0.12 * sin((uP - sec) * 3.1416));
                if (r > holeR && r < rc) {
                    float k = (r - holeR) / max(rc - holeR, 1e-4);
                    shift += (hp - 0.5) * 0.016 * (1.0 - k * 0.6);
                    shade *= 0.88 + 0.12 * hp.y;
                    region = max(region, 0.6);
                    if (ripples > 0.0) {
                        float rip = abs(fract(k * (5.0 + 9.0 * ripples) + hp.x) - 0.5);
                        float line = 1.0 - smoothstep(0.03, 0.03 + footprint / max(rc - holeR, 1e-4) * 6.0, rip);
                        darkH = max(darkH, line * 0.35 * ripples);
                        lightH = max(lightH, line * step(0.6, hp.y) * 0.5);
                    }
                    // Fine crush through the cone when it is badly broken.
                    float shard = mcValueNoise(vec2(a * 40.0, r * 1500.0) + seed);
                    darkH = max(darkH, dense * smoothstep(0.55, 0.8, shard) * (1.0 - k * 0.5) * 0.8);
                }
                // The cone's outer lip, where it broke away.
                float lipD = abs(r - rc);
                float lip = (1.0 - smoothstep(0.0002, 0.0002 + footprint, lipD)) * step(holeR, r) * (0.3 + 0.7 * hs1.x);
                darkH = max(darkH, lip * 0.7);
                lightH = max(lightH, lip * step(0.5, hp.y) * 0.6);

                // The short radial cracks: wedges from the hole's edge out
                // past the cone, thick at the hole and thinning to nothing -
                // the nearest three to this pixel.
                for (int e = -1; e <= 1; ++e) {
                    float kr = floor(uP) + float(e);
                    vec2 hr = mcHash22(vec2(mod(kr, float(nRays)) + seed * 1.9, 31.7));
                    float th = (kr + 0.5 + (hr.x - 0.5) * 0.8) / float(nRays) * 6.2832 - 3.1416;
                    float len = coneR * (0.6 + 0.9 * hr.y);
                    if (r > len || r < holeR * 0.9) continue;
                    float bend = (hr.x - 0.5) * 0.25;
                    float d = r * abs(sin(a - th - bend * r / len));
                    float t = (r - holeR) / max(len - holeR, 1e-4);
                    float w = holeBase * 0.06 * wedge * (1.0 - t) + 0.00008;
                    float cov = 1.0 - smoothstep(w, w + footprint, d);
                    darkH = max(darkH, cov * 0.85);
                    lightH = max(lightH, cov * step(0.72, hr.y));
                }
                // The long cracks, out into the glass: straight, turning a
                // little, a wedge at the root; some split once.
                for (int k = 0; k < 8; ++k) {
                    if (k >= nLong) break;
                    vec2 h = mcHash22(vec2(seed * 0.77 + float(k) * 3.3, 71.0));
                    vec2 h2 = mcHash22(vec2(seed * 1.9 + float(k) * 5.1, 83.0));
                    float th = h.x * 6.2832 - 3.1416;
                    float len = reachH * (0.35 + 0.65 * h.y);
                    if (r > len || r < holeR) continue;
                    float bend = (h2.x - 0.5) * 0.3;
                    float t = (r - holeR) / max(len - holeR, 1e-4);
                    float d = r * abs(sin(a - th - bend * t));
                    float w = holeBase * 0.09 * wedge * pow(1.0 - t, 1.5) + 0.00006;
                    float cov = 1.0 - smoothstep(w, w + footprint, d);
                    darkH = max(darkH, cov * 0.9);
                    lightH = max(lightH, cov * step(0.6, h2.y) * (1.0 - t));
                    if (h2.y < 0.5) {
                        // The branch, from partway along, at a shallow angle.
                        float rb = len * (0.35 + 0.3 * h2.x);
                        float thb = th + bend * (rb - holeR) / max(len - holeR, 1e-4);
                        vec2 bFrom = vec2(cos(thb), sin(thb)) * rb;
                        float bAng = thb + (h.y > 0.5 ? 1.0 : -1.0) * (0.25 + 0.35 * h2.y);
                        vec2 bd = vec2(cos(bAng), sin(bAng));
                        vec2 rel = lp - bFrom;
                        float along = dot(rel, bd);
                        float bLen = (len - rb) * (0.4 + 0.5 * h.x);
                        if (along > 0.0 && along < bLen) {
                            float bw = holeBase * 0.04 * wedge * (1.0 - along / bLen) + 0.00005;
                            float bc = 1.0 - smoothstep(bw, bw + footprint, abs(rel.x * bd.y - rel.y * bd.x));
                            darkH = max(darkH, bc * 0.8);
                        }
                    }
                }
                // Ring cracks round the cone, in short straight steps from
                // one radial crack to the next, some only part of the way.
                for (int k = 0; k < 3; ++k) {
                    if (k >= nRings) break;
                    vec2 h = mcHash22(vec2(seed * 2.3 + float(k) * 7.7, 97.0));
                    float ringR = coneR * (0.45 + 0.9 * h.y) * (1.0 + 0.06 * (hp.x - 0.5));
                    float mid = h.x * 6.2832 - 3.1416;
                    float span = 1.2 + 5.1 * fract(h.y * 7.1);
                    float da = abs(mod(a - mid + 3.1416, 6.2832) - 3.1416);
                    if (da > span * 0.5) continue;
                    float cov = 1.0 - smoothstep(0.00012, 0.00012 + footprint, abs(r - ringR));
                    darkH = max(darkH, cov * 0.75 * (1.0 - smoothstep(span * 0.4, span * 0.5, da)));
                }
                // Shards and flecks thrown round it: little slivers lying
                // along the way they flew, thicker the more crushed it was.
                if (r < coneR * 2.6 && debris > 0.05) {
                    vec2 cq = lp / 0.0035;
                    vec2 ci = floor(cq);
                    float present = mcHash12(ci + vec2(seed, seed * 0.37));
                    float want = debris * 0.45 * (1.0 - smoothstep(coneR * 0.8, coneR * 2.6, r));
                    if (present < want) {
                        vec2 c0 = (ci + mcHash22(ci + vec2(seed * 1.3 + 3.7, seed))) * 0.0035;
                        vec2 radial = normalize(c0 + vec2(1e-6));
                        vec2 rel = lp - c0;
                        float sl = 0.0004 + 0.0012 * fract(present * 13.7);
                        float al = abs(dot(rel, radial));
                        float ac = abs(rel.x * radial.y - rel.y * radial.x);
                        float cov = (1.0 - smoothstep(sl, sl + footprint, al)) *
                                    (1.0 - smoothstep(0.00015, 0.00015 + footprint, ac));
                        darkH = max(darkH, cov * 0.8);
                        lightH = max(lightH, cov * step(0.5, fract(present * 31.0)));
                    }
                }

                darkH = clamp(darkH, 0.0, 1.0) * healed * (1.0 - inside);
                lightH = clamp(lightH, 0.0, 1.0) * healed * (1.0 - inside);
                // The light behind blocked where it is dark; what catches the
                // light shining white.
                crackReflect += vec3(darkH);
                crackLight += fallingH * (0.06 * darkH + 0.55 * lightH * darkH);
                crackCover = max(crackCover, darkH);
                continue;
            }
            // Every web is its own: rolled from the mark's seed.
            float sA = mcHash12(vec2(seed * 1.37 + 0.11, 11.1));
            float sB = mcHash12(vec2(seed * 2.11 + 0.37, 23.7));
            float sC = mcHash12(vec2(seed * 0.73 + 0.59, 37.3));
            float sD = mcHash12(vec2(seed * 3.19 + 0.83, 41.9));
            float sE = mcHash12(vec2(seed * 1.91 + 0.17, 53.1));
            float sF = mcHash12(vec2(seed * 2.63 + 0.29, 67.3));
            // An oblique hit cracks long along the way it came in: the web is
            // laid out in a frame drawn out along that way (wp = A lp), and its
            // lines are taken back to the glass's own metres through A.
            float stretchAng = sA * 3.1416;
            float stretch = 1.0 + sB * sB * 1.1;
            vec2 sdir = vec2(cos(stretchAng), sin(stretchAng));
            vec2 sperp = vec2(-sdir.y, sdir.x);
            vec2 wp = vec2(dot(lp, sdir) / stretch, dot(lp, sperp));
            float rHole = r;
            r = length(wp);
            float spin = sC * 6.2832;
            a = atan(wp.y, wp.x) + spin;

            float extent = size * (kind < 1.5 ? 1.7 : 1.1);
            if (r > extent) continue;
            healed *= healFront(r, extent, healedFrac);
            if (healed <= 0.0) continue;
            int rays = kind < 1.5 ? 4 + int(sD * 10.0) : (kind < 2.5 ? 11 + int(sD * 13.0) : 17 + int(sD * 9.0));
            int rings = kind < 1.5 ? int(sE * 3.99) : (kind < 2.5 ? 2 + int(sE * 5.0) : 4 + int(sE * 4.99));
            // How far the glass is shattered round the impact: a hard hit (a
            // burst) breaks a broad patch into a dense web; a spider only a
            // small core.
            float crushed = (kind < 1.5 ? 0.04 : (kind < 2.5 ? 0.12 : 0.65)) * (0.7 + 0.6 * sF);
            float warpM = 1.0 + floor(sC * 2.99);
            float warpAmp = (0.08 + 0.6 * sB) / warpM;   // amplitude x order < 0.7: no crossing
            float warpPh = sE * 6.2832;
            // This point in the web's own frame.
            vec2 q = vec2(cos(a), sin(a)) * r;

            // The shard this is: between which two radial cracks (found
            // from their directions, which run in order round the centre),
            // and inside how many concentric ones.
            float a0 = webRayAngle(seed, 0, rays, warpAmp, warpM, warpPh);
            float aHere = a0 + mod(a - a0, 6.2832);
            int kLo = 0;
            float aLo = a0, aHi = a0 + 6.2832;
            for (int k = 1; k < 26; ++k) {
                if (k >= rays) break;
                float ak = webRayAngle(seed, k, rays, warpAmp, warpM, warpPh);
                if (ak <= aHere) { kLo = k; aLo = ak; }
                else { aHi = ak; break; }
            }
            int kHi = kLo + 1 < rays ? kLo + 1 : 0;
            float sector = float(kLo);
            float band = 0.0;

            // The concentric cracks: straight spans from one radial crack to
            // the next, so each ring of them is a polygon - the web - with
            // the short jagged steps a slow crack takes. Not every span
            // cracked.
            for (int k = 0; k < 9; ++k) {
                if (k >= rings) break;
                vec2 hr = mcHash22(vec2(seed * 1.3 + float(k) * 7.1, 3.3));
                float rr = size * (0.1 + 0.85 * (float(k) + 0.25 + hr.x * 0.5) / float(rings));
                // Where this ring meets each radial crack, a little in or out:
                // shared by the two spans that meet there, so the polygon
                // closes.
                float rLo = rr * (1.0 + 0.16 * (mcHash12(vec2(float(kLo) + seed * 0.71, float(k) + 0.5)) - 0.5));
                float rHi = rr * (1.0 + 0.16 * (mcHash12(vec2(float(kHi) + seed * 0.71, float(k) + 0.5)) - 0.5));
                vec2 p0 = rLo * vec2(cos(aLo), sin(aLo));
                vec2 p1 = rHi * vec2(cos(aHi), sin(aHi));
                vec2 span = p1 - p0;
                // Inside this span (towards the centre) or outside it.
                if (span.x * (q.y - p0.y) - span.y * (q.x - p0.x) < 0.0) band += 1.0;
                float open = mcHash12(vec2(sector + seed * 0.37, float(k) * 3.0 + seed));
                if (open < 0.2 + 0.45 * hr.x) continue;
                vec2 hk = mcHash22(vec2(seed * 2.9 + float(k) + sector * 0.37, 61.0));
                crackCover += webSegment(q, p0, atan(span.y, span.x), length(span), 0.0008 + 0.0022 * hr.y,
                                         seed + float(k) * 3.1 + sector, spin, sdir, sperp, stretch,
                                         t1, t2, P, Nout, dg, sMax, (hk.x - 0.5) * 0.3, 0.4 + 0.6 * hk.y, 1.0,
                                         0.15 + 2.0 * hk.y, nGap, 0.08, footprint, healed,
                                         crackLight, crackReflect);
            }
            vec2 facet = mcHash22(vec2(sector + seed * 13.1, band + seed));
            // Each shard is tilted its own way, more so near the impact, and
            // bends the view through it; out along the long cracks the glass
            // is still nearly true.
            float web = (1.0 - smoothstep(size * 0.25, size * 0.9, r)) * healed;
            float bend = (kind > 2.5 ? 0.014 : 0.008);
            shift += (facet - 0.5) * bend * web;
            shade *= mix(1.0, 0.95 + 0.10 * facet.y, web);
            region = max(region, web * 0.6);

            // The radial cracks: fast fracture fronts, so straight - a line
            // that turns at a kink or two, the turns mostly the same way (a
            // long, gentle curve over the crack's length), never a wave -
            // and splitting outwards at a shallow angle into branches that
            // run on straight.
            for (int k = 0; k < 26; ++k) {
                if (k >= rays) break;
                vec2 h = mcHash22(vec2(seed * 1.71 + float(k) * 1.91, 7.7));
                vec2 h2 = mcHash22(vec2(seed * 0.91 + float(k) * 2.37, 19.3));
                vec2 h3 = mcHash22(vec2(seed * 0.53 + float(k) * 4.13, 29.9));
                float th0 = webRayAngle(seed, k, rays, warpAmp, warpM, warpPh);
                float len = kind < 1.5 ? size * (0.25 + 1.45 * pow(h.y, 1.6)) : size * (0.35 + 0.7 * h.y);
                if (r > len * 1.1) continue;
                float da = abs(mod(a - th0 + 3.1416, 6.2832) - 3.1416);
                if (da > 0.9 && r > 0.004) continue;
                // The kinks: where, and how far each turns.
                float turn = (h2.x - 0.5) * 0.3;
                float rk1 = len * (0.25 + 0.3 * h3.x);
                float rk2 = len * (0.55 + 0.3 * h.y);
                float th1 = th0 + turn;
                float th2 = th1 + turn * (0.4 + h3.y) + (h.x - 0.5) * 0.08;
                vec2 k1 = rk1 * vec2(cos(th0), sin(th0));
                vec2 k2 = k1 + (rk2 - rk1) * vec2(cos(th1), sin(th1));
                // Each crack face leans its own way and runs its own depth into
                // the shell; its gap opens and closes along it, and narrows
                // to nothing at the tip.
                float tilt = (h3.x - 0.5) * 0.35;   // fracture faces stand near square to the surface
                float depth = 0.35 + 0.65 * h3.y;
                float gap = (0.2 + 3.0 * mcValueNoise(vec2(r * 40.0, seed * 3.0 + float(k)))) * (1.0 - r / len * 0.7);
                crackCover += webSegment(q, vec2(0.0), th0, rk1, 0.0, seed, spin, sdir, sperp, stretch,
                                         t1, t2, P, Nout, dg, sMax, tilt, depth, 0.0, gap, nGap, 0.06, footprint, healed,
                                         crackLight, crackReflect);
                crackCover += webSegment(q, k1, th1, rk2 - rk1, 0.0, seed, spin, sdir, sperp, stretch,
                                         t1, t2, P, Nout, dg, sMax, tilt, depth * 0.85, 0.0, gap, nGap, 0.06, footprint,
                                         healed, crackLight, crackReflect);
                crackCover += webSegment(q, k2, th2, len - rk2, 0.0, seed, spin, sdir, sperp, stretch,
                                         t1, t2, P, Nout, dg, sMax, tilt, depth * 0.7, 0.0, gap, nGap, 0.06, footprint,
                                         healed, crackLight, crackReflect);
                // Up to two branches, splitting off outwards at a shallow
                // angle and running on straight towards the crack's reach.
                for (int b = 0; b < 2; ++b) {
                    vec2 hb = mcHash22(vec2(seed * 0.37 + float(k) * 5.3, float(b) * 13.7 + 41.0));
                    if (hb.x > (b == 0 ? 0.65 : 0.3)) continue;
                    float rb = len * (0.3 + 0.45 * hb.y);
                    vec2 from;
                    float thb;
                    if (rb < rk1) { from = rb * vec2(cos(th0), sin(th0)); thb = th0; }
                    else if (rb < rk2) { from = k1 + (rb - rk1) * vec2(cos(th1), sin(th1)); thb = th1; }
                    else { from = k2 + (rb - rk2) * vec2(cos(th2), sin(th2)); thb = th2; }
                    float side = (b == 0) == (h2.y > 0.5) ? 1.0 : -1.0;
                    thb += side * (0.12 + 0.28 * fract(hb.x * 7.3 + hb.y));
                    float lb = (len - rb) * (0.5 + 0.6 * fract(hb.y * 5.1));
                    crackCover += webSegment(q, from, thb, lb, 0.0, seed, spin, sdir, sperp, stretch,
                                             t1, t2, P, Nout, dg, sMax, -tilt * 0.7, depth * 0.6, 0.0, gap * 0.7, nGap,
                                             0.08, footprint, healed, crackLight, crackReflect);
                }
            }

            // The plies parted round the impact: a gap parallel to the
            // surface, half way into the shell, its width rising and falling
            // over it - so it reflects as a thin film, in the colours of its
            // width, whatever the ray turned back by it meets in the cabin.
            if (kind > 0.5) {
                // Lobed, as plies part: further along some directions than others.
                float reachD = size * (0.15 + 0.3 * sF) *
                               (0.45 + 1.1 * mcFbm(vec2(a * 1.6 + seed, seed * 0.7), 3));
                float parted = (1.0 - smoothstep(reachD * 0.7, reachD, r)) * healed;
                if (parted > 0.0) {
                    float gapD = 0.05 + 1.1 * (1.0 - r / max(reachD, 1e-4)) *
                                        (0.6 + 0.4 * mcValueNoise(lp * 30.0 + seed));   // smooth: broad bands of colour
                    vec3 Rd = gapReflectance(abs(dot(dg, Nout)), gapD, nGap);
                    vec3 back = reflect(dg, Nout);
                    vec3 inDir = refract(back, Nout, kGlassN);
                    vec3 seenD = dot(inDir, inDir) > 1e-6 ? radianceAlongNear(inDir, 0.05) : vec3(0.0);
                    crackLight += seenD * Rd * parted;
                    crackReflect += Rd * parted;
                    crackCover += parted * 0.5;
                }
            }

            // The crushed middle: crumbs, each its own little lens, every
            // seam between them a small crack face of its own - and below
            // the size of a pixel, a haze of facets too many to resolve.
            // Its edge ragged, further out along some directions than others.
            float crushedReach = size * crushed * (0.7 + 0.6 * mcFbm(vec2(a * 1.3 + seed, seed * 0.3), 3));
            float crushedZone = (1.0 - smoothstep(crushedReach * 0.55, crushedReach, r)) * healed;
            if (crushedZone > 0.0) {
                // Finer in a shattered burst than in a spider's core.
                // Pieces of 8 mm at the finest; fewer pieces are larger, by
                // the square root of how many fewer (28 mm at a twelfth).
                float kCrumb = kind > 2.5 ? 0.008 / sqrt(facetShare) : 0.005;
                vec2 cq = lp / kCrumb;
                vec2 ci = floor(cq);
                float best = 9.0, second = 9.0;
                vec2 bestCell = ci, secondCell = ci;
                vec2 bestAt = vec2(0.0), secondAt = vec2(0.0);
                for (int cy = -1; cy <= 1; ++cy) {
                    for (int cx = -1; cx <= 1; ++cx) {
                        vec2 o = ci + vec2(float(cx), float(cy));
                        vec2 at = o + mcHash22(o + seed);
                        float dd = length(cq - at);
                        if (dd < best) {
                            second = best; secondCell = bestCell; secondAt = bestAt;
                            best = dd; bestCell = o; bestAt = at;
                        } else if (dd < second) {
                            second = dd; secondCell = o; secondAt = at;
                        }
                    }
                }
                vec2 crumb = mcHash22(bestCell + seed * 7.0);
                shift += (crumb - 0.5) * 0.02 * crushedZone;
                // Each piece passes the light much as the next: tilted, not tinted.
                shade *= mix(1.0, 0.95 + 0.1 * crumb.x, crushedZone);
                // The seam: half way between the two nearest crumb centres.
                vec2 across = normalize(secondAt - bestAt + vec2(1e-5));
                float dSeam = dot(cq - (bestAt + secondAt) * 0.5, across) * kCrumb;
                vec2 hs = mcHash22(bestCell + secondCell * 1.7 + seed);
                crackCover += crackFace(dSeam, vec2(across.y, -across.x), t1, t2, P, Nout, dg, sMax,
                                        (hs.x - 0.5) * 0.3, 0.5 + 0.5 * hs.y, 0.0, 0.3 + 1.2 * hs.x, nGap, 0.12,
                                        footprint, crushedZone, crackLight, crackReflect);
                // The facets below a pixel scatter: a light haze, never a fog -
                // the view through shattered glass stays recognisable.
                milk += crushedZone * (kind > 2.5 ? 0.22 : 0.3);
                // And the chips and rough fracture faces too small to see one
                // by one: each scatters the light falling on it, every way, so
                // together they whiten the patch - the snow of shattered glass.
                // Their share of the glass (kChipCover) is an estimate.
                float kChipCover = kind > 2.5 ? 0.16 * facetShare : 0.08;
                vec3 falling = mix(uHorizon, uZenith, 0.5) + uSmokeColour * 1.5 +
                               uSunColour * 0.1 * sunUp * (0.3 + 0.7 * abs(dot(uSunLocal, Nout)));
                crackLight += falling * 0.5 * vec3(0.95, 0.98, 1.0) * kChipCover * crushedZone;
                crackReflect += vec3(kChipCover * crushedZone);
                crackCover = max(crackCover, kChipCover * crushedZone);
                region = max(region, crushedZone);
            }
        }
        crackCover = clamp(crackCover, 0.0, 1.0);
        crackReflect = clamp(crackReflect, 0.0, 1.0);

        // Scratches only show when light finds them.
        colour += lightColour * scratched * (0.004 + scratchLight * 0.05);
        alpha += scratched * (0.03 + scratchLight * 0.15);

        // Put together over the city behind the glass, as the glass sees it.
        if (region > 0.001 || crackCover > 0.001) {
            if (uBackdropOn > 0.5) {
                vec2 suv = gl_FragCoord.xy / uViewSize;
                shift *= 1.0 - hole;
                vec3 behind = texture(uBackdrop, clamp(suv + shift, vec2(0.001), vec2(0.999))).rgb;
                behind *= mix(1.0, shade, 1.0 - hole);
                behind *= sootT;
                // The glass's own reflection still lies over it.
                vec3 seen = behind * (1.0 - alpha * (1.0 - hole)) + colour * alpha * (1.0 - hole);
                // What the crack faces and the parted plies reflect takes
                // the place of that share of the view through them.
                seen = seen * (1.0 - crackReflect) + crackLight;
                // Crushed glass: facets below a pixel, too many to follow one
                // by one - the view behind scattered into a blur.
                vec3 haze = vec3(0.0);
                for (int t = 0; t < 6; ++t) {
                    float ta = float(t) * 1.0472 + 0.4;
                    haze += texture(uBackdrop, clamp(suv + vec2(cos(ta), sin(ta)) * 0.022, vec2(0.001), vec2(0.999))).rgb;
                }
                seen = mix(seen, haze / 6.0, clamp(milk, 0.0, 0.8));
                // Blended over the scene at alpha A, the output has to come
                // to exactly `seen` however much of the pixel the damage
                // covers - or the glass's own tint goes missing at the
                // fading edge of a mark and leaves a pale halo round it.
                vec3 here = texture(uBackdrop, suv).rgb;
                region = max(region, crackCover);
                float A = clamp(max(alpha, region), 0.0, 1.0);
                colour = max((seen - here * (1.0 - A)) / max(A, 1e-3), vec3(0.0));
                alpha = A;
            } else {
                colour += crackLight;
                alpha = max(alpha, crackCover * 0.3);
            }
        }

        // The drops lie on the outside of the glass, over any cracks in it:
        // each keeps its own bright highlight on top.
        colour += (lightColour * 0.8 + vec3(0.85, 0.9, 1.0) * 0.05) * dropSpec;
        alpha = clamp(alpha + dropSpec * 0.25, 0.0, 1.0);

        // Condensation, low on the dome: a white mist when it is cold,
        // barely a trace in any other weather.
        float cold = mix(0.06, 1.0, uCold);
        float mist = (1.0 - smoothstep(-0.42, -0.30, pitch)) * (0.25 + uWeather.y * 0.5) * cold;
        colour += vec3(0.3, 0.33, 0.36) * mist * (0.1 + uSmokeGlow);
        alpha = clamp(alpha + mist * 0.2, 0.0, 1.0);

        // A storm flash passes straight through the glass.
        colour += vec3(0.8, 0.85, 1.0) * uWeather.w * 0.6;

        // A last guard: anything that still manages to come out as a NaN
        // reads as a black hole in the glass.
        if (any(isnan(colour)) || any(isinf(colour))) colour = uSmokeColour;

        // Glass is never opaque unless it is broken, and what is on it is
        // at least as bright as the haze behind it: the output is blended
        // over the city, and a dark, nearly opaque fragment would punch a
        // black square through it. (That was the old flashing raindrops.)
        // Where the view through it has been bent the glass carries the
        // whole of the pixel, which is then the city as seen through it.
        float limit = mix(0.75 + clamp(milk, 0.0, 1.0) * 0.17, 1.0, clamp(region, 0.0, 1.0));
        colour = max(colour, uSmokeColour * (0.6 + alpha * 1.6) * (1.0 - clamp(region + hole, 0.0, 1.0)));
        alpha = clamp(alpha, 0.0, limit);
        // Out as two parts, blended with the scene behind: what the glass
        // sends to the eye itself, and what it passes of the view.
        // The soot dims the view through the glass, and its film scatters
        // back a little dull light of its own.
        transmit *= sootT;
        additive += (env * 0.02 + lightColour * 0.01) * (1.0 - sootT.g);
        fragColour = vec4(max(colour, vec3(0.0)) * alpha + mcFinite(additive), alpha * alpha);
        fragTransmit = vec4(transmit * (1.0 - alpha), (1.0 - alpha) * (uSheet > 0.5 ? clamp(dot(transmit, vec3(0.2126, 0.7152, 0.0722)), 0.0, 1.0) : 1.0));
        return;
    }

    if (uGlassPass > 0.5) discard;

    // ------------------------------------------------------ the screens --
    // Three screens under the windshield. Their contents are drawn into one
    // image, side by side, before the frame (Renderer::renderDisplays); the
    // right-hand one has the camera's picture under its overlay. The wear
    // channel carries which screen this is: 0, 0.5 or 1.
    if (material == CK_DISPLAY) {
        int index = int(wear * 2.0 + 0.5);
        vec2 uv = clamp(vUV, 0.0, 1.0);
        // The black of a screen that is on is not quite black.
        vec3 screen = vec3(0.012, 0.020, 0.030);
        if (index == 2) {
            vec2 c = uv - 0.5;
            if (uDisplayState.y > 0.5) {
                // A cheap lens: a touch of barrel distortion.
                vec2 feedUV = 0.5 + c * (1.0 - dot(c, c) * 0.08);
                // The picture is the world in the scene's own units, so it
                // takes the same exposure and tone curve the frame does.
                vec3 feed = mcLinearToSRGB(mcToneMap(texture(uCameraFeed, feedUV).rgb * uExposure));
                // A security camera: washed out, a little green, lined,
                // grainy, and darker at the corners.
                float grey = dot(feed, vec3(0.299, 0.587, 0.114));
                if (uFeedThermal > 0.5) {
                    // White hot: the cold city a dim grey, what is warm (drawn into this picture alone) burning white.
                    feed = vec3(smoothstep(0.0, 1.0, pow(grey, 2.4) * 0.9));
                } else {
                    feed = mix(vec3(grey), feed, 0.4) * vec3(0.86, 1.0, 0.92);
                }
                float line = 0.93 + 0.07 * sin(uv.y * 192.0 * 3.14159);
                float grain = mcHash12(floor(uv * vec2(480.0, 192.0)) + floor(uTime * 24.0) * 7.31) - 0.5;
                feed = feed * line + grain * 0.035;
                feed *= 1.0 - dot(c, c) * 1.1;
                screen = max(feed, vec3(0.0));
            } else {
                // No picture: the snow of a dead channel.
                float n = mcHash12(floor(uv * vec2(240.0, 96.0)) + floor(uTime * 30.0) * 3.7);
                screen = vec3(n * 0.16);
            }
        }
        if (uDisplayState.x > 0.5) {
            vec4 ui = texture(uDisplays, vec2((float(index) + uv.x) / 3.0, uv.y));
            screen = screen * (1.0 - ui.a) + ui.rgb;
        }
        // Lit to read the same at noon as at midnight, as the HUD does: the
        // frame's exposure is taken back out of it.
        vec3 emitted = mcSRGBToLinear(clamp(screen, 0.0, 1.0)) * 0.9 / max(uExposure, 0.05);
        // And the glass over it catches the sky.
        vec3 R = reflect(-V, N);
        float fresnel = 0.02 + 0.3 * pow(1.0 - max(dot(N, V), 0.0), 5.0);
        vec3 env = mcSkyColourFast(R) * 0.2 + uSmokeColour;
        // The sun on the screen: through the canopy it falls straight on
        // them whenever it is behind or above the seat, and greys the black
        // of the picture through the matt coating - with a hot, soft
        // reflection of itself where the angle sends it to the eye.
        vec3 Nscreen = normalize(vNormalLocal);
        if (dot(Nscreen, uEyeLocal - vLocal) < 0.0) Nscreen = -Nscreen;
        float sunOn = max(dot(N, uSunDir), 0.0) * cabinSun(vLocal, Nscreen) *
                      smoothstep(-0.06, 0.05, uSunDir.y + uSkyExtra.x) * (1.0 - uSkyParams.w * 0.75) *
                      mcTerrainSun(uEyeWorld);
        float glint = pow(max(dot(R, uSunDir), 0.0), 60.0) * 0.35 +
                      pow(max(dot(R, uSunDir), 0.0), 6.0) * 0.02;
        vec3 sunWash = uSunColour * sunOn * (0.004 + glint);
        fragColour = vec4(mcFinite(emitted + env * fresnel + sunWash), outsideAlpha());
        return;
    }
    // The accent lights, in the manner of the first LEDs: deep in colour
    // and dim. They say that something is on; they do not light the cabin.
    // Held to a level on the screen rather than in the scene, so they
    // neither vanish at noon nor bloom into floodlights at night. Brightest
    // along the middle of the lens, the deep colour at its edges. The
    // pointer (emission near one) is the exception: it has to be seen.
    if (material == CK_LIGHT) {
        if (emission > 0.9) {
            float pulse = 0.9 + 0.1 * sin(uTime * 3.0);
            fragColour = vec4(mcFinite(albedo * 1.4 * pulse / max(uExposure, 0.35)), outsideAlpha());
            return;
        }
        vec2 c = abs(fract(vUV) - 0.5) * 2.0;
        float lens = 1.0 - smoothstep(0.2, 1.0, min(c.x, c.y));
        vec3 deep = mix(albedo, albedo * albedo, 0.5);
        vec3 led = mix(deep * 0.55, albedo * 0.8, lens) * emission;
        fragColour = vec4(mcFinite(led * 0.75 / max(uExposure, 0.35)), outsideAlpha());
        return;
    }

    // ------------------------------------------------------ the shell --
    // Every surface answers the light by its material (docs: "Canopy
    // light"): a diffuse part for its colour and a specular part for its
    // roughness - matte black plastic broad and weak, gloss paint and trim
    // tight and bright, fabric almost none. The light is what comes in:
    // the sky through the dome, from above more than below; the sun, only
    // where it comes through the glass and nothing in the cabin is in its
    // way (the shadow map); the screens on what is near them; and at night
    // the warm strips along the roof edge and the city's glow.
    vec3 Nl = normalize(vNormalLocal);
    if (dot(Nl, uEyeLocal - vLocal) < 0.0) Nl = -Nl;
    vec3 skyAbove = mix(uHorizon, uZenith, 0.5) * 0.55;
    vec3 ambient = mix(uGroundBounce, skyAbove, clamp(N.y * 0.5 + 0.5, 0.0, 1.0));
    float openness = max(clamp(dot(N, vec3(0.0, 0.35, -0.94)) * 0.5 + 0.5, 0.0, 1.0),
                         clamp(N.y, 0.0, 1.0) * 0.85);
    ambient *= 0.7 + openness * 0.5;
    // The light through all that glass once it is inside, off the floor,
    // the seats and the lining - and the sunlit parts of the cabin lighting
    // the rest: nothing in here is unlit.
    float sunIn = smoothstep(-0.06, 0.05, uSunDir.y + uSkyExtra.x) * (1.0 - uSkyParams.w * 0.75) *
                  mcTerrainSun(uEyeWorld);
    ambient += skyAbove * 0.3 + uGroundBounce * 0.3 + uSunColour * sunIn * 0.006;
    ambient += uSmokeColour * 0.6;
    // Over and beside the radioactive sea: its blue light in through the glass, from below and from the side it lies on.
    ambient += mcSeaLight(uEyeWorld, N) * 0.6 + uSeaSky * (2.4 - 1.1 * N.y);
    ambient += vec3(1.0, 0.72, 0.45) * (0.025 + 0.02 * clamp(N.y, 0.0, 1.0)) / max(uExposure, 0.35);
    float shadow = cabinSun(vLocal, Nl);
    float ndl = max(dot(N, uSunDir), 0.0);
    vec3 sunE = uSunColour * 0.10 * sunIn * shadow;            // irradiance / pi, this scale
    vec3 direct = sunE * ndl;
    vec3 colour = albedo * (ambient + direct + screenLight(vLocal, Nl));

    // Roughness from the material's gloss: 0.9 matte to 0.2 polished.
    float roughness = mix(0.9, 0.2, gloss);
    if (material == CK_FABRIC) roughness = 0.95;
    // Softened where the normal turns fast across the pixel - the small
    // round parts - so their highlights do not strobe from facet to facet.
    vec3 dndx = dFdx(N), dndy = dFdy(N);
    roughness = clamp(roughness + sqrt(dot(dndx, dndx) + dot(dndy, dndy)) * 0.6, 0.2, 1.0);
    colour += sunE * 3.14159 * cabinSpecular(N, V, uSunDir, roughness);

    if (material == CK_PANEL || material == CK_FRAME) {
        // Panel lines and the wear a surface gets from years of hands.
        float line = smoothstep(0.47, 0.5, abs(fract(vUV.x * 18.0) - 0.5));
        colour *= 1.0 - line * 0.25;
        float scuff = mcFbm(vUV * 24.0, 3);
        colour *= 0.85 + scuff * 0.3 * (0.4 + wear);
    }

    if (material == CK_FABRIC) {
        float weave = mcValueNoise(vUV * 220.0);
        colour *= 0.8 + weave * 0.4;
    }

    if (material == CK_INSTRUMENT || emission > 0.01) {
        // A lit button cap, an early LED behind a coloured lens: deep and
        // dim at the rim, a warmer heart in the middle. It indicates.
        vec2 c = vUV - 0.5;
        float heart = 1.0 - smoothstep(0.05, 0.5, length(c));
        vec3 deep = mix(albedo, albedo * albedo, 0.5);
        vec3 glow = mix(deep * 0.5, albedo * 0.8, heart * 0.7) * emission;
        colour += glow * 0.7 / max(uExposure, 0.35);
    }

    // The control under the pointer: a cool halo round it, brighter at its
    // edge, so it reads as "this can be pressed".
    if (uHoverGlow > 0.0) {
        vec3 d = vLocal - uHoverCentre;
        float lu = dot(d, uHoverU) / max(dot(uHoverU, uHoverU), 1e-8);
        float lv = dot(d, uHoverV) / max(dot(uHoverV, uHoverV), 1e-8);
        vec3 hn = normalize(cross(uHoverU, uHoverV));
        if (abs(lu) < 1.4 && abs(lv) < 1.4 && abs(dot(d, hn)) < 0.02) {
            float rim = smoothstep(0.8, 1.3, max(abs(lu), abs(lv)));
            colour += vec3(0.25, 0.7, 1.0) * (0.3 + rim * 0.7) * uHoverGlow * 0.3 /
                      max(uExposure, 0.35);
        }
    }

    // Alpha 0 marks the cockpit for the composite: it does not move
    // relative to the eye, so the speed smear must leave it alone.
    fragColour = vec4(mcFinite(colour), outsideAlpha());
}
