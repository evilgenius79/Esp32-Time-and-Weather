"""
Matrix clock case — parametric.
Parts:
  front_shell.stl : box with 4x2 MAX7219 window + top-middle "hat" for the 8x8 WS2812 panel
  back_lid.stl    : screws on the back; controller pocket, 12V cable hole, press posts
  icon_grid.stl   : optional 8x8 light grid that sits between the hat window and the RGB panel

Coordinates: X right, Y up, Z = depth (Z=0 is the front face, +Z goes toward the back).
Print the front shell face-down, the lid flat (outside face down), the grid flat.

Run:  python3 matrix_clock_case.py       (needs: pip install manifold3d trimesh)
"""
import manifold3d as m3d
import numpy as np
import trimesh

# ---------------- MEASURE AND SET THESE ----------------
# MAX7219 block (all 8 modules assembled, 4 wide x 2 high)
BLK_W   = 131.0   # v3: +1 mm, v2 (130) was a very tight fit
BLK_H   = 66.0    # v3: +1 mm
BLK_D   = 16.0    # measured ~14 mm face to solder-pin tips (side photo) + 2 mm margin
PCB_BACK_D = 12.5 # matrix face to the back surface of the module PCBs (side photo ~12.4)
FACE_W  = 128.5   # lit faces edge to edge
FACE_H  = 64.5
SIDE_GAP = 24.0   # free space left and right of the block. The input header pins stick straight out the
                  # left side; ~6 mm pins + a 14 mm Dupont housing needs ~22 mm. Drop to ~10 if you solder
                  # wires straight to the pins or bend them back.
PIN_Y_FRAC = 0.75 # input header height as a fraction of BLK_H from the bottom (top row, middle)
PIN_ZONE_H = 14.0 # 5-pin header / Dupont housing is 5 x 2.54 = 12.7 mm tall

# WS2812 8x8 panel
PNL_W   = 65.0    # measured ~63-65 mm (ruler sits above the board), standard size is 65
PNL_H   = 65.0
LED_H   = 1.6     # WS2812B 5050 package height (datasheet 5.0 x 5.0 x 1.6)
PNL_PCB = 1.6     # panel PCB thickness
PNL_T   = LED_H + PNL_PCB
LED_EDGE = 1.0    # outer LEDs sit ~1 mm from the board edge (first LED centre ~3.5 mm in)
PNL_WIN = 62.0    # window opening for the LEDs
GRID_ON_DEPTH = 8.0   # how far behind the front face the panel sits (room for icon_grid)
PNL_PITCH = PNL_W / 8 # LED pitch used for the icon grid

# Seeed LED Driver Board + XIAO (Seeed spec: 63 x 30 x 14.4 mm with XIAO fitted)
CTRL_L  = 62.0    # measured PCB length ~61-62 mm
CTRL_W  = 25.0    # measured PCB width ~24 mm at the jack end
CTRL_OVERHANG = 6.0  # XIAO USB-C + slide-switch lever stick out past one long edge
CTRL_H  = 15.0    # measured ~14.8 mm: back solder pins to top of XIAO USB-C
CTRL_STANDOFF = 0.0   # board rides on foam tape (solder joints sit at the corners, so no rigid pads)

# Shell
WALL    = 2.4
FRONT   = 2.0
LID_T   = 2.4
CLR     = 0.5         # fit clearance per side
D_IN    = 31.0        # interior depth (must clear BLK_D + press posts, and panel + controller in the hat)
HAT_IN  = 70.0        # hat interior width/height (panel 65 + clearance + room for screw bosses)
BOSS_D  = 8.0
SCREW_PILOT = 2.6     # M3 self-tap into plastic
SCREW_CLEAR = 3.4
CABLE_HOLE  = 10.0    # passes a 5.5 mm barrel plug for the 12V adapter lead
POST_GAP    = 1.0     # press posts stop this far short of the module PCB backs — add ~1-2 mm foam pads
# --------------------------------------------------------

def box(x0, y0, z0, x1, y1, z1):
    return m3d.Manifold.cube([x1 - x0, y1 - y0, z1 - z0]).translate([x0, y0, z0])

def cyl(x, y, z0, z1, d, seg=48):
    return m3d.Manifold.cylinder(z1 - z0, d / 2, d / 2, seg).translate([x, y, z0])

# ---- derived layout ----
MAIN_IW = BLK_W + 2 * SIDE_GAP + 2 * CLR
MAIN_IH = BLK_H + 2 * CLR
MAIN_OW = MAIN_IW + 2 * WALL
MAIN_OH = MAIN_IH + 2 * WALL
D_OUT   = FRONT + D_IN                      # shell depth (lid sits on the rim)

# main body interior spans x in [WALL, WALL+MAIN_IW], y in [WALL, WALL+MAIN_IH]
mx0, my0 = WALL, WALL
mx1, my1 = WALL + MAIN_IW, WALL + MAIN_IH
cx = MAIN_OW / 2

# block position (centered)
bx0 = cx - BLK_W / 2
by0 = my0 + CLR
bcy = by0 + BLK_H / 2

# hat: sits on top of main body, centered
HAT_OW = HAT_IN + 2 * WALL
hx0, hx1 = cx - HAT_IN / 2, cx + HAT_IN / 2           # interior x
hy0 = my1                                            # interior floor = main interior top (opening between them)
hy1 = MAIN_OH + HAT_IN                                # interior top
HAT_TOP_OUT = hy1 + WALL
hcy = (MAIN_OH + hy1) / 2                             # center of hat window (above main top wall)

def outline(z0, z1, grow=0.0):
    """Solid outer silhouette (main + hat) between z0..z1."""
    a = box(-grow, -grow, z0, MAIN_OW + grow, MAIN_OH + grow, z1)
    b = box(cx - HAT_OW / 2 - grow, MAIN_OH - WALL, z0, cx + HAT_OW / 2 + grow, HAT_TOP_OUT + grow, z1)
    return a + b

def cavity(z0, z1):
    a = box(mx0, my0, z0, mx1, my1, z1)
    b = box(hx0, my1 - 0.01, z0, hx1, hy1, z1)       # hat cavity opens into main cavity
    return a + b

BI = BOSS_D / 2 - 1.0   # boss centre inset from the inner walls (bosses sink 1 mm into the walls)
boss_pts = [
    (mx0 + BI, my0 + BI),
    (mx1 - BI, my0 + BI),
    (mx0 + BI, my1 - BI),
    (mx1 - BI, my1 - BI),
    (hx0 + BI, hy1 - BI),
    (hx1 - BI, hy1 - BI),
]

# ================= FRONT SHELL =================
shell = outline(0, D_OUT) - cavity(FRONT, D_OUT + 1)

# matrix window (0.5 mm lip around the lit faces keeps the block from falling out the front)
win_w, win_h = FACE_W - 1.0, FACE_H - 1.0
shell -= box(cx - win_w / 2, bcy - win_h / 2, -1, cx + win_w / 2, bcy + win_h / 2, FRONT + 1)

# hat window + panel seat. Panel sits GRID_ON_DEPTH behind the front face.
shell -= box(cx - PNL_WIN / 2, hcy - PNL_WIN / 2, -1, cx + PNL_WIN / 2, hcy + PNL_WIN / 2, FRONT + 1)
# ledge frame the panel rests against: a frame at z = GRID_ON_DEPTH .. GRID_ON_DEPTH+1.6 with opening PNL_WIN
seat_z0 = GRID_ON_DEPTH - 1.6
SEAT_HOLE = PNL_W - 2 * (LED_EDGE - 0.3)   # clears the outer LEDs, leaves a ~0.7 mm ledge on the PCB edge
frame = box(cx - PNL_W / 2 - CLR, hcy - PNL_H / 2 - CLR, FRONT - 0.5,cx + PNL_W / 2 + CLR, hcy + PNL_H / 2 + CLR, GRID_ON_DEPTH + LED_H) \
        - box(cx - SEAT_HOLE / 2, hcy - SEAT_HOLE / 2, FRONT - 1, cx + SEAT_HOLE / 2, hcy + SEAT_HOLE / 2, GRID_ON_DEPTH + LED_H + 1)
# the frame is a tube from the front plate to the panel face; corners only keep it light
tube_cut = box(cx - PNL_W / 2 + 10, hcy - PNL_H, FRONT - 1, cx + PNL_W / 2 - 10, hcy + PNL_H, GRID_ON_DEPTH + LED_H + 1) + \
           box(cx - PNL_W, hcy - PNL_H / 2 + 10, FRONT - 1, cx + PNL_W, hcy + PNL_H / 2 - 10, GRID_ON_DEPTH + LED_H + 1)
frame -= tube_cut
shell += frame

# panel guides that keep it centered: ribs from the hat side walls (4) and hat top wall (2),
# running from the front plate back to just behind the panel.
g_z0, g_z1 = FRONT - 0.5, GRID_ON_DEPTH + PNL_T + 2
for sx in (-1, 1):
    xa = cx + sx * (PNL_W / 2 + CLR)
    xb = cx + sx * (HAT_IN / 2 + 0.5)
    for sy in (-1, 1):
        ya = hcy + sy * (PNL_H / 2 - 12)
        yb = hcy + sy * (PNL_H / 2 - 4)
        shell += box(min(xa, xb), min(ya, yb), g_z0, max(xa, xb), max(ya, yb), g_z1)
    ya = hcy + PNL_H / 2 + CLR
    yb = hy1 + 0.5
    xa2 = cx + sx * (PNL_W / 2 - 12)
    xb2 = cx + sx * (PNL_W / 2 - 4)
    shell += box(min(xa2, xb2), ya, g_z0, max(xa2, xb2), yb, g_z1)

# block side stops (bottom-left, bottom-right, top-right; top-left left free for the input header).
# Each stop is a rib from the side gap wall... kept short and tied to the front plate.
stop_d = 8.0
for (x_in, y0s, y1s) in [
    (bx0 - CLR - 2.0, by0, by0 + 8),                        # left-bottom
    (bx0 + BLK_W + CLR, by0, by0 + 8),                      # right-bottom
    (bx0 - CLR - 2.0, by0 + BLK_H - 8, by0 + BLK_H),        # left-top
    (bx0 + BLK_W + CLR, by0 + BLK_H - 8, by0 + BLK_H),      # right-top
    # 8 mm long so they stay clear of the input header, which is centred on a row
]:
    shell += box(x_in, y0s, FRONT - 0.5, x_in + 2.0, y1s, FRONT + stop_d)

# screw bosses, pilot holes from the back.
# Main-body bosses run full depth. The two hat bosses sit over the RGB panel's corners,
# so they start behind the panel with a 45-degree cone underneath (prints face-down without support).
HAT_BOSS_Z = GRID_ON_DEPTH + PNL_T + 4.0 + BOSS_D / 2   # cone starts 4 mm behind the panel
for i, (x, y) in enumerate(boss_pts):
    if i < 4:
        shell += cyl(x, y, FRONT - 0.5, D_OUT, BOSS_D)
        shell -= cyl(x, y, FRONT + 2, D_OUT + 1, SCREW_PILOT)
    else:
        cone_h = BOSS_D / 2
        shell += m3d.Manifold.cylinder(cone_h, 0.4, BOSS_D / 2, 48).translate([x, y, HAT_BOSS_Z - cone_h])
        shell += cyl(x, y, HAT_BOSS_Z, D_OUT, BOSS_D)
        shell -= cyl(x, y, HAT_BOSS_Z + 1, D_OUT + 1, SCREW_PILOT)

# keep everything inside the outline (guides near walls)
shell = shell ^ outline(0, D_OUT)

# ================= BACK LID =================
# lid is drawn in shell coordinates (z = D_OUT .. D_OUT+LID_T); exported flipped for printing
lz0, lz1 = D_OUT, D_OUT + LID_T
lid = outline(lz0, lz1)
for (x, y) in boss_pts:
    lid -= cyl(x, y, lz0 - 1, lz1 + 1, SCREW_CLEAR)
    lid -= cyl(x, y, lz1 - 1.2, lz1 + 1, 6.2)          # shallow counterbore for the head

# locating lip that drops inside the shell rim
lip_outer = box(mx0 + CLR, my0 + CLR, lz0 - 2.0, mx1 - CLR, my1 - CLR, lz0) + \
            box(hx0 + CLR, my1 - 1, lz0 - 2.0, hx1 - CLR, hy1 - CLR, lz0)
lip_inner = box(mx0 + CLR + 1.6, my0 + CLR + 1.6, lz0 - 3, mx1 - CLR - 1.6, my1 - CLR - 1.6, lz0 + 1) + \
            box(hx0 + CLR + 1.6, my1 - 2, lz0 - 3, hx1 - CLR - 1.6, hy1 - CLR - 1.6, lz0 + 1)
lip = lip_outer - lip_inner
for (x, y) in boss_pts:                                 # notch the lip around the bosses
    lip -= cyl(x, y, lz0 - 3, lz0 + 1, BOSS_D + 2 * CLR + 0.4)
lid += lip

# controller pocket on the lid, in the hat, below the hat screw bosses
ctl_cx = cx
ctl_y0 = hy0 + 2.0
ctl_y1 = ctl_y0 + CTRL_W
pk_h = 5.0
pocket_outer = box(ctl_cx - CTRL_L / 2 - CLR - 1.6, ctl_y0 - CLR - 1.6, lz0 - pk_h, ctl_cx + CTRL_L / 2 + CLR + 1.6, ctl_y1 + CLR + 1.6, lz0)
pocket_inner = box(ctl_cx - CTRL_L / 2 - CLR, ctl_y0 - CLR, lz0 - pk_h - 1, ctl_cx + CTRL_L / 2 + CLR, ctl_y1 + CLR, lz0 + 1)
pocket = pocket_outer - pocket_inner
# open the pocket's two short ends and the top long side for terminals / USB / switch / wires
pocket -= box(ctl_cx - CTRL_L / 2 - 5, ctl_y0 + 4, lz0 - pk_h - 1, ctl_cx - CTRL_L / 2 + 1, ctl_y1 - 4, lz0 + 1)
pocket -= box(ctl_cx + CTRL_L / 2 - 1, ctl_y0 + 4, lz0 - pk_h - 1, ctl_cx + CTRL_L / 2 + 5, ctl_y1 - 4, lz0 + 1)
pocket -= box(ctl_cx - CTRL_L / 2 + 4, ctl_y1 - 1, lz0 - pk_h - 1, ctl_cx + CTRL_L / 2 - 4, ctl_y1 + 5, lz0 + 1)
lid += pocket
# zip-tie slots across the board (two)
for zx in (ctl_cx - 15, ctl_cx + 15):
    for zy in (ctl_y0 - CLR - 4.0, ctl_y1 + CLR + 1.0):
        lid -= box(zx - 2.0, zy, lz0 - 1, zx + 2.0, zy + 3.0, lz1 + 1)

# 12V cable entry (main body, lower right, clear of the block's press posts)
cab_x, cab_y = mx1 - SIDE_GAP / 2 - CLR, my0 + MAIN_IH / 2
lid -= cyl(cab_x, cab_y, lz0 - 3, lz1 + 1, CABLE_HOLE)

# press posts that hold the MAX7219 block forward (stop POST_GAP short; add foam tape)
post_len = D_OUT - (FRONT + PCB_BACK_D) - POST_GAP
assert post_len > 1, "D_IN too small"
MOD = BLK_W / 4
POST_PTS = [(bx0 + MOD * (k + 0.5), by0 + BLK_H * f) for k in (0, 1, 2, 3) for f in (0.25, 0.75)]
for (px, py) in POST_PTS:            # one per module, at its centre (clear of the pin rows along module edges)
    lid += cyl(px, py, lz0 - post_len, lz0, 6.0)


# ================= ICON GRID (optional) =================
gd = GRID_ON_DEPTH - FRONT - 0.3        # fills front plate back face to panel face
gw = PNL_WIN - 0.6
grid = box(-gw / 2, -gw / 2, 0, gw / 2, gw / 2, gd)
cell = PNL_PITCH - 0.8                   # 0.8 mm walls
for i in range(8):
    for j in range(8):
        x = (i - 3.5) * PNL_PITCH
        y = (j - 3.5) * PNL_PITCH
        grid -= box(x - cell / 2, y - cell / 2, -1, x + cell / 2, y + cell / 2, gd + 1)

# ================= EXPORT =================
def to_trimesh(man):
    mesh = man.to_mesh()
    return trimesh.Trimesh(vertices=np.asarray(mesh.vert_properties)[:, :3], faces=np.asarray(mesh.tri_verts), process=False)

if __name__ == "__main__":
    import json, os
    out = os.path.dirname(os.path.abspath(__file__))
    parts = {
        "front_shell": shell,
        # flip the lid so its outside face is on the bed
        "back_lid": lid.mirror([0, 0, 1]).translate([0, 0, lz1]),
        "icon_grid": grid,
    }
    info = {}
    for name, man in parts.items():
        tm = to_trimesh(man)
        tm.export(os.path.join(out, f"{name}.stl"))
        info[name] = {"watertight": bool(tm.is_watertight), "extents_mm": [round(v, 1) for v in tm.extents],
                      "volume_cm3": round(tm.volume / 1000, 1)}
    # assembled (for interference checks / preview)
    to_trimesh(shell).export(os.path.join(out, "_asm_shell.stl"))
    to_trimesh(lid).export(os.path.join(out, "_asm_lid.stl"))

    # ---- interference checks: part volumes that must stay empty ----
    blk_keep = box(bx0, by0, FRONT, bx0 + BLK_W, by0 + BLK_H, FRONT + PCB_BACK_D)
    # header pins + dupont plugs out the left side of the top-left module (keep the whole left gap above mid-height free)
    pin_y = by0 + BLK_H * PIN_Y_FRAC
    pin_keep = box(bx0 - 22.0, pin_y - PIN_ZONE_H / 2, FRONT, bx0, pin_y + PIN_ZONE_H / 2, FRONT + BLK_D)
    pin_y2 = by0 + BLK_H * (1 - PIN_Y_FRAC)   # block flipped 180: header at bottom-right
    pin_keep += box(bx0 + BLK_W, pin_y2 - PIN_ZONE_H / 2, FRONT, bx0 + BLK_W + 22.0, pin_y2 + PIN_ZONE_H / 2, FRONT + BLK_D)
    led_half = PNL_W / 2 - LED_EDGE + 0.1
    pnl_keep = box(cx - led_half, hcy - led_half, GRID_ON_DEPTH, cx + led_half, hcy + led_half, GRID_ON_DEPTH + LED_H) + \
               box(cx - PNL_W / 2, hcy - PNL_H / 2, GRID_ON_DEPTH + LED_H, cx + PNL_W / 2, hcy + PNL_H / 2, GRID_ON_DEPTH + PNL_T)
    pnl_back = box(cx - PNL_W / 2 + 1, hcy - PNL_H / 2 + 1, GRID_ON_DEPTH + PNL_T, cx + PNL_W / 2 - 1, hcy + PNL_H / 2 - 1, GRID_ON_DEPTH + PNL_T + 4)
    ctl_keep = box(ctl_cx - CTRL_L / 2, ctl_y0, lz0 - 1.0 - CTRL_H, ctl_cx + CTRL_L / 2, ctl_y1, lz0 - 1.0) + \
               box(ctl_cx - CTRL_L / 2 + 4, ctl_y1, lz0 - 1.0 - CTRL_H, ctl_cx + CTRL_L / 2 - 4, ctl_y1 + CTRL_OVERHANG, lz0 - 1.0)
    grid_pos = grid.translate([cx, hcy, FRONT + 0.15])
    checks = {
        "shell_vs_block": (shell ^ blk_keep).volume(),
        "lid_vs_block": (lid ^ blk_keep).volume(),
        "shell_vs_header_pins": (shell ^ pin_keep).volume(),
        "lid_vs_header_pins": (lid ^ pin_keep).volume(),
        "shell_vs_panel": (shell ^ pnl_keep).volume(),
        "lid_vs_panel": (lid ^ pnl_keep).volume(),
        "shell_vs_panel_back_4mm": (shell ^ pnl_back).volume(),
        "shell_vs_controller": (shell ^ ctl_keep).volume(),
        "lid_vs_controller": (lid ^ ctl_keep).volume(),
        "panel_vs_controller": (pnl_keep ^ ctl_keep).volume() + (pnl_back ^ ctl_keep).volume(),
        "grid_vs_shell": (grid_pos ^ shell).volume(),
        "lid_vs_shell": (lid ^ shell).volume(),
    }
    info["interference_mm3"] = {k: round(v, 2) for k, v in checks.items()}
    info["clearances_mm"] = {
        "press_post_tip_to_block_back": round(POST_GAP, 2),
        "panel_back_to_controller_front": round((lz0 - 1.0 - CTRL_H) - (GRID_ON_DEPTH + PNL_T), 2),
    }
    info["overall_mm"] = {"width": round(MAIN_OW, 1), "height_incl_hat": round(HAT_TOP_OUT, 1), "depth": round(D_OUT + LID_T, 1)}
    print(json.dumps(info, indent=1))
