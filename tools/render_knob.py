"""Usage: python3 tools/render_knob.py docs/renders docs/renders/knob_screen_now.png
Needs: pip install pyrender trimesh manifold3d pillow "PyOpenGL>=3.1.7"; headless via EGL.
Lit 3D renders of the CrowPanel 1.28" knob in its 45-degree holder (pyrender, headless EGL)."""
import os, sys, math
os.environ["PYOPENGL_PLATFORM"] = "egl"
import numpy as np
np.infty = np.inf   # pyrender still uses the pre-NumPy-2 alias
import trimesh, pyrender
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
HOLDER = os.path.join(HERE, "..", "knob-weather", "holder")
OUT = os.path.abspath(sys.argv[1]); SCREEN = os.path.abspath(sys.argv[2])
sys.path.insert(0, HOLDER); os.chdir(HOLDER)
import crow_holder as H            # exact frame (R, SHIFT) and geometry used for the STLs

# holder world: Z up, viewer at -Y.  pyrender: Y up, viewer at +Z.  (x,y,z) -> (x, z, -y) is a rotation.
W2P = np.array([[1, 0, 0, 0], [0, 0, 1, 0], [0, -1, 0, 0], [0, 0, 0, 1]], float)
L2W = np.eye(4); L2W[:3, :3] = H.R; L2W[2, 3] = H.SHIFT      # device local frame -> holder world

def mat(rgb, rough=0.6, metal=0.0, emis=None, alpha=1.0):
    kw = dict(baseColorFactor=list(rgb) + [alpha], roughnessFactor=rough, metallicFactor=metal)
    if emis is not None: kw["emissiveFactor"] = list(emis)
    if alpha < 1: kw["alphaMode"] = "BLEND"
    return pyrender.MetallicRoughnessMaterial(**kw)

def add(scene, mesh, material, local=False, smooth=False):
    mesh = mesh.copy()
    if local: mesh.apply_transform(L2W)
    mesh.apply_transform(W2P)
    scene.add(pyrender.Mesh.from_trimesh(mesh, material=material, smooth=smooth))

def ring(r_in, r_out, z0, z1, n=160):
    a = trimesh.creation.annulus(r_min=r_in, r_max=r_out, height=z1 - z0, sections=n)
    a.apply_translation((0, 0, (z0 + z1) / 2)); return a

def cyl(r, z0, z1, n=160):
    c = trimesh.creation.cylinder(radius=r, height=z1 - z0, sections=n)
    c.apply_translation((0, 0, (z0 + z1) / 2)); return c

# ---- device, from the official STEP dimensions (local z = 0 at the back cover) ----
housing = cyl(23.0, 0.0, 12.2)                  # clear acrylic lower body
glow    = ring(20.0, 21.5, 7.4, 10.6)            # 5 WS2812s shining through it
neck    = cyl(21.9, 12.2, 18.7)
knob    = cyl(23.65, 18.7, 31.1)
grooves = [ring(23.55, 23.75, z, z + 0.5) for z in np.arange(20.0, 30.5, 1.4)]
bezel   = cyl(21.0, 31.1, 33.1)

# screen: the firmware's own Now page, rendered from the sketch's drawing code
img = Image.open(SCREEN).convert("RGB").resize((480, 480), Image.LANCZOS)
n = 128; rr = 20.0
verts = [[0, 0, 33.15]] + [[rr * math.cos(t), rr * math.sin(t), 33.15] for t in np.linspace(0, 2 * math.pi, n, endpoint=False)]
faces = [[0, i + 1, (i + 1) % n + 1] for i in range(n)]
uv = [[0.5 + v[0] / 40.0, 0.5 + v[1] / 40.0] for v in verts]
# the 240 px round panel fills the 40 mm glass opening; local +y (up the slope) is screen-up
screen = trimesh.Trimesh(verts, faces, process=False,
                         visual=trimesh.visual.TextureVisuals(uv=np.array(uv), image=img))

def scene_base():
    s = pyrender.Scene(bg_color=[0.96, 0.96, 0.97, 1.0], ambient_light=[0.3, 0.3, 0.32])
    body = trimesh.load(os.path.join(HOLDER, "crow_holder_body.stl"))
    plate = trimesh.load(os.path.join(HOLDER, "crow_holder_plate.stl"))
    add(s, body, mat((0.92, 0.92, 0.90), 0.55))
    add(s, plate, mat((0.80, 0.80, 0.80), 0.6))
    add(s, housing, mat((0.85, 0.92, 1.0), 0.15, alpha=0.45), local=True)
    add(s, glow, mat((0.45, 0.6, 0.75), 0.3, emis=(0.45, 0.62, 0.8)), local=True)
    add(s, neck, mat((0.12, 0.12, 0.13), 0.5), local=True)
    add(s, knob, mat((0.78, 0.78, 0.80), 0.32, metal=0.9), local=True)
    add(s, trimesh.util.concatenate(grooves), mat((0.45, 0.45, 0.47), 0.4, metal=0.9), local=True)
    add(s, bezel, mat((0.02, 0.02, 0.025), 0.15), local=True)
    sc = screen.copy(); sc.apply_transform(L2W); sc.apply_transform(W2P)
    sm = pyrender.Mesh.from_trimesh(sc)
    for p in sm.primitives:              # make the screen self-lit like a real backlit panel
        p.material.emissiveFactor = [1.0, 1.0, 1.0]
        p.material.emissiveTexture = p.material.baseColorTexture
        p.material.baseColorFactor = [0.0, 0.0, 0.0, 1.0]
    s.add(sm)
    floor = trimesh.creation.box((600, 600, 2)); floor.apply_translation((0, 0, -1))
    add(s, floor, mat((0.93, 0.93, 0.94), 0.9))
    return s

def look_at(eye, target, up=(0, 1, 0)):
    eye, target, up = map(np.asarray, (eye, target, up))
    f = target - eye; f = f / np.linalg.norm(f)
    r = np.cross(f, up); r /= np.linalg.norm(r)
    u = np.cross(r, f)
    M = np.eye(4); M[:3, 0] = r; M[:3, 1] = u; M[:3, 2] = -f; M[:3, 3] = eye
    return M

CTR = np.array([0.0, 26.0, 2.0])        # pyrender coords: (x, height, toward viewer)

def render(eye, out, W=1400, H=1100, yfov=0.5):
    s = scene_base()
    s.add(pyrender.PerspectiveCamera(yfov=yfov), pose=look_at(eye, CTR))
    s.add(pyrender.DirectionalLight(color=[1, 1, 1], intensity=3.0), pose=look_at(CTR + [-120, 220, 160], CTR))
    s.add(pyrender.DirectionalLight(color=[0.9, 0.93, 1], intensity=1.3), pose=look_at(CTR + [200, 60, 120], CTR))
    s.add(pyrender.DirectionalLight(color=[1, 1, 1], intensity=0.9), pose=look_at(CTR + [0, 150, -250], CTR))
    r = pyrender.OffscreenRenderer(W, H)
    col, _ = r.render(s, flags=pyrender.RenderFlags.SHADOWS_DIRECTIONAL)
    r.delete()
    Image.fromarray(col).resize((W // 2, H // 2), Image.LANCZOS).save(out)

if __name__ == "__main__":
    out = OUT
    render(CTR + [-85, 70, 185], out + "/knob_front.png")
    render(CTR + [160, 35, 20], out + "/knob_side.png")
    render(CTR + [90, 80, -150], out + "/knob_back.png")
    print("ok")
