// A light seen as a light (gfx::kShapeLightSprite): a vehicle's head and
// tail lamps, its repulsors and its beacons, and the single light a far
// vehicle is: a dot about a pixel across far off, growing smoothly to a
// couple of pixels as it comes in, then splitting into its lamps (the
// stand-in, world/vehicle.cpp), each with a small halo. No star of
// streaks: it is a light seen at a distance, not a lens effect.
//
// The instance is a mass instance read differently:
//   iPos       the lamp's centre
//   iSize.x    its brightness (1 a headlamp at the reference distance)
//   iSize.y    how much glare it throws: halo and streaks (0..1)
//   iSize.z    the lamp's own radius, metres
//   iYawTaper.x   the way it faces (yaw), z: 1 it faces forward, -1 back,
//                 0 every way - a headlamp is bright from in front only
//   iGlow.rgb  its colour; iGlow.a its strength (0 off)
//
// Brightness grows as the light comes closer (inverse distance, held
// between limits), and the glare with the square root of it: a far light
// is a point, a near one dazzles, and in between it grows smoothly - it is
// seen coming closer rather than appearing.

layout(location = 0) in vec3 aPos;
layout(location = 3) in vec3 iPos;
layout(location = 4) in vec3 iSize;
layout(location = 5) in vec4 iYawTaper;
layout(location = 8) in vec4 iGlow;
layout(location = 11) in vec4 iInk;   // the NOIR ink (world::MassInk)

uniform float uPixelAngle;

out vec2 vPx;          // this fragment from the centre, pixels
out float vCorePx;     // the core's radius, pixels
out float vGlarePx;    // the glare's scale, pixels
out float vCover;      // the core's light over its drawn size (a sub-pixel lamp)
out vec3 vColour;      // colour times brightness
out float vGlare;
out float vStarPx;     // a star's spikes, pixels (iYawTaper.w; 0: a plain light)
flat out vec3 vAirPass;
flat out float vInk;        // its NOIR ink's code, 0 none
flat out float vInkReach;   // and how much of it is kept this far off (common.glsl)

void main() {
    vec3 c = iPos;
    vec3 toEye = uCameraPos - c;
    float dist = max(length(toEye), 0.05);
    vec3 eyeDir = toEye / dist;
    float pixel = max(dist * uPixelAngle, 1e-5);

    // Facing: a lamp aimed at the eye is far brighter than one seen from
    // the side; from behind, almost nothing.
    float yaw = iYawTaper.x;
    vec3 forward = vec3(sin(yaw), 0.0, -cos(yaw)) * sign(iYawTaper.z);
    float facing = dot(forward, eyeDir);
    float aim = mix(1.0, 0.06 + 0.94 * smoothstep(-0.15, 0.85, facing), abs(iYawTaper.z));

    // Closer, brighter: against a light 600 m off.
    float nearer = clamp(600.0 / dist, 0.35, 6.0);
    float brightness = iSize.x * iGlow.a * aim * nearer;

    float physical = max(iSize.z, 0.02);
    // A dot: about a pixel far off, growing smoothly to two as it comes
    // in (and to the lamp's own size once that is larger), full bright
    // however small - a light, not a speck that fades.
    float grow = smoothstep(0.35, 2.0, nearer);
    float corePx = max(physical / pixel, 0.8 + 1.4 * grow);
    vCover = 1.0;
    // A small halo round it, a few pixels at most.
    float glarePx = min((0.8 + 2.2 * iSize.y) * sqrt(max(brightness, 0.0)), 5.0);
    vCorePx = corePx;
    vGlarePx = max(glarePx, corePx);
    vGlare = iSize.y;
    vColour = iGlow.rgb * brightness;
    // A star (iYawTaper.w > 0, the spaceport's payload in flight): four long spikes and four short ones, that many pixels long, and a wide halo.
    vStarPx = max(iYawTaper.w, 0.0);

    // The quad: wide enough for the halo.
    float halfPx = max(max(corePx * 2.0, vGlarePx * 3.0), vStarPx) + 1.0;
    vec3 right = normalize(cross(vec3(0.0, 1.0, 0.0), eyeDir) + vec3(1e-4, 0.0, 0.0));
    vec3 up = cross(eyeDir, right);
    vPx = aPos.xy * halfPx;
    vec3 w = c + (right * aPos.x + up * aPos.y) * halfPx * pixel;
    vec3 airLight = mcApplyAtmosphere(vec3(0.0), c);
    vAirPass = mcApplyAtmosphere(vec3(1.0), c) - airLight;
    vInk = iInk.x;
    vInkReach = mcInkReach(dist);
    gl_Position = mcClip(w);
}
