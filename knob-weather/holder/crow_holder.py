"""
Enclosed 45-degree desk holder for the Elecrow CrowPanel 1.28" HMI ESP32 Rotary Display.

Geometry is derived from Elecrow's official STEP (3D file/00-irad-128.stp):
  - static rear housing  : dia 46.0, model Y -7.7 .. +4.5
      back cover   Y -7.7..-5.7   (USB-C slot 12.2 x 2.45 at model X=+12.4, Z~0)
      housing      Y -5.7..-1.7
      PCB          Y -1.7..-0.5   (5 WS2812 LEDs on top at r~19, Y -0.5..1.5)
      light band   Y -0.5..+4.5   (left uncovered so the LED glow shows)
  - knob neck dia 43.8 Y 4.7..10, grip ring dia 47.3 Y 11..23, glass front at Y 25.4
  - 2 cover screw heads protrude to Y -8.5 at (+-13.51, +-13.51), head dia 3.8

Local frame (all primitives built in it, then mapped to world):
  z = device axis, pointing out of the screen (tilted 45 deg up/back)
  y = "up" along the sloped face (USB-C plug sits on +y)
  x = world X
  z = 0 is the back-cover face of the device (model Y = -7.7)
World: Z up, viewer looks from -Y toward +Y, flat floor at Z = 0.
"""
import math, numpy as np, trimesh, manifold3d as mf
from manifold3d import Manifold

# ---------------- parameters ----------------
TILT      = 45.0          # face angle from vertical (deg)
DEV_D     = 46.0          # static housing diameter
FIT       = 0.30          # radial clearance in the bore
GRIP      = 6.9           # how deep the cup covers the housing (stops before light band)
LEDGE_IN  = 21.3          # ledge inner radius (screw heads reach r=21.0)
LEDGE_T   = 2.0           # ledge thickness
WALL      = 2.4
CUP_WALL  = 2.6
RIB_H     = 0.50          # crush-rib protrusion into the bore
PLUG_R    = 12.4          # USB-C offset from the axis (toward +y)
PLUG_W    = 18.0          # cavity width for the plug overmold (x)
PLUG_T    = 12.0          # cavity thickness (y)
PLUG_L    = 26.0          # cavity depth behind the device (overmold + strain relief)
CABLE_W   = 7.0           # cable exit notch
CABLE_H   = 5.5
PLATE_T   = 2.4           # bottom plate
SEG       = 160

s = math.sin(math.radians(TILT)); c = math.cos(math.radians(TILT))
ex  = np.array([1.0, 0, 0])
nv  = np.array([0.0, -s, c])        # out of screen: toward viewer (-Y) and up
eup = np.array([0.0,  c, s])        # up the sloped face
R   = np.column_stack([ex, eup, nv])
assert abs(np.linalg.det(R) - 1) < 1e-9

def to_world(m: Manifold) -> Manifold:
    M = np.zeros((3, 4)); M[:, :3] = R
    return m.transform(M)

def zcyl(r, z0, z1, x=0.0, y=0.0, seg=SEG):
    return Manifold.cylinder(z1 - z0, r, r, seg).translate((x, y, z0))

def lbox(x0, x1, y0, y1, z0, z1):
    return Manifold.cube((x1 - x0, y1 - y0, z1 - z0)).translate((x0, y0, z0))

BORE_R = DEV_D / 2 + FIT
OUT_R  = BORE_R + CUP_WALL
FRONT  = GRIP                    # front plane of the cup (local z)
REAR   = -LEDGE_T - 1.0          # rear end of the cup cylinder

# --- local primitives (outer), then inner (eroded by WALL) ---
cup_o  = zcyl(OUT_R, REAR, FRONT)
pod_o  = lbox(-PLUG_W/2 - WALL, PLUG_W/2 + WALL,
              PLUG_R - PLUG_T/2 - WALL, PLUG_R + PLUG_T/2 + WALL,
              -PLUG_L - WALL, 0)
pod_i  = lbox(-PLUG_W/2, PLUG_W/2, PLUG_R - PLUG_T/2, PLUG_R + PLUG_T/2, -PLUG_L, 0.5)
cup_i  = zcyl(LEDGE_IN, REAR + WALL, -0.01)

cup_ow, pod_ow, pod_iw, cup_iw = map(to_world, (cup_o, pod_o, pod_i, cup_i))

# floor level = lowest point of the outer primitives
zmin = min(m.bounding_box()[2] for m in (cup_ow, pod_ow))
yb   = [m.bounding_box() for m in (cup_ow, pod_ow)]
y_front = min(b[1] for b in yb); y_back = max(b[4] for b in yb)
TOE = 6.0                                   # foot reaches this far in front of the cup
x_half = OUT_R
foot_o = Manifold.cube((2 * x_half, (y_back - y_front) + TOE, 3.0)).translate(
    (-x_half, y_front - TOE, zmin))
foot_i = Manifold.cube((2 * (x_half - WALL), (y_back - y_front) + TOE - 2 * WALL, 3.0)).translate(
    (-(x_half - WALL), y_front - TOE + WALL, zmin - 1.0))

outer = Manifold.batch_hull([cup_ow, pod_ow, foot_o])
inner = Manifold.batch_hull([cup_iw, pod_iw, foot_i])
body  = outer - inner

# bore + ledge: bore from z=0 to front, ledge ring stays (cup_i only goes to z=0)
bore = to_world(zcyl(BORE_R, 0.0, FRONT + 5))
# lead-in chamfer at the mouth
cham = to_world(Manifold.cylinder(1.0, BORE_R, BORE_R + 0.8, SEG).translate((0, 0, FRONT - 0.99)))
# ledge opening (inner hole through the ledge)
hole = to_world(zcyl(LEDGE_IN, -LEDGE_T - 0.01, 0.01))
body = body - bore - cham - hole

# crush ribs (3x, avoid the USB side at +y)
for ang in (210, 330, 90 + 180):   # 210, 330, 270 deg
    a = math.radians(ang)
    rr = BORE_R - RIB_H + 0.8
    rib = zcyl(0.8, 0.8, FRONT - 1.2, x=rr * math.cos(a), y=rr * math.sin(a), seg=24)
    body = body + (to_world(rib) - to_world(zcyl(BORE_R - RIB_H, -1, FRONT + 1)))

# cut anything below the floor (bottom is open, closed by the plate)
body = body.trim_by_plane((0, 0, 1), zmin + 0.0)

# shift so the floor sits at Z = PLATE_T (plate goes underneath, 0..PLATE_T)
SHIFT = -zmin + PLATE_T
body = body.translate((0, 0, SHIFT))
outer_s = outer.translate((0, 0, SHIFT)).trim_by_plane((0, 0, 1), PLATE_T)

# cable notch at the back, centred on x=0, at floor level
bb = body.bounding_box()
notch = Manifold.cube((CABLE_W, 20, CABLE_H)).translate((-CABLE_W / 2, bb[4] - 12, PLATE_T - 0.01))
body = body - notch

# ---- screw bosses (4) for the bottom plate ----
inner_s = inner.translate((0, 0, SHIFT))
yf = y_front - TOE + WALL; yk = y_back - WALL
boss_xy = [(-(x_half - WALL - 3.2), yf + 7.2), ((x_half - WALL - 3.2), yf + 7.2),   # front pair set back from the toe slope
           (-(x_half - WALL - 3.2), yk - 3.6), ((x_half - WALL - 3.2), yk - 3.6)]
BOSS_H = 9.0
for (x, y) in boss_xy:
    boss = Manifold.cylinder(BOSS_H, 3.4, 3.4, 48).translate((x, y, PLATE_T))
    body = body + (boss ^ outer_s)
# pilot depth per boss: stop 2.5 mm below the outer surface (the front bosses sit
# under the slope, where a full-depth hole would break out through the top)
PILOT_DEPTH = []
for (x, y) in boss_xy:
    top = min((Manifold.cylinder(60, 0.05, 0.05, 8).translate(
                   (x + 1.5 * math.cos(a), y + 1.5 * math.sin(a), PLATE_T)) ^ outer_s).bounding_box()[5]
              for a in np.linspace(0, 2 * math.pi, 16, endpoint=False))
    d = min(BOSS_H - 1.0, top - PLATE_T - 2.5)
    PILOT_DEPTH.append(d)
    body = body - Manifold.cylinder(d, 1.3, 1.3, 32).translate((x, y, PLATE_T - 0.01))

# ---- bottom plate ----
foot_slice = outer_s.slice(PLATE_T + 0.01)          # outline of the body at the floor
plate = Manifold.extrude(foot_slice, PLATE_T)
for (x, y) in boss_xy:
    plate = plate - Manifold.cylinder(PLATE_T + 1, 1.7, 1.7, 32).translate((x, y, -0.5))
    plate = plate - Manifold.cylinder(1.8, 3.3, 3.3, 32).translate((x, y, -0.01))   # M3 button-head recess (head 1.65 tall)


def save(m, name):
    me = m.to_mesh()
    t = trimesh.Trimesh(np.asarray(me.vert_properties)[:, :3], np.asarray(me.tri_verts), process=True)
    t.export(name); return t

tb = save(body, "crow_holder_body.stl")
tp = save(plate, "crow_holder_plate.stl")

# ---- device placement for checks (optional: needs device_model.stl, exported from
#      Elecrow's "3D file/00-irad-128.stp" in their CrowPanel 1.28 rotary repo) ----
import os
HAVE_DEVICE = os.path.exists("device_model.stl")
if HAVE_DEVICE:
    dev = trimesh.load("device_model.stl")
    v = dev.vertices
    loc = np.column_stack([v[:, 2], v[:, 0], v[:, 1] + 7.7])      # (Zm, Xm, Ym+7.7)
    wv = loc @ R.T; wv[:, 2] += SHIFT
    devw = trimesh.Trimesh(wv, dev.faces, process=False)
    devw.export("device_placed.stl")


# USB-C plug stand-in: shell 8.25 x 2.4 enters, overmold 12.5 x 7 x 22 behind
plug = lbox(-6.25, 6.25, PLUG_R - 3.5, PLUG_R + 3.5, -22.5, -0.5)
plugw = to_world(plug).translate((0, 0, SHIFT))

if __name__ == "__main__":
    print("body  watertight", tb.is_watertight, "vol %.1f cm3" % (tb.volume / 1000))
    print("plate watertight", tp.is_watertight)
    print("body bounds", np.round(tb.bounds, 1))
    print("floor shift", round(SHIFT, 2))
    print("pilot depths", [round(d, 1) for d in PILOT_DEPTH], "(+0.6 mm plate under the head recess)")
    # interference checks
    print("plug vs body overlap vol", round((plugw ^ body).volume(), 3))
    print("plug vs plate overlap vol", round((plugw ^ plate).volume(), 3))
    if HAVE_DEVICE:
        inside = tb.contains(devw.vertices[::7])
        print("device verts inside body:", int(inside.sum()), "of", len(devw.vertices[::7]))
