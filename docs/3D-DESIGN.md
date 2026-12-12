# 3D Sector Environments — Design Spec

> **Status:** Initial vertical slice implemented as a development build: clean-room C++ software z-buffered 3D sector engine (`engine/src/sector3d.cpp`), playable sample (`editor/examples/Sector-Keep.eve`), and standalone native **EveNGINE Studio 3D** app (`studio3d/`, built with C++ + SDL3 + Dear ImGui — no WebView).

## Goal

Add rudimentary-to-detailed **3D environments** beyond the existing flat grid raycaster, while keeping **everything else 2D** (actors, NPCs, enemies, items, pickups, projectiles, UI). Authors can build environments ranging from chunky, low-detail retro rooms to intricate, multi-level, high-detail spaces — using **EveNGINE Studio 3D**, a standalone native Doom-style 2D Sector Editor separate from the 2D tile editor.

## Core Design Principles

1. **Clean-room MIT implementation:** Do not copy GPLv2 Doom source code. Write the renderer and sector geometry pipeline from scratch in C++ so EveNGINE and exported games remain MIT-licensed.
2. **Software rendering into `Canvas`:** Render into EveNGINE's existing low-resolution RGBA framebuffer (`Canvas`) rather than introducing OpenGL/Metal/WebGL backends. This preserves identical output across macOS, Linux, Web (Emscripten), and headless tests, with zero new platform dependencies.
3. **2D actors and objects:** Characters, enemies, props, items, and projectiles remain 2D billboard sprites, depth-tested against the same z-buffer as the 3D world so they clip naturally behind walls, stairs, ledges, and bridges.
4. **Separate editor, zero breakage:** The 2D Sector Editor is its own workspace/map type in Studio. Existing top-down, sidescroller, and raycast tile maps remain untouched and fully compatible.
5. **Interoperable with existing game systems:** 3D sector maps connect to 2D maps via normal exits and reuse EveNGINE's dialogue, quests, inventory, events, story flags, audio, and save system.

## Rendering Architecture

### Software Z-Buffered 3D Triangle Rasterizer

Instead of a 1993-style fixed-point BSP raycaster (which restricts vertical look, moving geometry, and room-over-room), the engine will use a **clean-room software 3D triangle rasterizer with a per-pixel z-buffer**:

- **Geometry:** Sector polygons are triangulated into 3D floor, ceiling, and wall (upper/middle/lower) meshes when a map loads.
- **Detail range:**
  - *Low-detail:* Simple orthogonal/angled rooms with 16×16 built-in pixel textures and flat or distance-fogged shading.
  - *High-detail:* Arbitrary angled walls, curved halls, stairs, sloped floors and ceilings, trim/arches, per-sector light levels, skyboxes, multi-level walkways/bridges (3D floors), and higher-resolution imported wall/floor textures.
- **2D Billboards:** Sprites draw into the same frame using the z-buffer for per-pixel occlusion, with optional multi-angle sprite sheets (front/back/side) later.
- **Lighting & atmosphere:** Per-sector light levels, distance fog/darkening, and integration with the day/night tint and weather systems.

### Free Camera Support

Because the renderer projects true 3D triangles from an arbitrary camera transform (position + yaw + pitch), it is not locked to the player's eyes. Maps and cutscenes can choose from:

- **First-person:** Camera at player eye height, looking in the player's facing direction (classic Doom / dungeon crawler).
- **Third-person follow / orbit:** Camera positioned behind/above the player at a tilted angle, showing the 2D player sprite moving through the 3D environment (e.g., *Paper Mario* / HD-2D style).
- **Fixed angles:** Camera parked at a set 3D point/orientation in a room or zone, optionally tracking the player.
- **3D cutscene cameras:** Smooth position and look-at pans, zooms, and flythroughs during cutscenes.

## Studio: Dedicated 2D Sector Editor

A standalone editor workspace in Studio, separate from the tile map editor:

- **Top-down 2D vector canvas:**
  - Place and drag **vertices**, connect **walls (linedefs)**, and form closed **sectors**.
  - Configurable grid snapping, wall splitting, sector merging, and copy/paste.
- **Sector & wall inspector:**
  - Per-sector floor height, ceiling height, optional floor/ceiling slope, floor/ceiling textures, light level, sky flag, and tags/triggers.
  - Per-wall upper, middle, and lower textures, UV offset/scale, and solid/passable/portal flags.
- **2D entity placement:**
  - Place existing Studio objects (NPCs, enemies, chests, doors, signs, pickups, exits, spawn points) on the 2D sector plane, automatically snapped to the containing sector's floor height (with optional Z offset).
- **Live 3D preview:**
  - Interactive fly-around / first-person preview pane inside Studio so authors can inspect heights, textures, and lighting without launching playtest.

## Open Questions for Future Implementation

- **Project format:** How sector maps are stored alongside tile maps inside `.eve` JSON (e.g. a `"kind": "sector3d"` map entry with `vertices`, `walls`, `sectors`).
- **Physics & collision:** Cylinder-vs-wall sliding collision, step-up height for stairs, gravity/jumping, and sloped-floor movement.
- **3D floors / bridges:** Whether to include stacked 3D floor slabs in v1 of the sector editor or add them in a follow-up pass.
- **Combat & interaction:** How melee/ranged attacks and object interaction targeting behave across first-person vs. third-person camera modes.
- **Performance budget:** Target software rasterizer resolution and triangle budget for smooth 60 fps across macOS, Linux, and Emscripten/Web.
