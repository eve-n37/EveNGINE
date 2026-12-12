# Verifies EveNGINE Studio 3D renders all 5 UI zones cleanly at both 1x and 2x HiDPI scales.
# Usage: studio3d_ui_test.py <studio3d-bin> <Sector-Keep.eve> <output-dir>
import subprocess
import sys
from pathlib import Path

studio3d_bin, sample_project, out_dir = (
    Path(sys.argv[1]),
    Path(sys.argv[2]),
    Path(sys.argv[3]),
)
out_dir.mkdir(parents=True, exist_ok=True)
checks = 0


def ok(name, cond):
    global checks
    assert cond, name
    checks += 1
    print("OK", name)


def read_ppm(path):
    data = path.read_bytes()
    assert data.startswith(b"P6"), f"Expected P6 PPM header in {path}"
    idx = 2
    tokens = []
    while len(tokens) < 3:
        while idx < len(data) and data[idx] in b" \t\r\n":
            idx += 1
        if idx < len(data) and data[idx : idx + 1] == b"#":
            while idx < len(data) and data[idx] not in b"\r\n":
                idx += 1
            continue
        start = idx
        while idx < len(data) and data[idx] not in b" \t\r\n":
            idx += 1
        tokens.append(int(data[start:idx]))
    w, h, maxval = tokens
    assert maxval == 255
    idx += 1  # single whitespace separator before binary RGB rows
    rgb = data[idx:]
    assert (
        len(rgb) == w * h * 3
    ), f"Pixel payload mismatch in {path}: {len(rgb)} != {w * h * 3}"
    return w, h, rgb


def region_stats(rgb, w, h, x0, y0, x1, y1, scale):
    px0 = max(0, int(x0 * scale))
    py0 = max(0, int(y0 * scale))
    px1 = min(w, int(x1 * scale))
    py1 = min(h, int(y1 * scale))
    colors = set()
    accent_green = 0
    bright_text = 0
    dark_ink = 0
    mid_text = 0
    colorful = 0
    step = (
        scale  # sample every logical pixel (stride scale) for speed & consistent counts
    )
    for y in range(py0, py1, step):
        row = y * w * 3
        for x in range(px0, px1, step):
            o = row + x * 3
            r, g, b = rgb[o], rgb[o + 1], rgb[o + 2]
            colors.add((r, g, b))
            if 160 <= r <= 210 and 190 <= g <= 240 and 145 <= b <= 195:
                accent_green += 1
            if r > 175 and g > 185 and b > 175:
                bright_text += 1
            if r > 105 and g > 120 and b > 125:
                mid_text += 1
            if r < 55 and g < 75 and b < 65:
                dark_ink += 1
            if max(r, g, b) - min(r, g, b) > 35:
                colorful += 1
    return {
        "colors": len(colors),
        "accent_green": accent_green,
        "bright_text": bright_text,
        "mid_text": mid_text,
        "dark_ink": dark_ink,
        "colorful": colorful,
    }


def verify_capture(scale, ppm_path):
    cmd = [str(studio3d_bin), "--smoke", "--capture-ui", str(ppm_path)]
    if scale != 1:
        cmd.extend(["--test-scale", str(scale)])
    cmd.append(str(sample_project))
    res = subprocess.run(cmd, capture_output=True, text=True, timeout=60)
    if res.returncode != 0:
        print(res.stdout, res.stderr, file=sys.stderr)
    ok(f"{scale}x capture exits cleanly", res.returncode == 0)

    w, h, rgb = read_ppm(ppm_path)
    ok(
        f"{scale}x dimensions are {1360 * scale}x{860 * scale}",
        (w, h) == (1360 * scale, 860 * scale),
    )

    # 1. Header left brand badge + project title.
    brand = region_stats(rgb, w, h, 14, 14, 50, 50, scale)
    ok(
        f"{scale}x header has sage brand badge",
        brand["accent_green"] > 100 and brand["dark_ink"] > 10,
    )
    title = region_stats(rgb, w, h, 204, 10, 368, 56, scale)
    ok(f"{scale}x header renders project title", title["bright_text"] > 20)

    # 2. Top-right Header Playtest primary button.
    play_btn = region_stats(rgb, w, h, 1180, 12, 1352, 52, scale)
    ok(
        f"{scale}x header Playtest button rendered cleanly",
        play_btn["accent_green"] > 200 and play_btn["dark_ink"] > 20,
    )

    # 3. Navigation bar tabs & right-side meta string.
    nav_tab = region_stats(rgb, w, h, 14, 66, 160, 108, scale)
    ok(f"{scale}x nav active tab has sage accent", nav_tab["accent_green"] > 40)
    nav_meta = region_stats(rgb, w, h, 1080, 68, 1346, 102, scale)
    ok(f"{scale}x nav right metadata visible", nav_meta["mid_text"] > 20)

    # 4. Left sidebar map card, sector cards & tile palette swatches.
    map_card = region_stats(rgb, w, h, 16, 142, 212, 198, scale)
    ok(
        f"{scale}x left sidebar first map card text visible",
        map_card["bright_text"] > 25,
    )
    sec_cards = region_stats(rgb, w, h, 16, 330, 212, 440, scale)
    ok(f"{scale}x left sidebar sector card text visible", sec_cards["bright_text"] > 25)
    palette = region_stats(rgb, w, h, 16, 650, 212, 780, scale)
    ok(
        f"{scale}x left sidebar tile palette swatches visible",
        palette["colors"] > 15 and palette["colorful"] > 30,
    )

    # 5. Center ToolsBar, 2D Sector Canvas, and CanvasFooter.
    tools_left = region_stats(rgb, w, h, 248, 114, 620, 150, scale)
    tools_right = region_stats(rgb, w, h, 700, 114, 1008, 150, scale)
    ok(
        f"{scale}x tools bar left & right controls visible",
        tools_left["bright_text"] > 25 and tools_right["mid_text"] > 20,
    )
    canvas = region_stats(rgb, w, h, 248, 180, 1008, 780, scale)
    ok(
        f"{scale}x 2D sector canvas fills workspace",
        canvas["colors"] > 15 and canvas["bright_text"] > 150,
    )
    cfoot = region_stats(rgb, w, h, 248, 806, 1008, 830, scale)
    ok(f"{scale}x canvas footer visible", cfoot["mid_text"] > 25)

    # 6. Right sidebar Live 3D Preview & Inspector.
    pv = region_stats(rgb, w, h, 1034, 145, 1346, 335, scale)
    ok(f"{scale}x right sidebar live 3D preview renders", pv["colors"] >= 25)
    insp = region_stats(rgb, w, h, 1034, 360, 1346, 760, scale)
    ok(f"{scale}x right sidebar inspector text visible", insp["bright_text"] > 35)

    # 7. Bottom status footer across full width.
    foot_l = region_stats(rgb, w, h, 20, 834, 380, 858, scale)
    foot_r = region_stats(rgb, w, h, 1020, 834, 1348, 858, scale)
    ok(
        f"{scale}x bottom footer left & right text visible",
        foot_l["mid_text"] > 25 and foot_r["mid_text"] > 20,
    )


verify_capture(1, out_dir / "studio3d-1x.ppm")
verify_capture(2, out_dir / "studio3d-2x.ppm")
print(checks, "studio3d HiDPI UI checks passed")
