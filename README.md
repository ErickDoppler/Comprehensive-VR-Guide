# Comprehensive VR Guide

Instructions for adding proper VR to any project, or repairing VR it already has. Written for a Claude coding session, and readable by people too.

It comes from a finished game (C++, OpenGL, OpenXR, Quest 2) in which these problems occurred and were fixed:

- jerking and trembling
- close objects breaking up or being cut open
- cockpit, HUD and panels jumping when the head turns
- shimmering lights
- blurred picture: full resolution at all times
- reflections
- menus and panels for both controllers, mouse and keyboard
- drawing both eyes in one pass
- glass and glass damage

## How to use it

1. Copy this folder into your project, for example to `docs/VR-GUIDE/`.
2. Tell Claude there:

   > Read docs/VR-GUIDE/VR-GUIDE.md and make this project work in VR.

   or, if it already has VR: *"…and fix its VR."*

| | |
|---|---|
| [VR-GUIDE.md](VR-GUIDE.md) | The guide |
| [reference/](reference/) | Working source from the game, to read and copy from. It does not compile by itself |

The guide marks what is **[proven]** in that game and what is only **[advice]**. The notes on Unity, Unreal, Godot, Vulkan, Direct3D and the web are advice.

## Use it as you like

- Use, copy, change, share and sell it, in any project, free or commercial.
- **You do not have to name me**, link here, or keep any notice.
- You do not have to publish your changes or ask permission.
- It comes with no warranty.

I keep my own rights to these sources: I can change them, use them anywhere, and release later versions as I choose. That never takes away what you may do with a copy you already have.

The legal text is the [MIT No Attribution licence](LICENSE).

## Changes to this repository

Only the owner changes this repository. You are welcome to open a pull request; the owner decides whether it goes in. Your own copy or fork is yours to change freely.
