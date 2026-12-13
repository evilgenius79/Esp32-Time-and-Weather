"""Usage: python3 tools/render_matrix.py docs/renders
Needs: pip install pyrender trimesh manifold3d pillow "PyOpenGL>=3.1.7"; headless via EGL.
Lit 3D renders of the matrix clock case with the display lit up (pyrender, headless EGL)."""
import os, sys, math
os.environ["PYOPENGL_PLATFORM"] = "egl"
import numpy as np
np.infty = np.inf   # pyrender still uses the pre-NumPy-2 alias
import trimesh, pyrender
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else None
CASE = os.path.join(HERE, "..", "matrix-clock", "case")
sys.path.insert(0, CASE)
os.chdir(CASE)
import matrix_clock_case as C          # runs the generator; gives us the exact layout variables

def tm(man):
    m = man.to_mesh()
    return trimesh.Trimesh(np.asarray(m.vert_properties)[:, :3], np.asarray(m.tri_verts), process=False)

# case coords: Y up, Z into the case, viewer in front at -Z. In a right-handed frame
# that viewer's right is -X. Turn the case 180 deg about Y so the front faces the
# pyrender camera at +Z (a rotation, not a mirror, so nothing comes out flipped).
MIRZ = np.diag([-1.0, 1.0, -1.0, 1.0])

def mat(rgb, rough=0.6, metal=0.0, emis=None, alpha=1.0):
    kw = dict(baseColorFactor=list(rgb) + [alpha], roughnessFactor=rough, metallicFactor=metal)
    if emis is not None: kw["emissiveFactor"] = list(emis)
    if alpha < 1: kw["alphaMode"] = "BLEND"
    return pyrender.MetallicRoughnessMaterial(**kw)

def add(scene, mesh, material, smooth=False):
    mesh = mesh.copy(); mesh.apply_transform(MIRZ)
    scene.add(pyrender.Mesh.from_trimesh(mesh, material=material, smooth=smooth))

parts = []
shell, lid = tm(C.shell), tm(C.lid)
grid = tm(C.grid.translate([C.cx, C.hcy, C.FRONT + 0.15]))

# ---- MAX7219 block: black PCBs + 8x8 dots per module, showing "4:45" over "47°F" ----
FONT = {  # 5x7 columns, bit0 = top row
    "4": [0x18, 0x14, 0x12, 0x7F, 0x10], "5": [0x27, 0x45, 0x45, 0x45, 0x39],
    "7": [0x01, 0x71, 0x09, 0x05, 0x03], ":": [0x24], " ": [0x00]}
DEGF = [3, 3, 124, 20, 20, 4]          # degree-F glyph from the sketch (MD_Parola Zone_TimeMsg)
def columns(text, extra=None):
    cols = []
    for ch in text:
        cols += FONT[ch] + [0]
    if extra: cols += extra
    return cols
def place(cols, width=32):
    pad = (width - len(cols)) // 2
    return [0] * pad + cols + [0] * (width - pad - len(cols))
rows = {1: place(columns("4:45")[:-1]), 0: place(columns("47") + DEGF)}   # 1 = top row of modules

pitch = C.MOD / 8
face_z = C.FRONT + 0.6
pcb = trimesh.creation.box((C.BLK_W, C.BLK_H, 1.0)); pcb.apply_translation((C.bx0 + C.BLK_W / 2, C.by0 + C.BLK_H / 2, face_z + 0.9))
on_dots, off_dots = [], []
dot = trimesh.creation.cylinder(radius=pitch * 0.36, height=0.6, sections=20)
for r in (0, 1):
    cols = rows[r]
    for c in range(32):
        for k in range(8):
            lit = bool(cols[c] >> k & 1)
            x = C.bx0 + C.BLK_W - (c + 0.5) * pitch     # column 0 = viewer's left = +X
            y = C.by0 + r * (C.BLK_H / 2) + (C.BLK_H / 2) - (k + 0.5) * (C.BLK_H / 2) / 8
            d = dot.copy(); d.apply_translation((x, y, face_z + 0.1))
            (on_dots if lit else off_dots).append(d)

# ---- RGB panel: rain icon behind the light grid ----
ICON = ["...GG...", "..GGGGG.", ".GGGGGGG", "GGGGGGGG", ".GGGGGG.", "........", ".B..B..B", "B..B..B."]
COLS = {"G": (90 / 255, 150 / 255, 170 / 255), "B": (0.0, 70 / 255, 1.0)}
panel_board = trimesh.creation.box((C.PNL_W, C.PNL_H, 1.6))
panel_board.apply_translation((C.cx, C.hcy, C.GRID_ON_DEPTH + 1.6 + 0.8))
led_meshes = {}
for j, row in enumerate(ICON):
    for i, ch in enumerate(row):
        x = C.cx - (i - 3.5) * C.PNL_PITCH
        y = C.hcy + (3.5 - j) * C.PNL_PITCH
        sq = trimesh.creation.box((C.PNL_PITCH - 0.9, C.PNL_PITCH - 0.9, 0.4))
        sq.apply_translation((x, y, C.GRID_ON_DEPTH + 1.2))
        led_meshes.setdefault(ch, []).append(sq)

def scene_base():
    s = pyrender.Scene(bg_color=[0.96, 0.96, 0.97, 1.0], ambient_light=[0.28, 0.28, 0.3])
    RED = (0.62, 0.12, 0.10)
    add(s, shell, mat(RED, 0.55))
    add(s, lid, mat((0.28, 0.29, 0.32), 0.7))
    add(s, grid, mat((0.12, 0.12, 0.13), 0.8))
    add(s, pcb, mat((0.03, 0.03, 0.035), 0.5))
    add(s, trimesh.util.concatenate(off_dots), mat((0.18, 0.03, 0.02), 0.4))
    add(s, trimesh.util.concatenate(on_dots), mat((1.0, 0.15, 0.08), 0.3, emis=(1.0, 0.12, 0.05)))
    add(s, panel_board, mat((0.05, 0.05, 0.06), 0.6))
    for ch, ms in led_meshes.items():
        if ch == ".":
            add(s, trimesh.util.concatenate(ms), mat((0.30, 0.30, 0.30), 0.5))
        else:
            c = COLS[ch]
            add(s, trimesh.util.concatenate(ms), mat(c, 0.3, emis=c))
    # floor
    lo = shell.bounds[0]
    floor = trimesh.creation.box((900, 2, 900)); floor.apply_translation((-C.cx, lo[1] - 1, 150))
    add(s, floor, mat((0.93, 0.93, 0.94), 0.9))
    return s

def look_at(eye, target, up=(0, 1, 0)):
    eye, target, up = map(np.asarray, (eye, target, up))
    f = target - eye; f = f / np.linalg.norm(f)
    r = np.cross(f, up); r /= np.linalg.norm(r)
    u = np.cross(r, f)
    M = np.eye(4); M[:3, 0] = r; M[:3, 1] = u; M[:3, 2] = -f; M[:3, 3] = eye
    return M

def render(eye, out, W=1600, H=1100, yfov=0.42):
    s = scene_base()
    ctr = np.array([-C.cx, 70.0, 18.0])
    s.add(pyrender.PerspectiveCamera(yfov=yfov), pose=look_at(eye, ctr))
    s.add(pyrender.DirectionalLight(color=[1, 1, 1], intensity=3.2), pose=look_at(ctr + [-250, 400, 300], ctr))
    s.add(pyrender.DirectionalLight(color=[0.9, 0.93, 1], intensity=1.2), pose=look_at(ctr + [300, 120, 200], ctr))
    s.add(pyrender.DirectionalLight(color=[1, 1, 1], intensity=0.8), pose=look_at(ctr + [0, 200, -400], ctr))
    r = pyrender.OffscreenRenderer(W, H)
    col, _ = r.render(s, flags=pyrender.RenderFlags.SHADOWS_DIRECTIONAL)
    r.delete()
    Image.fromarray(col).resize((W // 2, H // 2), Image.LANCZOS).save(out)

if __name__ == "__main__":
    ctr = np.array([-C.cx, 70.0, 18.0])
    out = OUT
    render(ctr + [-170, 90, 380], out + "/matrix_front.png")
    render(ctr + [210, 120, -330], out + "/matrix_back.png")
    print("ok")
