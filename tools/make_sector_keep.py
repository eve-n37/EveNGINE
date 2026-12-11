#!/usr/bin/env python3
"""Generates editor/examples/Sector-Keep.eve: a playable 3D sector sample project."""

import json
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def rect_room_sector3d(
    w=160,
    h=160,
    floor=0,
    ceiling=56,
    floor_tile=0,
    ceil_tile=-1,
    wall_tile=1,
    camera=None,
    sky=False,
):
    return {
        "vertices": [[0, 0], [w, 0], [w, h], [0, h]],
        "sectors": [
            {
                "id": "room",
                "floor": floor,
                "ceiling": ceiling,
                "floorTile": floor_tile,
                "ceilingTile": ceil_tile,
                "floorColor": "#4c463e",
                "ceilingColor": "#282c38",
                "light": 0.92,
                "sky": sky,
            }
        ],
        "walls": [
            {"a": 0, "b": 1, "front": 0, "back": -1, "midTile": wall_tile},
            {"a": 1, "b": 2, "front": 0, "back": -1, "midTile": wall_tile},
            {"a": 2, "b": 3, "front": 0, "back": -1, "midTile": wall_tile},
            {"a": 3, "b": 0, "front": 0, "back": -1, "midTile": wall_tile},
        ],
        "camera": camera or {"mode": "first_person", "mouseLook": True},
        "skyColor": "#22304a",
        "fogColor": "#121620",
        "fogDistance": 320,
        "gravity": 600,
        "stepHeight": 12,
    }


def make_keep_hall(floor_tile, step_tile, wall_tile):
    # Three connected sectors going east (+X):
    #   Sector 0 (Hall):      x in [0, 112],   y in [0, 128], floor=0,  ceiling=64
    #   Sector 1 (Step):      x in [112, 144], y in [32, 96], floor=8,  ceiling=64
    #   Sector 2 (Courtyard): chamfered octagon-like room x in [144, 240], floor=16, ceiling=80, sky=True
    verts = [
        [0, 0],  # 0
        [112, 0],  # 1
        [112, 32],  # 2
        [112, 96],  # 3
        [112, 128],  # 4
        [0, 128],  # 5
        [144, 32],  # 6
        [144, 96],  # 7
        [168, 8],  # 8
        [216, 8],  # 9
        [240, 32],  # 10
        [240, 96],  # 11
        [216, 120],  # 12
        [168, 120],  # 13
    ]
    sectors = [
        {
            "id": "hall",
            "floor": 0,
            "ceiling": 64,
            "floorTile": floor_tile,
            "ceilingTile": -1,
            "floorColor": "#4d463f",
            "ceilingColor": "#262b36",
            "light": 0.85,
            "sky": False,
        },
        {
            "id": "step",
            "floor": 8,
            "ceiling": 64,
            "floorTile": step_tile,
            "ceilingTile": -1,
            "floorColor": "#5c554d",
            "ceilingColor": "#2a303c",
            "light": 0.92,
            "sky": False,
        },
        {
            "id": "courtyard",
            "floor": 16,
            "ceiling": 80,
            "floorTile": floor_tile,
            "ceilingTile": -1,
            "floorColor": "#53604a",
            "ceilingColor": "#22304a",
            "light": 1.0,
            "sky": True,
        },
    ]
    walls = [
        # Hall outer walls (clockwise around sector 0)
        {"a": 0, "b": 1, "front": 0, "back": -1, "midTile": wall_tile},
        {"a": 1, "b": 2, "front": 0, "back": -1, "midTile": wall_tile},
        # Portal hall -> step
        {
            "a": 2,
            "b": 3,
            "front": 0,
            "back": 1,
            "midTile": wall_tile,
            "lowerTile": step_tile,
            "upperTile": wall_tile,
        },
        {"a": 3, "b": 4, "front": 0, "back": -1, "midTile": wall_tile},
        {"a": 4, "b": 5, "front": 0, "back": -1, "midTile": wall_tile},
        {"a": 5, "b": 0, "front": 0, "back": -1, "midTile": wall_tile},
        # Step outer walls
        {"a": 2, "b": 6, "front": 1, "back": -1, "midTile": wall_tile},
        # Portal step -> courtyard
        {
            "a": 6,
            "b": 7,
            "front": 1,
            "back": 2,
            "midTile": wall_tile,
            "lowerTile": step_tile,
            "upperTile": wall_tile,
        },
        {"a": 7, "b": 3, "front": 1, "back": -1, "midTile": wall_tile},
        # Courtyard angled walls
        {"a": 6, "b": 8, "front": 2, "back": -1, "midTile": wall_tile},
        {"a": 8, "b": 9, "front": 2, "back": -1, "midTile": wall_tile},
        {"a": 9, "b": 10, "front": 2, "back": -1, "midTile": wall_tile},
        {"a": 10, "b": 11, "front": 2, "back": -1, "midTile": wall_tile},
        {"a": 11, "b": 12, "front": 2, "back": -1, "midTile": wall_tile},
        {"a": 12, "b": 13, "front": 2, "back": -1, "midTile": wall_tile},
        {"a": 13, "b": 7, "front": 2, "back": -1, "midTile": wall_tile},
    ]
    return {
        "vertices": verts,
        "sectors": sectors,
        "walls": walls,
        "camera": {"mode": "first_person", "mouseLook": True},
        "skyColor": "#284068",
        "fogColor": "#141a24",
        "fogDistance": 320,
        "gravity": 600,
        "stepHeight": 12,
    }


def main():
    base = json.loads((ROOT / "editor/examples/Mosslight.eve").read_text())
    base["id"] = "sector-keep"
    base["title"] = "Sector Keep"
    base["start"] = "hall"
    tile_count = len(base["tiles"])
    floor_tile = min(1, tile_count - 1)
    wall_tile = min(2, tile_count - 1)
    step_tile = min(2, tile_count - 1)
    sprite_ids = [s["id"] for s in base["sprites"]]
    npc_sprite = sprite_ids[0]
    sign_sprite = sprite_ids[min(1, len(sprite_ids) - 1)]

    w, h = 16, 10
    zeros = [0] * (w * h)
    neg = [-1] * (w * h)

    hall = {
        "id": "hall",
        "title": "Keep Hall (First Person)",
        "width": w,
        "height": h,
        "base": zeros,
        "detail": neg,
        "water": zeros,
        "collision": zeros,
        "spawn": {"x": 48, "y": 64},
        "style": "sector3d",
        "sector3d": make_keep_hall(floor_tile, step_tile, wall_tile),
        "objects": [
            {
                "id": "guide",
                "kind": "npc",
                "sprite": npc_sprite,
                "x": 80,
                "y": 56,
                "text": "",
                "speaker": "Watchman",
                "pages": [
                    "Welcome to Sector Keep. Walk east up the stone step into the courtyard."
                ],
            },
            {
                "id": "plaque",
                "kind": "sign",
                "sprite": sign_sprite,
                "x": 184,
                "y": 56,
                "text": "The east archway leads to the Third-Person Gallery.",
            },
        ],
        "portals": [
            {
                "id": "to-gallery",
                "x": 216,
                "y": 48,
                "w": 20,
                "h": 32,
                "target": "gallery",
                "arrival": {"x": 48, "y": 80},
            }
        ],
    }

    gallery = {
        "id": "gallery",
        "title": "Gallery (Third Person)",
        "width": 12,
        "height": 12,
        "base": [0] * 144,
        "detail": [-1] * 144,
        "water": [0] * 144,
        "collision": [0] * 144,
        "spawn": {"x": 48, "y": 80},
        "style": "sector3d",
        "sector3d": rect_room_sector3d(
            w=160,
            h=160,
            floor=0,
            ceiling=64,
            floor_tile=floor_tile,
            wall_tile=wall_tile,
            camera={
                "mode": "third_person",
                "distance": 46,
                "height": 34,
                "pitch": -20,
                "mouseLook": False,
            },
        ),
        "objects": [
            {
                "id": "pillar-sign",
                "kind": "sign",
                "sprite": sign_sprite,
                "x": 96,
                "y": 72,
                "text": "Third-person follow camera over a 3D sector room.",
            }
        ],
        "portals": [
            {
                "id": "to-overlook",
                "x": 132,
                "y": 64,
                "w": 20,
                "h": 32,
                "target": "overlook",
                "arrival": {"x": 80, "y": 80},
            }
        ],
    }

    overlook = {
        "id": "overlook",
        "title": "Overlook (Fixed Camera)",
        "width": 12,
        "height": 12,
        "base": [0] * 144,
        "detail": [-1] * 144,
        "water": [0] * 144,
        "collision": [0] * 144,
        "spawn": {"x": 80, "y": 80},
        "style": "sector3d",
        "sector3d": rect_room_sector3d(
            w=160,
            h=160,
            floor=0,
            ceiling=72,
            floor_tile=floor_tile,
            wall_tile=wall_tile,
            sky=True,
            camera={
                "mode": "fixed",
                "position": [20, 20, 48],
                "yaw": 45,
                "pitch": -20,
                "trackPlayer": True,
                "mouseLook": False,
            },
        ),
        "objects": [],
        "portals": [
            {
                "id": "to-hall",
                "x": 16,
                "y": 64,
                "w": 20,
                "h": 32,
                "target": "hall",
                "arrival": {"x": 48, "y": 64},
            }
        ],
    }

    base["scenes"] = [hall, gallery, overlook]
    out = ROOT / "editor/examples/Sector-Keep.eve"
    out.write_text(json.dumps(base, indent=2) + "\n")
    print(f"Wrote {out}")


if __name__ == "__main__":
    main()
