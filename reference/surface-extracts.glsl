// Extracts from the source game's src/shaders/mass.frag: windows by coverage, reflections' lookup, steady highlights. For reading.

float pulseSum(float x, float len) { return floor(x) * len + min(fract(x), len); }

// The share of a pixel (box `w` wide about x, in cells) inside panes of half width h in the middle of each cell.
float paneCover(float x, float w, float h) {
    float a = x - 0.5 + h;
    return (pulseSum(a + w * 0.5, 2.0 * h) - pulseSum(a - w * 0.5, 2.0 * h)) / w;
}
vec2 paneHalf(int style) {
    return style == WIN_BAND ? vec2(0.43, 0.20) : style == WIN_SLOT ? vec2(0.17, 0.37) : style == WIN_FULL ? vec2(0.46, 0.44)
         : style == WIN_IRREGULAR ? vec2(0.26, 0.225) : vec2(0.31, 0.26);
}
// The lit windows of a facade, at any distance: each one that is drawn is drawn sharp, in its own place and its own light, never mixed with its
// neighbours. Far off there is no room for all of them - finer than the pixels they beat against them (moire) - so fewer are drawn: every second,
// every fourth ... across and up apart, always some pixels from one to the next with the dark wall between, the ones that go dimming out one by
// one as the distance grows. `w` is the pixel in cells.
vec3 windowLights(int style, vec2 x, vec2 w, float litFraction, float age, float grime, vec3 tint, float seed) {
    vec2 h = paneHalf(style);
    vec2 level = max(log2(w * 3.2), vec2(0.0));
    vec2 l0 = floor(level), s = exp2(l0);
    vec2 stay = 1.0 - smoothstep(0.15, 0.85, level - l0);          // of those that the next level leaves out
    vec2 offset = floor(vec2(mcHash12(vec2(seed * 71.0, 3.0)), mcHash12(vec2(seed * 37.0, 5.0))) * 64.0);
    vec2 wide = max(h, w * 0.5);                                    // (a light is a pixel across at least)
    vec2 first = floor((x - 0.5 + offset) / s);
    vec3 sum = vec3(0.0);
    for (int j = 0; j < 2; ++j) {
        for (int i = 0; i < 2; ++i) {
            vec2 k = first + vec2(float(i), float(j));
            vec2 id = k * s - offset;
            vec2 a = max(x - w * 0.5, id + 0.5 - wide), b = min(x + w * 0.5, id + 0.5 + wide);
            vec2 part = max(b - a, vec2(0.0)) / w;
            float cover = min(part.x, 1.0) * min(part.y, 1.0);
            if (cover <= 0.0) continue;
            if (mod(k.x, 2.0) > 0.5) cover *= level.x > 0.0 ? stay.x : 1.0;
            if (mod(k.y, 2.0) > 0.5) cover *= level.y > 0.0 ? stay.y : 1.0;
            vec4 room = cellLight(style, id, litFraction, age, grime, tint, seed);
            sum += room.rgb * (room.a * cover);
        }
    }
    return sum;
}

// The near walls' mirrors (Renderer::renderMirrors): the city drawn again as it is seen in the plane of this wall, looked up at this very pixel.
// rgb and how much of it there is (a: 0 where this wall has no mirror).
uniform int uMirrorCount;
uniform float uInMirror;             // 1 in the mirrored pictures themselves: their own glass shows the plain sky
uniform sampler2DArray uMirrorTex;   // a layer each
uniform vec2 uMirrorReach;           // metres: where the reflections begin to give way to the dull sheen, and where they end
uniform mat4 uMirrorVP[24];
uniform vec4 uMirrorEye[24];     // w: how far it has come in
uniform vec4 uMirrorPlane[24];
uniform vec4 uMirrorRect[24];
uniform float uMirrorSpread[24]; // metres before and behind its plane that are its building's too (terraces)
uniform float uMirrorScale[24];  // how much of its layer each picture takes (the far ones are drawn at half the size)
uniform vec3 uGlassFresnel;   // clear glass: what it mirrors face-on (0.08, a double pane), the falloff's power (5), the most it ever mirrors

// Schlick: how much of the light a pane turns back, 0 to 1. n the wall's outward normal, v to the eye; from behind it is the same pane.
float glassReflection(vec3 n, vec3 v, float f0) {
    float ndv = clamp(abs(dot(n, v)), 0.0, 1.0);
    return min(f0 + (1.0 - f0) * pow(1.0 - ndv, uGlassFresnel.y), uGlassFresnel.z);
}

// The terraces and piers of a building lie a few metres before or behind the wall whose picture it is: the ray turned back off them is followed
// some way out, and the picture looked up where it gets to.
vec4 mirrored(vec3 p, vec3 n, float dist) {
    if (uMirrorCount == 0 || dist > uMirrorReach.y) return vec4(0.0);
    vec4 loose = vec4(0.0);
    for (int i = 0; i < uMirrorCount; ++i) {
        vec4 rect = uMirrorRect[i], plane = uMirrorPlane[i];
        if (rect.z <= rect.x || dot(n, plane.xyz) < 0.999 || abs(dot(p, plane.xyz) + plane.w) > uMirrorSpread[i]) continue;
        float before = dot(p, plane.xyz) + plane.w;
        bool own = abs(before) <= 0.3;
        if (!own && loose.a > 0.0) continue;
        vec3 way = p - uMirrorEye[i].xyz;
        if (!own) {
            vec3 off = 2.0 * before * plane.xyz;   // (the eye turned over in this very terrace, from the one the picture was made from)
            way = p + normalize(way - off) * 80.0 - uMirrorEye[i].xyz;
        }
        vec4 c = uMirrorVP[i] * vec4(way, 1.0);
        if (c.w <= 0.0) continue;
        vec2 at = c.xy / c.w * 0.5 + 0.5;
        vec2 in_ = smoothstep(rect.xy - 1e-4, rect.xy + vec2(rect.x > 0.0 ? 0.02 : 0.0, rect.y > 0.0 ? 0.02 : 0.0), at) *
                   (1.0 - smoothstep(rect.zw - vec2(rect.z < 1.0 ? 0.02 : 0.0, rect.w < 1.0 ? 0.02 : 0.0), rect.zw + 1e-4, at));
        float k = in_.x * in_.y * uMirrorEye[i].w * (1.0 - smoothstep(uMirrorReach.x, uMirrorReach.y, dist));
        if (k <= 0.0) continue;
        vec4 seen = textureLod(uMirrorTex, vec3(at * uMirrorScale[i], float(i)), 0.0);
        k *= smoothstep(0.0, 0.5, seen.a);   // (0: a part of the wall that was not in view when the picture was made)
        if (k <= 0.0) continue;
        if (own) return vec4(seen.rgb, k);
        loose = vec4(seen.rgb, k);
    }
    return loose;
}

// The domes' reflections (Renderer::renderMirrors): the city round each of them on the six sides of a cube, a layer a side. Looked up along the
// ray turned back off the glass, from where it leaves the dome to where it meets the ground (or some way out): what stands near is seen in its
// place, and not as if it were at the end of the world. Of the dome and of the drum it stands on.
uniform int uDomeCount;
uniform sampler2DArray uDomeTex;
uniform vec4 uDomeAt[4];     // the cube's middle; w: how far it has come in
uniform vec4 uDomeInfo[4];   // its radius, the ground's height, its top's, and which sides are at half the size (a bit each)

vec4 domed(vec3 p, vec3 n, float dist) {
    if (uDomeCount == 0 || (uShape != 1 && uShape != 4) || dist > uMirrorReach.y) return vec4(0.0);
    for (int i = 0; i < 4; ++i) {
        vec4 at = uDomeAt[i], info = uDomeInfo[i];
        if (at.w <= 0.0 || length(p.xz - at.xz) > info.x * 1.03 || p.y < info.y - 1.0 || p.y > info.z + 0.5) continue;
        vec3 R = reflect((p - uCameraPos) / max(dist, 1e-3), n);
        float far = 250.0;
        if (R.y < -0.001) far = min(far, max(p.y - info.y, 0.5) / -R.y);
        vec3 D = p + R * far - at.xyz, a = abs(D);
        // (the sides' own frames: Renderer::renderMirrors has the same)
        float side;
        vec2 q;
        if (a.x >= a.y && a.x >= a.z) { float s = D.x > 0.0 ? 1.0 : -1.0; side = s > 0.0 ? 0.0 : 1.0; q = vec2(D.z * s, D.y) / a.x; }
        else if (a.y >= a.z)          { float s = D.y > 0.0 ? 1.0 : -1.0; side = s > 0.0 ? 2.0 : 3.0; q = vec2(D.x * s, D.z) / a.y; }
        else                          { float s = D.z > 0.0 ? 1.0 : -1.0; side = s > 0.0 ? 4.0 : 5.0; q = vec2(-D.x * s, D.y) / a.z; }
        vec2 uv = q / 1.02 * 0.5 + 0.5;
        if (((int(info.w + 0.5) >> int(side)) & 1) != 0) uv *= 0.5;
        float k = at.w * (1.0 - smoothstep(uMirrorReach.x, uMirrorReach.y, dist));
        return vec4(textureLod(uDomeTex, vec3(uv, float(i) * 6.0 + side), 0.0).rgb, k);
    }
    return vec4(0.0);
}

// From main(): the highlight widened by what a pixel covers.
    // Specular antialiasing. A smooth lobe on a facet a fraction of a pixel
    // across lands in one frame and misses the next, and the bloom turns
    // every hit into a flashing blob - which is the flicker on anything
    // shiny. The lobe is widened by how fast the normal turns across the
    // pixel (Tokuyoshi and Kaplanyan's kernel) and by how much surface the
    // pixel covers, so a highlight smaller than a pixel spreads into a
    // dimmer, steadier one rather than strobing.
    {
        vec3 dndx = dFdx(N), dndy = dFdy(N);
        float variance = 0.25 * (dot(dndx, dndx) + dot(dndy, dndy));
        float footprint = length(fwidth(vWorld));
        a2 = clamp(a2 + min(variance * 2.0, 0.18) + clamp(footprint * 0.004, 0.0, 0.03), 0.0, 1.0);
    }
    float ndh = max(dot(N, H), 0.0);
    float denom = ndh * ndh * (a2 - 1.0) + 1.0;
    float D = a2 / max(MC_PI * denom * denom, 1e-5);
    float fresnel = mix(0.04, 1.0, pow(1.0 - max(dot(N, V), 0.0), 5.0));
    fresnel = mix(fresnel, 1.0, metalness * 0.6);
    vec3 specTint = mix(vec3(1.0), albedo, metalness);
    vec3 specular = gSun * D * fresnel * ndl * 0.03 * specTint;
    specular *= 1.0 - uSkyParams.w * 0.7;
    // And never more than a few times the sun on a lit surface: a single
    // pixel brighter than that only feeds the bloom a flash.
    specular = min(specular, vec3(4.0));
