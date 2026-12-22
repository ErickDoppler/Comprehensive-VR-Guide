# Make this project work properly in VR

You are a coding session. This file was given to you to add VR to the project you are working in, or to repair VR it already has.
It was written from a finished game (C++, OpenGL 4, OpenXR, Quest 2 over the Oculus PC runtime) in which every problem below occurred
and was fixed. Follow it and those problems should not appear at all.

The `reference/` folder beside this file holds the working source of that game. It is there to read and copy from, not to compile as it is.

**Contents**

0. How to work, and in what order
1. The twelve rules
2. Audit of the project
3. Runtime, session and swapchains
4. The frame loop: no jerking
5. Eye matrices and precision: close things hold still
6. The near plane: close things are not cut open
7. Layers: nothing jumps when the head turns
8. Full resolution
9. Both eyes in one pass
10. No shimmering lights
11. Reflections
12. Panels, menus and pointers, for controllers and mouse
13. Glass and glass damage
14. Comfort, recentring, sound, monitor, settings
15. Frame rate
16. Diagnostics
17. Symptom → cause table
18. Do not
19. Acceptance checklist and what to ask the user to try
20. Other APIs and engines
21. Reference files

How sure each part is:

- **[proven]** used in the source game and accepted by its user in a real headset.
- **[advice]** sound practice, but not tried there. Check it in this project.
- Unmarked text explains, or is ordinary API usage.

---

## 0. How to work, and in what order

**Rules of work**

- You cannot see through the headset. Never report a headset fix as verified until the user has confirmed it.
- A simulated headset (section 16) proves geometry, crashes and cost. It does **not** show jerking, warping or shimmer: those are partly made by
  the headset's own compositor.
- Find the cause in the code before changing anything. Do not tune constants in a loop of test runs.
- Keep the flat-screen version unchanged. VR is a second output, chosen at run time. If no headset is found or anything fails, the program carries on flat.
- If an engine (Unity, Unreal, Godot, three.js) already owns a step, use its setting instead of writing your own. See section 20.

**Order of building.** Each step can be tested by itself, and later steps depend on earlier ones.

| Step | Build | Section | Done when |
|---|---|---|---|
| 1 | Audit | 2 | You can name the file and line of every item in the table |
| 2 | Runtime, session, swapchains, fake headset | 3, 16 | Both eyes clear to a colour; the program survives headset off, asleep, unplugged |
| 3 | Frame loop and timing | 4 | One `dt` from display times drives everything |
| 4 | Eye matrices, one placing function in all shaders | 5 | World is drawn in both eyes and flat output is unchanged |
| 5 | Near plane | 6 | Nothing is cut open at hand's length |
| 6 | Effects switched off for VR, full resolution | 8, 10 | Eye size equals the runtime's recommendation |
| 7 | Layers for cockpit, HUD, panels | 7 | They are submitted as quads, with a fallback |
| 8 | Controllers, pointer, menus, recentring | 12, 14 | The whole program can be used without taking the headset off |
| 9 | One pass for both eyes | 9 | Same picture as two passes, about half the draw work |
| 10 | Shimmer pass over every shader with fine detail | 10 | |
| 11 | Reflections, glass | 11, 13 | |
| 12 | Frame rate | 15 | |
| 13 | Checklist, then the user tests | 19 | |

If VR already exists and is faulty, do the audit, go to the table in section 17, and still check rules 1 to 12.

---

## 1. The twelve rules

1. **Time comes from the headset.** Everything that moves is stepped by the difference between predicted display times, never by the wall clock.
2. **Locate the head as late as possible**, after every wait, and submit exactly the pose and field of view you rendered with.
3. **Never add a large position to a small one in 32-bit floats.** Subtract the anchor first, then the head offset, in every vertex shader.
4. **What is near and rides with the viewer goes on its own compositor layer** (cockpit, HUD, panels), not into the world's picture.
5. **What the near plane cuts is drawn again** in a close depth range, or the depth buffer is reversed so that the near plane can be close.
6. **The main view is always full resolution**, at every distance. No dynamic scaling, no upscaler on the world.
7. **Detail level does not follow the frame rate.** Changing detail is seen as shimmer.
8. **Nothing is thinner than a pixel.** Widen it to a pixel and dim it, or replace it by its average.
9. **Both eyes see the same decisions**: one culling, one level of detail, one set of reflections, one noise pattern, chosen from the point between the eyes.
10. **No history and no lens effects**: no TAA, motion blur, ghosting, screen shake, lens flare on near layers, or film grain.
11. **The monitor never paces the headset**: vsync off, nothing drawn to the window.
12. **Every control works from the headset**, and mouse and keyboard keep working too. The device used last owns the pointer.

---

## 2. Audit of the project

Fill in this table before writing code.

| Find | Why |
|---|---|
| Main loop; where `dt` is measured; every other clock (`now()`, frame counters, timers in shaders) | Section 4 |
| Fixed-step physics and whether drawing interpolates | Section 4 |
| Worker threads that step the world while a frame is drawn | Section 4 |
| Where view and projection are built; every shader that writes the final position | Section 5 |
| World size, units, where the origin is, float or double positions | Section 5. More than about 1 km from the origin will tremble |
| Near and far planes, depth format, depth direction | Section 6 |
| Culling, level of detail, streaming: which camera they use | Rule 9 |
| Render-target sizes, dynamic resolution, upscalers | Section 8 |
| Post effects: TAA, motion blur, bloom, flare, grain, vignette, chromatic aberration, depth of field | Rule 10 |
| Anything screen-space: reflections, ambient occlusion, outlines, cursor, text placed in pixels | Differs per eye, or has no meaning |
| UI: how it is drawn, how the pointer reaches it, what units it uses | Section 12 |
| Everything that offsets the camera: shake, bob, zoom, recoil, cutscenes | Section 14 |
| Every `swap`/`present`, vsync, frame limiter | Section 14 |
| Loading screens and any code that blocks for more than a frame | Section 4 |
| Billboards and sprites: how they face the camera | Must face the eye's *position*, not lie in the screen plane, or they roll with the head |

Billboards: build the axes from world up and the direction to the eye. A sprite aligned to the camera's own up vector tilts when the head tilts.

---

## 3. Runtime, session and swapchains

Use OpenXR. Working code: `reference/vr.hpp`, `reference/vr.cpp`.

**Finding a headset.** The normal way is the official OpenXR loader. The source game links no loader: it reads the active runtime's manifest
(environment `XR_RUNTIME_JSON`, or registry `HKLM\SOFTWARE\Khronos\OpenXR\1`, value `ActiveRuntime`), loads the `library_path` it names and calls
`xrNegotiateLoaderRuntimeInterface`. That removes a DLL to ship. Either is fine. Offer a cheap `present()` test that runs before the graphics
context is made, and a setting to turn VR off.

**Start-up order (OpenGL)**

1. `xrCreateInstance` with `XR_KHR_opengl_enable`; `xrGetSystem` for a head-mounted display.
2. `xrGetOpenGLGraphicsRequirementsKHR`. This call is compulsory before creating the session, even if you ignore the answer.
3. `xrCreateSession` with the current `HDC`/`HGLRC` (or the Xlib binding).
4. Reference space: `LOCAL` for seated programs; `STAGE` or `LOCAL_FLOOR` for walking about. Fall back if refused.
5. `xrEnumerateViewConfigurationViews` for the recommended size of each eye.
6. Swapchains, action sets, then `xrAttachSessionActionSets` once.

Any failure: destroy what was made, log the reason, continue flat.

**Swapchains [proven]**

- Colour format: `GL_SRGB8_ALPHA8` first, `GL_RGBA8` as fallback.
- One swapchain per eye, exactly the size you draw, always submitted whole. Do not draw into a corner of a larger image: runtimes disagree on
  which corner is the origin.
- Your own depth buffer; attach the acquired image to your framebuffer every frame.
- Brightness trap: if your shader already writes display-encoded colour, keep `GL_FRAMEBUFFER_SRGB` **off** when writing to the sRGB image. If it
  writes linear light, turn it **on**. Wrong either way gives a washed-out or a too-dark picture.

**Session states**

| Event | Do |
|---|---|
| `READY` | `xrBeginSession` |
| `STOPPING` | `xrEndSession`; stop frames, keep polling |
| `EXITING`, `LOSS_PENDING`, instance loss | Shut VR down, continue flat |
| `REFERENCE_SPACE_CHANGE_PENDING` | Take your own seat origin afresh (section 14) |

`xrWaitFrame` and `xrBeginFrame` must always be matched by `xrEndFrame`, also when `shouldRender` is false (then submit zero layers). A loading
screen started in the middle of a frame must close that frame first.

---

## 4. The frame loop: no jerking

**What it looks like:** things move forward, a little back, then forward again, at a steady frame rate too.

There are four separate causes. Fix all of them.

### 4.1 The step comes from the wrong clock [proven]

The loop's own time wanders by a millisecond or two. The headset shows pictures at a fixed rhythm. Use the headset's rhythm.

```cpp
XrFrameState frame{XR_TYPE_FRAME_STATE};
xrWaitFrame(session, &waitInfo, &frame);

double dt = 1.0 / displayRate;                                  // first frame, or time did not advance
if (lastShown > 0 && frame.predictedDisplayTime > lastShown)
    dt = (frame.predictedDisplayTime - lastShown) * 1e-9;
lastShown = frame.predictedDisplayTime;
dt = std::min(dt, 0.1);                                         // a long pause must not leap
```

- One `dt` for simulation, animation, stick turning, travelling and shader time.
- Set `lastShown = 0` on leaving VR. Keep the old timing outside VR.
- With fixed-step physics, feed this `dt` to the accumulator and interpolate between the last two states when drawing.

### 4.2 The viewer's own movement uses last frame's interval [proven]

This is easy to miss. If `dt` is taken at the top of the loop, before `xrWaitFrame`, it is the *previous* interval. With uneven frames the whole
world then jerks past the eye. The vehicle or rig that carries the viewer must move by **this frame's display time minus last frame's display
time**, worked out after `xrWaitFrame`. If the rest of the world is stepped early on a worker thread, its older `dt` is tolerable; the viewer's own is not.

### 4.3 The head pose is stale [proven]

Whatever you wait for between locating the head and drawing makes the pose old. In the source game a wait for the world step came after the
head was located: the pose was 40 ms old, late when turning and trembling when still.

Correct order:

```
1  finish waiting for worker threads (the world step)
2  read window events, menus, input that needs no pose
3  xrWaitFrame → xrBeginFrame
4  sync actions, locate controllers and eyes at frame.predictedDisplayTime     ← as late as possible
5  move the viewer's vehicle by the exact display interval
6  cull and gather, from the point between the eyes
7  start the next world step on a worker
8  draw both eyes, then the layers
9  flush, release the swapchain images, xrEndFrame with the poses from step 4
```

- Submit in `XrCompositionLayerProjectionView` the very `pose` and `fov` returned in step 4. Do not submit a smoothed, clamped or recentred
  pose. The compositor corrects from what you say you drew.
- Never filter or smooth the head pose.
- `glFlush()` before releasing the images. Otherwise the last commands can wait in the driver.

### 4.4 Something else sets the pace

- vsync **off** in VR (swap interval 0), no frame limiter, no per-frame window swap, no `glFinish`, no readback in the frame.
- No blocking work in the frame: file loading, shader compiling and large uploads are spread out (section 15).
- During long loading keep submitting frames with a simple panel. Otherwise the runtime shows its own waiting screen.

---

## 5. Eye matrices and precision: close things hold still

**What it looks like:** walls, dashboards and leaves near the face tremble or break apart with tiny head movements. Distant things look fine. A
monitor hides it.

**Cause:** a 32-bit float at 5 km moves in steps of about 0.5 mm, at 100 km 8 mm. If the eye position, or `-R * eye` in the view matrix, is computed there,
near things jump by several pixels, differently in each eye.

### 5.1 Split the eye [proven]

```cpp
// anchor: the vehicle or rig in the world. Does not contain the head.
// head:   the eye's offset from the anchor, a few metres at most. Computed from the rig's ROTATION and the tracked pose only,
//         never as (eyeWorld - anchor): that difference is already rounded.
Mat4 rigTurn = rotationOnly(rig);
Vec3 head    = rigTurn * eyeLocalPosition;
Mat4 viewRot = transpose(rigTurn * eyeLocalRotation);        // no translation at all
set("uViewProjRel", projection * viewRot);
set("uViewEye",  anchor);
set("uViewHead", head);
```

```glsl
vec4 mcClip(vec3 world) {
    vec3 rel = (world - uViewEye) - uViewHead;   // in this order: the first difference is exact near the eye
    return uViewProjRel * vec4(rel, 1.0);
}
```

- **Every** vertex shader goes through this one function. One left on the old matrix draws in the wrong place, or fights for depth.
- Keep a full view-projection matrix for culling only.
- Large or moving worlds: store positions as `double`, or as chunk + local offset, and subtract the anchor before converting to float.
- Anything added to the eye (a seat offset, for example) must go into `head` too.

### 5.2 What rides with the viewer is drawn about the eye [proven]

For the cockpit, hands and HUD do not use world coordinates at all: model matrix = the vehicle's rotation with translation `-head`, view = rotation only,
camera position = `(0,0,0)`. A 1 mm error half a metre away is a pixel or two, changing every frame.

### 5.3 The projection is lopsided

```cpp
// l, r, d, u: tan(fov.angleLeft), tan(angleRight), tan(angleDown), tan(angleUp). Left and down are negative.
m[0]  = 2 / (r - l);        m[5] = 2 / (u - d);
m[8]  = (r + l) / (r - l);  m[9] = (u + d) / (u - d);
m[10] = (f + n) / (n - f);  m[14] = 2 * f * n / (n - f);   // OpenGL depth -1..1
m[11] = -1;
```

- To change the depth range, change only `m[10]` and `m[14]`. The rest is the headset's own shape and must stay exact.
- The optical centre is not the middle of the image. Effects centred on the screen (vignette) are centred at `0.5 - 0.5 * (r + l) / (r - l)`
  across, and the same with `u`, `d` up.
- Pixel size for detail levels: `2 / (m[5] * height)`, not a stored field of view.
- Do not build a symmetric matrix from an average field of view, and do not place the eyes at a fixed ±32 mm. Use the located poses.

### 5.4 Culling [proven]

Cull once with a frustum that holds both eyes: position between the eyes, orientation of the head, the widest tangents of either eye on each side. Culling
with the flat game's camera makes the world vanish where the head turns. Streaming, detail levels and shadow ranges use the same point.

---

## 6. The near plane: close things are not cut open

**What it looks like:** walls, floors and trees within arm's reach are sliced off and one sees through them. Or, with a very small near plane, distant
surfaces flicker against each other.

A viewer in VR leans out and puts their head next to things. Choose one of these.

**A. Reversed depth [advice: the best choice for a new project].** 32-bit float depth, near mapped to 1 and far to 0, depth test `GREATER`, clear to 0, and in
OpenGL `glClipControl(GL_LOWER_LEFT, GL_ZERO_TO_ONE)`. Near can then be 0.03 to 0.05 m with a far plane of many kilometres, and nothing below is needed.
Every shader that reads depth, every shadow comparison and every polygon offset must be checked.

**B. Two depth ranges [proven].** Used where the renderer depends on ordinary depth. The source game's world runs from 4 m to 160 km; the cockpit
from 0.05 m to 12 m.

1. Draw the world, near plane 4 m.
2. If anything solid is within reach, clear depth and draw *only what is near* again with the range 0.05 m to 4.4 m (a little past the near plane).
   Same projection, only `m[10]` and `m[14]` changed.
3. Clear depth, draw the cockpit in 0.05 to 12 m.

Lessons that cost time:

- The "within reach" test must use the reach to the **corner** of the wide headset view and to any side, not only ahead: 9 m for a 4 m near plane.
- It must include everything solid: walls, ground, roofs, trees, vehicles, characters, and things that belong to another draw path (instanced, GPU-driven).
- Collect the close objects into their own small list each frame. Drawing the whole world twice costs as much as a third eye.
- If the world was drawn for both eyes in one pass and copied into the eye, this second draw must **not** take the copied layer. That exact bug left
  the walls out.
- Fire and smoke drawn before the redraw are painted over by it. Skip the redraw while a flame is close, or draw them after.

Also clear the world picture to the fog colour, not black, so a missed surface reads as haze and not as a hole.

---

## 7. Layers: nothing jumps when the head turns

**What it looks like:** when turning the head, the HUD, dashboard, window frames or pointer shake, swim or tear, though the world is steady. Recordings of
the eye images look perfect.

**Cause:** when your frame rate is below the headset's, its compositor shows your last picture again, turned to the new head pose. It treats the picture as if it
were *far away*. For things within a metre that is wrong, and they jump with every shown frame. The error is added after your picture is finished,
which is why recordings and simulated headsets do not show it.

**Fix [proven]:** give near things to the compositor as quad layers placed in the play space. It then draws them itself, at the full refresh rate, in
the right place for the newest head pose.

| Layer, back to front | Holds |
|---|---|
| Projection layer | The world |
| Quad per eye: cockpit | Everything that rides with the viewer: cabin, glass, hands and pointers, open panels |
| Quad per eye: HUD | Readouts |

```cpp
XrCompositionLayerQuad q{XR_TYPE_COMPOSITION_LAYER_QUAD};
q.layerFlags    = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;   // premultiplied alpha
q.space         = playSpace;                                             // not VIEW space: it must stay put while the head turns
q.eyeVisibility = eye == 0 ? XR_EYE_VISIBILITY_LEFT : XR_EYE_VISIBILITY_RIGHT;
q.subImage      = wholeImageOf(chain[eye]);
q.pose          = placeInPlaySpace;
q.size          = {widthMetres, heightMetres};
```

**The cockpit quad** is as large as the eye's whole view, 0.9 m in front of that eye, facing it. Draw the cockpit into it with the eye's normal
projection:

```cpp
const float away = 0.9f;                                  // about the dashboard's distance
centre = eye.pos + eye.x * (away * 0.5f * (tanR + tanL))  // the lopsided frustum's middle
                 + eye.y * (away * 0.5f * (tanU + tanD))
                 - eye.z * away;
width  = away * (tanR - tanL);
height = away * (tanU - tanD);
```

Seen from the pose it was drawn from, it matches the world picture exactly. As the head moves on, it moves like something 0.9 m away.

**The HUD quad** is the HUD's true plane in the play space, drawn flat at about 1200 pixels per metre, at most 4096 wide. Let its size grow in steps so that
the swapchain is rarely remade.

Details:

- One swapchain per eye and per layer. Release every acquired image, drawn into or not.
- **Order is by list, not depth.** A quad always covers the layers before it. World geometry can never stand in front of the cockpit quad, so put
  only things there that are always nearer than the world. If a yoke hides part of the HUD, mask the HUD while drawing it.
- The compositor blends in **linear light** when the images are sRGB. Multiply by alpha in linear light, then encode. A monitor copy must blend
  the same way, or it looks different from the headset.
- Smooth the edges of the layer including its **alpha** (add part of the alpha to the edge detector's brightness): a dark frame's edge exists only there.
- Full-picture effects (poison, blackout, glitch) need one picture. While one is active, draw everything into the projection layer.
- Fallback: if a swapchain is refused or `xrEndFrame` fails with the quads, set a flag, draw near things into the eye picture from then on, and log it.
- A layer attached to the vehicle is right because the play space rides on the vehicle. For a panel fixed in the *world* while the rig travels, compute its
  place in the play space again each frame.
- When recentring turns or moves your seat frame, transform quad poses **back** into the raw play space before submitting them.

**Other causes of the same look**

| Cause | Check |
|---|---|
| Frame-synthesis (Oculus "Asynchronous Spacewarp", SteamVR "Motion Smoothing") tears and wobbles near edges | Ask the user to turn it off while judging. The Oculus one is in the Oculus Debug Tool and comes back after a restart. Do not change it yourself |
| Submitted pose differs from the rendered one | Section 4.3 |
| Near things placed from a rounded world position | Section 5.2 |
| UI fixed to the head (`VIEW` space) | Feels stuck to the face; use a place in the vehicle or the room |
| A reflection probe that moves with the eye | Section 13.3 |

---

## 8. Full resolution

**[proven]** The main view is drawn at the runtime's recommended size, scale 1.0, always, at every distance.

| Check | Fix |
|---|---|
| Dynamic resolution runs in VR | Off. In the source game it sat at 72 % with no gain in frame rate and a clearly worse picture |
| Upscaler (FSR, DLSS, TAA upsampling) on the world, even only beyond some distance | Off. FSR on the far city alone shimmered in the headset |
| Eye size taken from the window | Use `recommendedImageRectWidth/Height` |
| Detail level computed from a reduced height | Compute from the full height |
| Detail governor lowers detail when slow | Off. The far city turned coarse and its lights shimmered |
| Half-resolution fog, clouds, light shafts leave blocky edges | Upsample with regard to depth |
| Textures without mipmaps, or without anisotropic filtering | Add both |

A quality setting may scale the whole picture (for example 50 to 150 %, default 100). It is the user's choice and never moves by itself. Log the size in use.

Anti-aliasing without history: a cheap edge filter after tone mapping (FXAA type), once per eye picture and once per layer **[proven]**, or 4× MSAA in a forward
renderer **[advice]**. Not TAA.

Reduced resolution is acceptable only in **reflections** (section 11).

---

## 9. Both eyes in one pass

Drawing the scene twice doubles the CPU's draw work. With multiview the scene is submitted once and the GPU runs the vertex shader for each eye.

**[proven]** OpenGL, `GL_OVR_multiview2`:

```cpp
// colour, extra outputs and depth: GL_TEXTURE_2D_ARRAY with 2 layers, full eye size, the same formats as the scene target
glFramebufferTextureMultiviewOVR(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, colour, 0, /*baseView*/0, /*views*/2);
glFramebufferTextureMultiviewOVR(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,  depth,  0, 0, 2);
```

```glsl
#extension GL_OVR_multiview2 : require
#define MC_MULTIVIEW 1
#ifdef MC_MULTIVIEW
layout(num_views = 2) in;                    // vertex shader only
uniform mat4 uViewProjRelMV[2];
uniform vec3 uViewEyeMV[2], uViewHeadMV[2];
#define uViewProjRel uViewProjRelMV[gl_ViewID_OVR]
#define uViewEye     uViewEyeMV[gl_ViewID_OVR]
#define uViewHead    uViewHeadMV[gl_ViewID_OVR]
#else
uniform mat4 uViewProjRel; uniform vec3 uViewEye, uViewHead;
#endif
```

Because every shader already uses `mcClip()` (section 5), the same source compiles for one eye or two: only a `#define` differs.

**Order**

1. Prepare both eyes' matrices first.
2. Cull once for both (section 5.4). Upload instances once.
3. One pass: sky, ground, buildings, vehicles, characters, foliage, glass, holograms; everything in the world that you can.
4. `glCopyImageSubData` each layer into that eye's target.
5. Per eye: near redraw, particles or passes not yet converted, bloom, tone mapping, edge filter, the layers.

**Limits and traps**

- Both eyes must have the same size.
- Position-dependent values in the *fragment* shader (view vector, reflections) need the eye too. `gl_ViewID_OVR` works there with multiview**2**.
- No geometry or tessellation shaders. Timer queries around a multiview pass are invalid: skip them, and measure with `glFinish` in a development build.
- Do not blit from or read back a multiview framebuffer. Copy the layers.
- A second draw for one eye must not use the two-eye program or the copied layer.
- Compile failure, missing extension or incomplete framebuffer: log it and draw each eye by itself. That path must stay working.
- Test: draw the same view both ways and compare the pictures.

Other APIs are in section 20.

---

## 10. No shimmering lights

**What it looks like:** distant lamps and windows sparkle, blink, crawl or form moving patterns with every small head movement. The head never holds
still, so in VR it is constant, and there is no temporal smoothing to hide it.

**One principle:** nothing smaller than a pixel may be decided by "hit or miss". Let `px` be the size of a pixel on the surface (`fwidth`).

### 10.1 Lamps [proven]

Draw them as camera-facing sprites with a **minimum size in pixels**. In the source game the core never has a radius under 0.8 pixel (1.6 across) and grows smoothly as
it comes nearer.

```glsl
float pixel  = max(dist * uPixelAngle, 1e-5);            // metres one pixel covers there
float corePx = max(lampRadius / pixel, 0.8);             // never thinner
float dim    = min(1.0, pow(lampRadius / pixel / corePx, 2.0));   // use for glowing shapes that keep their total light
```

Use `dim` for glowing strips and panels: wider, but fainter by the same amount. For lamps that are meant as points of light, leave it out and let brightness fall
with distance between fixed limits.

### 10.2 Repeating detail: windows, grilles, tiles [proven]

Do not test "is this pixel inside a window". Compute **how much of the pixel** the windows cover, with a box filter:

```glsl
// How much of the interval up to x is covered by pulses of width d, one per unit
float pulseSum(float x, float d) { return floor(x) * d + min(fract(x), d); }
float cover(float x, float px, float d) { return (pulseSum(x + px * 0.5, d) - pulseSum(x - px * 0.5, d)) / px; }
// a pane of half width h in the middle of each cell: cover(x - 0.5 + h, px, 2.0 * h)
colour = mix(wall, glass, cover_x * cover_y);
```

Lit windows far away: when they become smaller than a few pixels, draw every second, then every fourth one, each at least a pixel wide, and fade those that drop out. Every
level must give the same average light. Interiors behind windows give way to a flat light at 4 to 6 pixels per window.

### 10.3 Highlights [proven]

A glossy highlight smaller than a pixel strobes, and bloom turns it into a flash.

```glsl
vec3 dndx = dFdx(N), dndy = dFdy(N);
float variance = 0.25 * (dot(dndx, dndx) + dot(dndy, dndy));
a2 = clamp(a2 + min(variance * 2.0, 0.18) + clamp(length(fwidth(worldPos)) * 0.004, 0.0, 0.03), 0.0, 1.0);
...
specular = min(specular, vec3(4.0));                     // no single pixel feeds the bloom a flash
```

### 10.4 Everything else

- Lines, seams, cracks: width = `max(width, px)`, strength × `width / px`.
- Bumps and grain fade out as they fall under a pixel.
- Objects smaller than a fraction of a pixel are not drawn at all **[proven]**; fade them before that.
- Detail levels: cross-fade; do not switch. Choose them once for both eyes.
- Noise, dithering and grain: anchored to the object or the world, never to the screen or the frame number **[advice]**. Different noise in each eye is
  seen as glitter.
- Text and signs: mipmaps, and stop drawing small print before it becomes noise.
- Coplanar surfaces: separate them, or use polygon offset. In a headset they flicker.
- Bloom: blur wide enough to be stable, and limit the input brightness.
- Guard against NaN: one bad pixel becomes a flashing block after bloom.

---

## 11. Reflections

Screen-space reflections are wrong in VR: they differ per eye and vanish at the picture's edge. Use these.

| Surface | Method |
|---|---|
| Flat walls, windows, water, floors | Planar mirror pictures |
| Domes and round things | Cube maps |
| Everything else, and beyond the reach | The sky, plus a coarse map of what stands around |

### 11.1 Planar mirrors [proven]

For a plane with unit normal `n` and offset `d`, the mirror matrix is `F = I - 2 n nᵀ`, translation `-2 d n`.

1. **Choose the planes.** Cast a coarse grid of rays (28 × 16) from between the eyes; count hits per plane; keep the best. Limit the number by measured milliseconds
   (3 to 12 in the source game). Fade pictures in and out over a third of a second.
2. **Draw** the world with `view * F`, the front-face direction reversed, and a clip plane at the wall so that nothing behind it shows. Cull with this view's own frustum plus the
   wall plane. Mark the pass so that glass inside it shows plain sky (no mirror in a mirror).
3. Only draw the part of the picture the wall covers (scissor, cropped frustum).
4. **Look up** in the wall's shader by projecting the wall point with the normal, un-mirrored view-projection the picture was made from.

**Stereo:** one picture, made from between the eyes with a frustum that holds both, serves both eyes. The lookup is by the wall's point, so both eyes get the same
texel and there is no rivalry. The reflection then appears to lie *on* the wall instead of behind it. For building fronts some metres away this was accepted. For a mirror
within arm's reach (a bathroom, a car's mirror) make one picture per eye **[advice]**.

**Rules that came from real faults**

- **Every visible planar mirror is redrawn every frame.** Taking turns makes them lag behind the head and judder. If time is short, show fewer, not older.
  (Domes may refresh a side or two per frame: their picture does not depend on where the head is.)
- Precision: use the relative form of section 5 with the anchor mirrored, `anchor' = F * eye`, `head' = 0`.
- A building stepped in terraces has many parallel planes a few metres apart. Merge planes of one building within about 3 m into one picture. For a part lying `before` metres off the
  picture's plane, follow the reflected ray some way out (80 m) and look up where it arrives. Otherwise each terrace flickers between different pictures.
- Neighbouring buildings can share a plane. Record whose wall it is.
- Do not take the collision box of a round or leaning building for a flat mirror.
- Where the picture was not drawn, write alpha 0 and let the shader fall back to its plain sheen.
- Strength follows Fresnel: about 8 % face-on for double glazing, rising steeply at a glancing angle, with an upper limit.

### 11.2 Cube maps for domes [proven]

A cube at the dome's middle, six sides, one or two sides refreshed per frame. Look it up from where the reflected ray *arrives* (the ground, or 250 m out),
not by its bare direction. Otherwise near things appear infinitely far.

### 11.3 Reduced size

Only here is reduced resolution allowed: near walls at half size, far ones at a quarter, brought up with FSR 1 (EASU, then RCAS) **[proven]**. A pane is a poor mirror
anyway. Leave two extra pixels around the drawn part, since the upscaler looks that far.

---

## 12. Panels, menus and pointers, for controllers and mouse

The aim: every panel works with either controller, with the mouse and with the keyboard, from one piece of code.

### 12.1 One coordinate system for all panels [proven]

Give each panel its own flat units: height 1, width = aspect, origin in the middle, y up. Menus know only `pointer(x, y)`, `click(x, y)`, `release(x, y)`, `wheel(n)`, `rightClick(x, y)`
and keys. They never see pixels, a mouse or a ray.

| Device | How it becomes (x, y) |
|---|---|
| Mouse, panel drawn flat | Window position: `x = (mx / w - 0.5) * w / h`, `y = 0.5 - my / h` |
| Mouse, object in the 3D scene | Ray through the camera, met with the plane |
| Controller | Aim ray, met with the plane |
| Keyboard, sticks | Move the selection |

```cpp
bool rayOnPanel(const Mat4& place, Vec3 from, Vec3 dir, float halfW, float halfH, float& x, float& y) {
    Vec3 px = place.xAxis(), py = place.yAxis(), n = normalize(cross(px, py)), p0 = place.origin();   // axes carry the scale
    float denom = dot(dir, n);
    if (fabs(denom) < 1e-5f) return false;
    float t = dot(p0 - from, n) / denom;
    if (t <= 0) return false;
    Vec3 at = from + dir * t;
    x = dot(at - p0, px) / dot(px, px);
    y = dot(at - p0, py) / dot(py, py);
    return fabs(x) <= halfW && fabs(y) <= halfH;
}
```

Use the **aim** pose for pointing and the **grip** pose for holding or drawing the controller. Compute in the vehicle's or room's frame, never in world coordinates.

### 12.2 Where panels go [proven]

| Panel | Place |
|---|---|
| Main menu, loading, notices (no world yet) | Fixed in the room 1.6 m ahead of where the head was when it opened, upright, 1.1 m high |
| In-game menu | On the HUD's plane, about 1.1 m away |
| Terminal, subtitles | 0.9 m ahead of the seat, 16:9, 0.62 m high |
| HUD | Beyond the cockpit's front, enlarged about 1.15× |

- Upright: take only the head's heading, never its pitch or roll.
- Never attach them to the head.
- A headset has about 20 pixels per degree, a monitor two to three times as many. Make letters at least 12 pixels high in the eye picture **[advice]**, and
  keep them within the middle 60°.
- Draw panels onto the near layer (section 7).

### 12.3 The pointer [proven]

- From each tracked controller: a thin beam that ends on what it meets, and a **round dot** there. No arrow: an arrow seems to have a wrong tilt.
- Lift the dot about 3 cm towards the eye, so that it clears recessed screens, and draw it last so that nothing hides it.
- Hover: light the control, play a small sound when the target changes, show the name beside the pointer.
- **Trigger with hysteresis**, so a resting finger does not chatter: on panels press above 0.55, release below 0.35; on cockpit controls 0.75 and 0.33.
- Hand: the one that pressed last points; the other takes over if the first misses the panel.

### 12.4 Who owns the pointer [proven]

Mouse and controllers may be in use together. The device that last moved noticeably or pressed owns the pointer. For a controller "noticeably" is 0.012 panel units: a
resting hand trembles by less. Moving the mouse takes it back. While the controller owns it, show the dot, and hide the mouse arrow.

### 12.5 No press goes through [proven]

- While a panel is open the rays end on it. What is behind gets no hover and no press.
- A trigger already held when a panel opens or closes presses nothing until it has been released. Mark it as held at that moment.
- If the trigger also has a use in the game (boost, fire), that use is off while the hand points at a control or panel.
- Sticks move the menu's selection only while a panel is open, and then do not steer.

### 12.6 Buttons

| Control | In menus | In the game (example: flying) |
|---|---|---|
| Either stick | Arrow keys: threshold 0.6, repeat after 0.4 s, then every 0.12 s | Left: throttle and yaw. Right: lift and strafe |
| Trigger | Click; press and hold drags; release drops | Boost or fire, when not pointing |
| A | Enter | |
| B | Escape / back | |
| Grip | Tab; left grip is the right mouse button | Brake or grab |
| X | Delete | |
| Y (left upper) | Opens and closes the menu | Same |
| Both sticks pressed 1 s | Recentre | Recentre |

Dragging: grab on press, follow the aim, allow fine movement with the stick, drop on release.

**OpenXR actions:** define actions by meaning (`aim`, `grip`, `trigger`, `squeeze`, `stick`, `stickclick`, `lower`, `upper`) and suggest bindings **per controller profile in separate
calls**: Oculus Touch, Valve Index, HTC Vive (trackpad and menu button stand in), and `khr/simple_controller` as the last resort. One bad path makes a runtime refuse the whole call, so a failure must only be logged.
A complete list is in `reference/vr.cpp`, `setupInput()`. Turn button states into edges yourself, once per frame.

Text entry needs an on-screen keyboard that the pointer can press. The user cannot see the real one.

---

## 13. Glass and glass damage

This is the cockpit canopy of the source game. **[proven]** The full shader is `reference/cockpit.frag` (the branch `material == CK_GLASS`), the damage logic
`reference/glass-damage.cpp`, the drawing `reference/glass-render.cpp`. Copy from there. This section explains how it fits together, what to adapt, and what matters in VR.

### 13.1 The idea

The glass is an optical shell 10 mm thick (acrylic, index 1.49), not a texture. From each pixel it works out what the glass **sends** to the eye and what it **lets through**. A crack is not a white line: it is a thin air gap
standing inside the glass, which reflects whatever lies along the mirrored ray. That is why it looks right from both eyes and glints as the head moves.

### 13.2 Order of drawing

1. The world, complete.
2. Copy it: the **backdrop**. Cracks and drops show it bent.
3. The solid cabin, in its close depth range.
4. The cabin's cube map (13.3).
5. The glass, last, no depth writes, no face culling, with **two-output blending**:

```glsl
layout(location = 0, index = 0) out vec4 fragColour;     // what the glass sends: reflections, scattered light, cracks
layout(location = 0, index = 1) out vec4 fragTransmit;   // what it lets through, per colour: the tint
```

```cpp
glBlendFuncSeparate(GL_ONE, GL_SRC1_COLOR, onOwnLayer ? GL_ZERO : GL_ONE, GL_SRC1_ALPHA);
```

**When the cockpit is on its own layer (section 7):** clear it to colour 0 and alpha 1, where alpha means "how much of the world shows through". Solid surfaces write alpha 0, the glass multiplies alpha by its mean transmittance, and the final step stores
`1 - alpha` as the layer's opacity. The world picture must then be kept *before* the cabin is drawn; it is both the projection layer and the backdrop. A layer has only one alpha, so the glass's tint becomes grey there. Where the glass bends the view, the layer carries that
bent piece of world itself, opaque.

### 13.3 Reflections in the glass

- **Transmission:** `exp(-absorb * thickness / cosT)` with `absorb = (5.0, 4.2, 6.5)` per metre: a faint grey, stronger at a glancing angle.
- **Reflection:** Schlick with `F0 = 0.04` per face; both faces together `F = 2 f / (1 + f)`.
- **What is reflected:** march the mirrored ray against a small cube map of the cabin (256 per side, half float, mipmaps; colour = light, **alpha = distance** from its centre). If the ray meets the cabin, show that. If it leaves through
  the glass, look in the backdrop if that direction is on screen, otherwise the sky and sun.
- **VR rule:** the cube map's centre is **fixed at the seat**, and it is captured once per frame for both eyes, two sides a frame. When it followed the eyes, taken now from one and now from the other, all reflections in the canopy jumped.
- Dirt and fine scratches show only against a bright light: a forward glow round the sun, and arcs of the scratches that lie square to it.

### 13.4 Damage: the data

One mark is three `vec4` in a texture (up to 2000 marks):

| Texel | xyz | w |
|---|---|---|
| 0 | place on the inside of the glass, **vehicle frame**, metres | size, metres |
| 1 | outward normal there | pane number |
| 2 | kind, seed, healed 0..1 | stage 1..3 |

| Kind | Is | Comes from |
|---|---|---|
| 0 | Scratches | Scrape |
| 1 | Spider: long radial cracks, few rings | Knock, shrapnel |
| 2 | Bullet hole | Gunfire |
| 3 | Shattered patch, three finenesses | Crash |
| 4 | Laser burn | Beam |
| 5 | Paint | Marker foam |

Everything else (number of cracks, directions, kinks, branches) is rolled in the shader from the **seed**. The damage is identical every frame, in each eye and after loading a saved game, and costs 48 bytes.

**Speed:** sort the marks into a 3D grid (cells at least 0.12 m, at most 48 per side, 96 marks per cell) in two more textures. Each pixel then reads only the marks that can reach it. A mark reaches 4 sizes for kinds 1 and 3 and 1.8 for the others. Rebuild the grid only when marks change.
Skip marks of another pane: a crack stops at its frame.

### 13.5 Damage: what makes a mark

1. Find where the blow **really** landed: the point on the hull's own surface, not the centre of a collision sphere.
2. Find the nearest glass, within `min(0.3 + 3 * load, 1.5)` metres. A blow on a frame cracks the glass beside it.
3. `load` = closing speed × hardness of what was hit:

| Load | Result |
|---|---|
| under 0.02 | nothing |
| to 0.06 (about 5 m/s into concrete) | scratches, 0.12 to 0.24 m |
| to 0.25 (about 22 m/s) | spider, 0.16 to 0.34 m |
| above | shattered patch, 0.38 to 0.60 m, plus a spider; stage 2 from 0.75, stage 3 from 2.5 |

4. **A blow near an old mark makes the old one worse** (size × 1.12, at most 0.75 m; the kind and stage only go up) and adds no new one. Without this, sliding along a wall adds a mark every frame and fills the list. Bullet holes always stay separate.
5. List full: remove the oldest of the lightest kind.
6. Repair raises `healed`; cracks close from their tips inwards to the centre. When done, clear the marks.
7. A sound for each new mark. Save the marks with the game.

For another project change only: how the glass is found (ray to your glass mesh, giving point, normal and pane), the thresholds, and the two frames of reference.

### 13.6 Damage: how a crack is drawn

- **Web:** 4 to 13 radial cracks for a spider, 17 to 25 for a shattered patch; straight with one or two kinks, up to two branches; rings are straight spans from one radial crack to the next, some missing. Oblique blows stretch the web up to 2.1×.
- **Crack face** (`crackFace`): the eye's ray is refracted into the glass, meets the standing gap at some depth, and reflects by the gap's width (total reflection beyond the critical angle, interference colours when narrow, partly clear when very narrow). It then shows what the
  mirrored ray sees. The chipped edge is a white core about 0.16 mm wide.
- **Shards** between cracks each shift the backdrop a little and differently. **Crushed centre:** cells of 5 to 28 mm, with seams, haze and white chips.
- **Bullet hole:** mostly *dark* against the light, with a torn hole, a cone of petals and a few long cracks.
- Rain in a crack raises the gap's index to 1.33, so wet cracks fade.

**Putting it over the view** (this order avoids a pale halo round each mark):

```glsl
vec3 behind = texture(uBackdrop, uv + shift).rgb * shade;
vec3 seen   = behind * (1.0 - alpha) + colour * alpha;       // the glass's own reflection
seen        = seen * (1.0 - crackReflect) + crackLight;      // the cracks
seen        = mix(seen, blurredBackdrop, milk);              // crushed glass
float A     = clamp(max(alpha, max(region, crackCover)), 0.0, 1.0);
colour      = max((seen - here * (1.0 - A)) / max(A, 1e-3), vec3(0.0));   // so that blending gives exactly `seen`; here = backdrop at uv
alpha       = A;
```

### 13.7 Glass in VR: the rules

- Compute everything in the **vehicle's frame**, from the pixel's place on the glass and the true position of *this* eye. Never from screen position. Then both eyes agree and the crack has depth.
- `footprint = length(fwidth(P))` is the size of a pixel on the glass. Every line is at least that wide and dimmed in proportion. Hairline cracks sparkle otherwise.
- The backdrop is this eye's own picture. Never use the left eye's for both.
- Small reflectors (crack faces) read the cube map directly instead of marching: a shattered patch has several per pixel, and marching each cost the frame rate.
- Never let the glass become opaque unless broken, and check for NaN: both are seen as black holes in front of the face.
- A shattered pane in front of one eye only is uncomfortable. Keep the view through it recognisable (haze at most about 0.3).

### 13.8 Simpler glass for things in the world

For windows of buildings the source game uses another, cheaper method: a blow is stored as energy at a place; the cracks are rasterised once on the CPU into a 512 × 512 tile (red: lit crack, green: dark edge, blue: white breakage, alpha: hole) and the wall's shader lays the tile over
the pane. See `reference/building-glass.hpp` and `.cpp`. Use this where many panes can break and none is close to the face. The tile needs mipmaps.

Rain on the glass is a separate simulation. The shader's rain part is included, but it can be switched off with `uDropCount = 0`, `uGlassMicro = 0`, `uGlassFilm = 0` and `uSootOn = 0`.

---

## 14. Comfort, recentring, sound, monitor, settings

### Comfort

- **Only the head moves the view.** Switch off camera shake, bob, recoil, zoom, roll effects, forced cutscene cameras and changes of field of view. Shake the cockpit or the picture's border instead.
- The viewer needs something that stays still around them: a cockpit, a frame, a floor grid.
- Vignette by speed: `strength * clamp(speed / limit, 0, 1)`, setting default 55 %, 0 allowed. The source game uses 120 m/s as the limit; choose one for the project's speeds.
- Turning by stick: smooth (about 100°/s, dead zone 0.18) or in steps of 30 to 45°. Offer both **[advice]**.
- Walking projects: teleport as well as smooth movement; fade to black when the head enters a wall **[advice]**.
- Cutscenes: draw them on a large panel in the room, or place the viewer at a fixed point.
- No flashing full-view effects. The eyes cannot look away.

### Recentring [proven]

Keep your own seat frame over the runtime's space: an origin (the point between the eyes) and a heading (level, from the head's forward vector). Pass **everything** through it: eyes, both hands, and the reverse for layer poses.

- Take it at start, but keep taking it anew until the session is `FOCUSED`: the headset is usually still on the table when the program starts.
- Take it again when the runtime reports `REFERENCE_SPACE_CHANGE_PENDING`, and on the user's wish: both sticks held for 1 s, and a key.
- If the user looks straight up or down, use the head's up vector for the heading.
- After recentring in a frame, locate the controllers again, or they are a frame wrong.
- Hang menus afresh.
- Standing programs: change heading and horizontal position only, and keep the true floor height **[advice]**.

### Sound [proven]

The headset is often not the system's default output. When VR starts, look for an output device named like a headset (Oculus, Rift, Quest, Virtual Desktop, Index, Vive, Pico, Mixed Reality, Varjo, Pimax, Bigscreen, PSVR) and use it; otherwise the default. Give it a setting. Pan sounds by the **head's** direction.

### Monitor [proven]

Draw nothing to the window while the headset is worn: clear it once and leave it. Every mirror copy costs headset time. Offer a mirror as a setting, off by default, that copies the left eye's finished picture. Keep pumping window events, or the system marks the program as hung.
Branch on "session running", not on "should render", so that pauses do not fall back to drawing the desktop view.

### Settings to offer

VR on/off · picture size 50 to 150 % (100) · comfort vignette (55 %) · turning mode and speed · headset sound · monitor mirror (off) · panel distance or size · dominant hand · recentre.

---

## 15. Frame rate

Hold the headset's own rate if you can. If not, sections 4 and 7 are what makes a lower rate bearable: the source game aims for at least 40 frames a second in a 72 Hz headset, and its user judged it good only **after** the timing and the layers were right.

**Measure first**, per pass, on GPU *and* CPU. Beware: a GPU timer around a pass also counts the time the GPU waits for the CPU. One 57 ms "GPU" stall in the source game was the CPU gathering objects.

What helped, best first **[proven]**:

1. One pass for both eyes (section 9).
2. Keep static geometry on the GPU; draw with indirect commands; cull whole chunks.
3. Front to back, and a lean shader variant for far objects, chosen once per object.
4. Step the world on a worker while the frame is drawn.
5. Leave out objects smaller than a fraction of a pixel.
6. Limit reflections by measured milliseconds.
7. Close things in their own small list for the second depth range.

**Sudden drops** are worse than a low rate. In the source game, chunks not yet on the GPU were gathered by the CPU every frame; that made frames slow, which delayed the uploads, which kept it slow. Cures: upload from the first moment something fades in; give uploads a time budget per frame (3 to 12 chunks); reuse lists
between frames; log any gathering over a few milliseconds with its cause.

**Not allowed as cures:** less resolution in the main view, less detail when slow, reflections every second frame.

If all this is not enough, tell the user what is too expensive and let them choose what to drop.

---

## 16. Diagnostics

Build these early. They pay for themselves.

- **Fake headset** (environment variable). Two eyes, 2080 × 2096, tangents: outer 1.38, inner 1.09, up 1.19, down 1.25, 64 mm apart, time advancing 13 888 889 ns per frame, optional fixed or turning head. It runs the real VR code without a headset: for crashes, screenshots of both eyes, layer placement and cost.
- **Both eyes side by side** in the window (development only).
- **Layer check:** after placing a quad, transform its pose back and log the difference from the intended place. It must be under a millimetre.
- **Log every 5 s:** frame rate, GPU ms, time in `xrWaitFrame`, `xrLocateViews`, image wait, `xrEndFrame`; eye size; which fallbacks are active.
- **Trace:** one line per frame with display time, `dt`, the vehicle's position and head pose. Jerking shows as uneven steps.
- **Recorder:** the last 72 frames of both eyes kept small on the GPU, written out on a key. When the user sees a fault, they press the key. **If the recording is clean, the fault is made by the compositor**: go to section 7.
- **Switches** to turn each part off: layers into the eye picture, one-pass drawing, near redraw, reflections. They find a cause faster than reading.

---

## 17. Symptom → cause table

| The user says | Look at |
|---|---|
| Everything moves forward, back, forward | 4.1, 4.2 |
| Trembles even when I hold still | 4.3 (stale pose), 5 |
| Only near things tremble; worse far from the start | 5 |
| HUD or cockpit jumps when I turn my head | 7; then spacewarp off |
| Near edges tear or wobble like jelly | 7: spacewarp or motion smoothing |
| The recording is fine but I see it in the headset | 7, 4.3 |
| Walls are cut open near me; I see through the floor | 6 |
| Close walls missing in one mode only | 6: the redraw used the copied two-eye layer |
| Distant surfaces flicker against each other | 6 (near plane too small), 10.4 |
| Lights sparkle, windows crawl | 10; then 8 (scaler or detail governor) |
| Blurry or blocky | 8 |
| The world vanishes at the edges when I turn | 5.4 |
| Double vision, eye strain | Eyes swapped; symmetric projection; different decisions per eye; UI at a wrong depth |
| World looks too small or too large | Units are not metres; eye distance scaled |
| Reflections lag behind | 11: not drawn every frame |
| Reflection broken on stepped buildings | 11: merge the planes |
| Canopy reflections jump | 13.3: probe not fixed |
| I press a menu line and something behind reacts | 12.5 |
| The pointer flickers between mouse and controller | 12.4 |
| View starts turned or too low | 14: recentred before `FOCUSED` |
| Too dark or washed out | 3: sRGB |
| Sound comes from the speakers | 14 |
| Fine, then suddenly single-digit frame rates | 15: sudden drops |
| Slower with the monitor on | 14: mirror, vsync |

---

## 18. Do not

- Do not lower the main view's resolution, or upscale it, for any reason.
- Do not smooth, predict or clamp the head pose yourself.
- Do not mix clocks.
- Do not attach anything to the head.
- Do not use temporal effects.
- Do not fix jerking by "testing values". It has one of the causes in section 4 or 7.
- Do not change the user's headset software or system settings. Tell them what to change and why.
- Do not trust a simulated headset for motion.
- Do not claim it works in the headset before the user says so.

---

## 19. Acceptance checklist and what to ask the user to try

**You check**

- [ ] Flat output is the same as before (compare pictures).
- [ ] No headset, headset asleep, headset unplugged while running: the program carries on.
- [ ] Exit is clean: images released, session ended, swapchains and spaces destroyed before the graphics context.
- [ ] Eye size in the log equals the recommendation × the user's setting.
- [ ] Every vertex shader uses the common placing function (search for the old matrix).
- [ ] `dt` in VR comes from display times; the viewer's vehicle uses the interval ending at this frame.
- [ ] The submitted pose is the rendered pose.
- [ ] vsync off, no window swap in VR.
- [ ] TAA, motion blur, shake, dynamic resolution and detail governor are off in VR.
- [ ] One-pass and two-pass pictures match; the fallback works.
- [ ] Layers work, and so does the fallback without them.
- [ ] Every menu can be reached and left with controllers alone, and with the mouse alone.
- [ ] No shader errors, no graphics API errors in the log.

**Ask the user**, with frame synthesis (spacewarp, motion smoothing) switched off:

1. Hold still and look at something at arm's length. It must be as steady as the real room.
2. Put your head close to a wall or floor. No holes, no trembling.
3. Turn your head quickly left and right. Cockpit and HUD stay in place.
4. Travel fast past near objects. No steps back.
5. Look at the most detailed distant view, moving the head slightly. No sparkling, no crawling patterns.
6. Look into a reflecting wall while moving.
7. Open every menu with each controller, then with the mouse. Close it with the trigger over a cockpit control: nothing there may react.
8. Break the glass. Look at a crack with each eye alone and with both.
9. Recentre. Take the headset off and put it on again.
10. Play for ten minutes. How do you feel?

Then report: what was built, what was ruled out, what you could not verify.

---

## 20. Other APIs and engines

**[advice]** Not tried in the source game. Check names against the current documentation of the project's version.

| | One pass for both eyes | Notes |
|---|---|---|
| **Vulkan** | `VK_KHR_multiview` (core 1.1), view mask `0b11`, `gl_ViewIndex` | `XR_KHR_vulkan_enable2`: the runtime takes part in creating instance and device. Flip y in the projection |
| **Direct3D 11** | Double the instances, eye = `SV_InstanceID % 2`, write `SV_RenderTargetArrayIndex` from the vertex shader (check `VPAndRTArrayIndexFromAnyShaderFeedingRasterizer`) | `XR_KHR_D3D11_enable`; create the device on the adapter the runtime names; depth 0..1 |
| **Direct3D 12** | View instancing, or as above | `XR_KHR_D3D12_enable`; images arrive in render-target state |
| **OpenGL without multiview** | Double instances with `gl_Layer` from the vertex shader (`GL_ARB_shader_viewport_layer_array`), or two passes | |
| **Unity** | Single Pass Instanced. Custom shaders need the stereo macros | OpenXR plug-in. Render scale 1, dynamic resolution off, MSAA instead of TAA, mirror view off, composition layers for UI. World origin shifting for large maps |
| **Unreal** | Instanced Stereo | Stereo Layer component for UI. `r.ScreenPercentage` / `vr.PixelDensity` fixed, forward shading with MSAA, motion blur off, spectator screen disabled |
| **Godot** | Multiview is built in | Use the OpenXR composition layer nodes for UI |
| **Web (three.js, WebXR)** | `OCULUS_multiview` / `OVR_multiview2` where offered | Take time from the `XRFrame` callback, not `performance.now()`. Set the framebuffer scale factor to 1 or the native scale. Quad layers through the Layers API, where supported |
| **2D or window programs** | Not needed | Put the program's picture on a quad or cylinder layer in the room and point at it as in section 12. This needs almost none of the rest |

In an engine the sections still to be done by hand are usually: 5 for large worlds, 7 for UI and cockpit, 8 (switching things off), 10, 11, 12.4 and 12.5, 13.

---

## 21. Reference files

In `reference/`. Taken unchanged from the source game, so they use its names and helper types. Read them for exact behaviour.

| File | Look for |
|---|---|
| `vr.hpp`, `vr.cpp` | The whole OpenXR layer: finding the runtime, session, `beginFrame`, `endFrame`, `sheet`/`sheetAt` (quad layers), recentring, controller bindings, fake headset |
| `common.glsl` | The top 45 lines: multiview switches and `mcClip` |
| `cockpit.frag` | The glass: `gapReflectance`, `traceCabin`, `worldAlong`, `crackFace`, `webSegment`, and in `main()` the branch `CK_GLASS` |
| `glass-damage.cpp` | Finding the glass, making and merging marks, damage thresholds, repair |
| `glass-render.cpp` | Uploading marks and their grid, the cabin cube map, the cockpit and glass drawing order |
| `vr-frame.cpp` | Eye set-up, both-eyes pass, layer placement; the menu room; combined culling view |
| `vr-pointers.cpp` | Panel rays, triggers, pointer ownership, cockpit pointing with controllers and mouse |
| `stereo-pass.cpp` | The two-eye target, uniforms and layer copy |
| `sprite.vert` | Lamps with a minimum pixel size |
| `reflections.cpp` | Choosing the walls by rays, merging terraces, drawing mirrors and cubes, the time budget, upscaling |
| `surface-extracts.glsl` | Windows by coverage, far window lights, looking up mirrors and domes, steady highlights |
| `building-glass.hpp`, `building-glass.cpp` | The cheaper damage for windows of buildings |
