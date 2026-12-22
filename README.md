# Comprehensive VR Guide

**A set of instructions for AI coding assistants that prevents VR problems at the early stage of a project, before they are built in.**

Most VR problems come from decisions made at the very beginning: which clock drives the movement, how the camera position is calculated, how the cockpit and menus reach the headset. They stay invisible on a monitor, appear only in the headset, and are slow to find and expensive to fix later.

Give this guide to your AI assistant *before* it writes the VR code. It will know the causes and the right solutions from the first step. If your project already has VR and something is wrong, the same guide helps the assistant find and repair it.

It was written for Claude, but it is plain text and source code, so any AI coding assistant, or a person, can follow it.

## What it prevents

| Problem in the headset | What the instructions set up |
|---|---|
| The world jerks: forward, back, forward | Movement timed by the headset's own clock |
| Close objects tremble or break up | Camera calculations that stay exact near the eye |
| Walls and floors are cut open close to you | Correct drawing at arm's length |
| Cockpit, HUD and panels jump when you turn your head | Separate headset layers for everything near you |
| Distant lights and windows shimmer | Drawing rules for details smaller than a pixel |
| Blurred picture | Full resolution at all times |
| Reflections lag, break or differ between the eyes | Reflections made for two eyes |
| Menus cannot be used in the headset | Panels that work with both controllers, mouse and keyboard |
| Low frame rate | The whole scene drawn once for both eyes, and more |

It also covers realistic glass and glass damage, comfort, recentring, sound, settings and testing.

## How to use it

1. Copy this folder into your project, for example to `docs/VR-GUIDE/`.
2. Tell your AI assistant:

   **New project, or VR not started yet**
   > Read docs/VR-GUIDE/VR-GUIDE.md and make this project work in VR.

   **VR exists but has problems**
   > Read docs/VR-GUIDE/VR-GUIDE.md, find which of these problems this project has, and fix them.

3. Try the result in your headset. The guide ends with a list of things to check: an AI cannot see through the headset, so the last word is yours.

## What is inside

| | |
|---|---|
| [VR-GUIDE.md](VR-GUIDE.md) | The instructions: order of work, rules, causes, solutions, code, a symptom table and a final checklist |
| [reference/](reference/) | Working source from a real game, for the assistant to read and copy from. It does not compile by itself |

## Where it comes from

Every problem above occurred in a real game (C++, OpenGL, OpenXR, Quest 2) and was fixed there. The guide marks those solutions **[proven]**. Suggestions that were not tried in that game are marked **[advice]**; this includes the notes on Unity, Unreal, Godot, Vulkan, Direct3D and the web.

## Use it as you like

- Use, copy, change, share and sell it, in any project, free or commercial.
- **You do not have to name me**, link here, or keep any notice.
- You do not have to publish your changes or ask permission.
- It comes with no warranty.

I keep my own rights to these sources: I can change them, use them anywhere, and release later versions as I choose. That never takes away what you may do with a copy you already have.

The legal text is the [MIT No Attribution licence](LICENSE).

## Changes to this repository

Only the owner changes this repository. You are welcome to open a pull request; the owner decides whether it goes in. Your own copy or fork is yours to change freely.
