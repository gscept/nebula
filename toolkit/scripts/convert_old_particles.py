#!/usr/bin/env python3
#-------------------------------------------------------------------------------
#   convert_old_particles.py
#
#   Converts old Nebula particle effects into .napar work files, with a .namat
#   material per emitter.
#
#   Reads:
#     - Nebula Trifid / N3 model .attributes XML with <Particles> nodes
#     - the previous editor's JSON .par, with its .sur materials next to it
#
#   The work files are written as JSON and compiled with flatc against
#   toolkit/toolkitutil/flatbuffers/particle.fbs and material.fbs.
#
#   Images the materials use are copied to work/source/<folder>, so import and
#   package them afterwards:
#     assetbatcher -import_mode images -dir <folder>
#     assetbatcher -dir <folder>
#
#   Usage:
#     convert_old_particles.py <files or folders> --folder oldfx
#         [--project <project dir>] [--flatc <path>]
#
#   Every curve without amplitude is checked against the old envelope.
#
#   (C) 2026 Individual contributors, see AUTHORS file
#-------------------------------------------------------------------------------
import argparse
import json
import math
import os
import re
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
from pathlib import Path

SCRIPT_DIR = Path(__file__).resolve().parent
NEBULA_DIR = SCRIPT_DIR.parents[1]                      # .../nebula/nebula
ROOT_DIR = NEBULA_DIR.parent                            # .../nebula
FLATBUFFER_INCLUDE = NEBULA_DIR / "syswork" / "data" / "flatbuffer"
PARTICLE_SCHEMA = NEBULA_DIR / "toolkit" / "toolkitutil" / "flatbuffers" / "particle.fbs"
MATERIAL_SCHEMA = NEBULA_DIR / "toolkit" / "toolkitutil" / "flatbuffers" / "material.fbs"
DEFAULT_PROJECT = ROOT_DIR / "nebula-demo"
DEFAULT_FLATC = ROOT_DIR / "fips-flatbuffers" / "tools" / "linux" / "flatc"

# templates kept as they are, anything else becomes ParticleUnlit
PARTICLE_TEMPLATES = {"ParticleUnlit", "ParticleUnlitAdditive", "ParticleUnlitBlendAdd", "ParticleLit"}
# old texture slot -> new one
TEXTURE_SLOTS = {"DiffuseMap": "AlbedoMap", "AlbedoMap": "AlbedoMap", "NormalMap": "NormalMap"}
IMAGE_EXTENSIONS = ["dds", "tga", "png", "psd", "jpg", "jpeg"]
# what the batcher's image import reads, others are converted to png
IMPORTABLE_EXTENSIONS = {".dds", ".tga", ".png", ".jpg", ".jpeg", ".tif", ".tiff"}

# old curves sampled over the emitter's duration, and over a particle's life
EMITTER_TIME_CURVES = ["EmissionFrequency", "LifeTime", "StartVelocity", "SpreadMin", "SpreadMax"]
PARTICLE_LIFE_CURVES = ["Red", "Green", "Blue", "Alpha", "Size", "AirResistance", "VelocityFactor",
                        "Mass", "TimeManipulator", "RotationVelocity"]

AMPLITUDE_KEYS = 32
CHECK_POINTS = 100
CHECK_TOLERANCE = 1e-4


#-------------------------------------------------------------------------------
class Envelope:
    """The old EnvelopeCurve: piecewise linear through four values at 0, pos0, pos1 and 1,
    plus a sine or cosine of t*2pi*frequency times the amplitude."""

    def __init__(self, values=(0.0, 0.0, 0.0, 0.0), pos0=0.33, pos1=0.66, freq=0.0, amp=0.0, func=0, limits=(0.0, 1.0)):
        self.values = [float(v) for v in values]
        self.pos0 = float(pos0)
        self.pos1 = float(pos1)
        self.freq = float(freq)
        self.amp = float(amp)
        self.func = int(func)
        self.limits = [float(v) for v in limits]

    @staticmethod
    def lerp(a, b, s):
        return a + (b - a) * s

    def sample(self, t):
        """Same as EnvelopeCurve::Sample()."""
        t = min(max(t, 0.0), 1.0)
        v = self.values
        if t < self.pos0:
            value = self.lerp(v[0], v[1], t / self.pos0)
        elif t < self.pos1:
            value = self.lerp(v[1], v[2], (t - self.pos0) / (self.pos1 - self.pos0))
        else:
            span = 1.0 - self.pos1
            value = self.lerp(v[2], v[3], (t - self.pos1) / span) if span > 0.0 else v[3]
        if self.amp > 0.0:
            if self.func == 0:
                value += math.sin(t * 2.0 * math.pi * self.freq) * self.amp
            else:
                value += math.cos(t * 2.0 * math.pi * self.freq) * self.amp
        return value

    def has_amplitude(self):
        return self.amp > 0.0

    def samples(self, n=1001):
        return [self.sample(i / (n - 1)) for i in range(n)]

    def average(self):
        s = self.samples()
        # trapezoid rule
        return (sum(s) - 0.5 * (s[0] + s[-1])) / (len(s) - 1)

    def minimum(self):
        return min(self.samples()) if self.has_amplitude() else min(self.values)

    def maximum(self):
        return max(self.samples()) if self.has_amplitude() else max(self.values)

    def is_constant(self, value=None):
        s = self.samples(101)
        lo, hi = min(s), max(s)
        if hi - lo > 1e-6:
            return False
        return value is None or abs(lo - value) <= 1e-6

    def keys(self, scale=1.0, clamp=None):
        """The curve as linear keys. Without amplitude four keys are exact,
        with amplitude it is sampled into AMPLITUDE_KEYS keys."""
        if self.has_amplitude() or clamp is not None:
            points = [(i / (AMPLITUDE_KEYS - 1), self.sample(i / (AMPLITUDE_KEYS - 1))) for i in range(AMPLITUDE_KEYS)]
        else:
            v = self.values
            p0 = min(max(self.pos0, 0.0), 1.0)
            p1 = min(max(self.pos1, p0), 1.0)
            points = [(0.0, v[0]), (p0, v[1]), (p1, v[2]), (1.0, v[3])]
            # keys at the same time make a step, which the runtime handles; only at 0, where
            # the first key wins, the later one has to replace it
            while len(points) > 1 and points[1][0] <= 1e-7:
                points = [(0.0, points[1][1])] + points[2:]
        out = []
        for t, value in points:
            value *= scale
            if clamp is not None:
                value = min(max(value, clamp[0]), clamp[1])
            out.append({"time": round(t, 6), "value": value, "in_tangent": 0.0, "out_tangent": 0.0, "interp": "Linear"})
        return out

    def describe(self):
        return "[%s] pos %g/%g freq %g amp %g func %d" % (
            ", ".join("%g" % v for v in self.values), self.pos0, self.pos1, self.freq, self.amp, self.func)


def evaluate_curve(keys, t, default=1.0):
    """Same as EvaluateCurve() in render/particles/emitterdesc.cc, for linear and constant keys."""
    if not keys:
        return default
    if t <= keys[0]["time"]:
        return keys[0]["value"]
    if t >= keys[-1]["time"]:
        return keys[-1]["value"]
    i = 0
    while keys[i + 1]["time"] < t:
        i += 1
    a, b = keys[i], keys[i + 1]
    span = b["time"] - a["time"]
    if span <= 1e-6:
        return b["value"]
    s = (t - a["time"]) / span
    if a["interp"] == "Constant":
        return a["value"]
    return a["value"] + (b["value"] - a["value"]) * s


def check_curve(envelope, keys, scale=1.0):
    """The largest difference between the old envelope and the new keys at CHECK_POINTS points."""
    worst = 0.0
    for i in range(CHECK_POINTS):
        t = i / (CHECK_POINTS - 1)
        worst = max(worst, abs(envelope.sample(t) * scale - evaluate_curve(keys, t)))
    return worst


#-------------------------------------------------------------------------------
class OldEmitter:
    """An old emitter, read from either format."""

    def __init__(self, name):
        self.name = name
        self.curves = {}
        self.floats = {}
        self.bools = {}
        self.ints = {}
        self.wind = [0.0, 0.0, 0.0]
        self.mesh = ""
        self.translation = [0.0, 0.0, 0.0]
        self.rotation = [0.0, 0.0, 0.0, 1.0]
        self.material_template = None
        self.textures = []              # (slot, value)
        self.dropped_material_params = []

    def curve(self, name):
        return self.curves.get(name, Envelope())

    def f(self, name, default=0.0):
        return float(self.floats.get(name, default))

    def b(self, name, default=False):
        return bool(self.bools.get(name, default))

    def i(self, name, default=0):
        return int(self.ints.get(name, default))


def parse_bool(text):
    return str(text).strip().lower() in ("true", "1", "yes")


def parse_floats(text):
    return [float(x) for x in str(text).split(",") if x.strip() != ""]


def read_attributes(path, notes):
    """Nebula Trifid / N3 model attributes."""
    root = ET.parse(path).getroot()
    states = {}
    for node in root.iter("ModelNode"):
        textures = []
        tex_node = node.find("Textures")
        if tex_node is not None:
            for tex in tex_node.findall("Texture"):
                textures.append((tex.get("name"), tex.get("value")))
        dropped = [v.get("name") for v in node.iter("Variable")]
        material = node.get("material") or ""
        if tex_node is None and material.startswith("sur:"):
            # the later layout keeps the textures in a .sur
            states[node.get("name")] = resolve_material(material, path, notes)
        else:
            states[node.get("name")] = (material, textures, dropped)

    emitters = []
    for particle in root.iter("Particle"):
        full_name = particle.get("name")
        em = OldEmitter(full_name.split("/")[-1])
        em.mesh = particle.get("mesh") or ""
        for child in particle:
            if child.tag == "Values":
                for key, value in child.attrib.items():
                    if key == "WindDirection":
                        em.wind = (parse_floats(value) + [0.0, 0.0, 0.0])[:3]
                    elif value.strip().lower() in ("true", "false"):
                        em.bools[key] = parse_bool(value)
                    elif key in ("AnimPhases", "StretchDetail"):
                        em.ints[key] = int(float(value))
                    else:
                        em.floats[key] = float(value)
            elif child.get("Values") is not None:
                values = (parse_floats(child.get("Values")) + [0.0] * 4)[:4]
                em.curves[child.tag] = Envelope(
                    values,
                    child.get("Pos0", 0.33), child.get("Pos1", 0.66),
                    child.get("Frequency", 0.0), child.get("Amplitude", 0.0),
                    child.get("Function", 0),
                    (parse_floats(child.get("Limits", "0,1")) + [0.0, 1.0])[:2])
        if full_name in states:
            em.material_template, em.textures, em.dropped_material_params = states[full_name]
        emitters.append(em)
    return emitters


def read_surface(path):
    """An old .sur material: <Surface template> with <Params><Name value/></Params>,
    or with <Param name value/>."""
    root = ET.parse(path).getroot()
    surface = root.find("Surface") if root.tag != "Surface" else root
    template = surface.get("template")
    textures, dropped = [], []
    params = surface.find("Params")
    entries = [(p.tag, p.get("value", "")) for p in params] if params is not None else []
    entries += [(p.get("name"), p.get("value", "")) for p in surface.findall("Param")]
    for name, value in entries:
        if value.startswith("tex:"):
            textures.append((name, value))
        else:
            dropped.append(name)
    return template, textures, dropped


def find_old_root(path):
    """The old project: the first folder up from the file that has work/."""
    for parent in Path(path).resolve().parents:
        if (parent / "work").is_dir():
            return parent
    return None


def resolve_material(material, path, notes):
    """An old material reference: a bare template, or a sur:<folder>/<name> next to the
    file or under the old project's work/assets. Returns template, textures, dropped params."""
    if ":" not in material:
        # a bare template, without textures
        return material, [], []
    resource = re.sub(r"\.sur$", "", material.split(":", 1)[1], flags=re.I)
    stem = Path(resource).name
    candidates = [Path(path).parent / (stem + ".sur")]
    old_root = find_old_root(path)
    if old_root is not None:
        candidates.append(old_root / "work" / "assets" / (resource + ".sur"))
    for sur in candidates:
        if sur.is_file():
            return read_surface(sur)
    # guess the albedo from an image of the material's name next to the file
    images = [f for f in sorted(Path(path).parent.iterdir())
              if f.stem.lower() == stem.lower() and f.suffix.lower()[1:] in IMAGE_EXTENSIONS]
    if images:
        notes.append("material %s not found, guessed the albedo %s next to the file" % (material, images[0].name))
        return None, [("AlbedoMap", "file:" + str(images[0]))], []
    notes.append("material %s not found" % material)
    return None, [], []


def read_editor_par(path, notes):
    """The previous editor's JSON .par."""
    data = json.loads(Path(path).read_text())
    emitters = []
    for e in data.get("emitters", []):
        em = OldEmitter(e.get("name", "emitter"))
        em.mesh = e.get("mesh", "") or ""
        em.floats = dict(e.get("floats", {}))
        em.bools = dict(e.get("bools", {}))
        em.ints = dict(e.get("ints", {}))
        em.wind = (list(e.get("vecs", {}).get("WindDirection", [0, 0, 0])) + [0.0, 0.0, 0.0])[:3]
        for name, c in e.get("curves", {}).items():
            c = list(c) + [0.0] * (11 - len(c))
            em.curves[name] = Envelope(c[0:4], c[6], c[7], c[8], c[9], c[10], c[4:6])
        transform = e.get("transform")
        if transform and len(transform) == 16:
            em.translation = [float(transform[12]), float(transform[13]), float(transform[14])]
            em.rotation = matrix_to_quat(transform)
        material = e.get("material", "")
        if material:
            em.material_template, em.textures, em.dropped_material_params = resolve_material(material, path, notes)
        emitters.append(em)
    return emitters


def matrix_to_quat(m):
    """The rotation of a row major 4x4 matrix (Nebula's layout: rows are the axes)."""
    r = [[m[0], m[1], m[2]], [m[4], m[5], m[6]], [m[8], m[9], m[10]]]
    for row in r:
        length = math.sqrt(sum(x * x for x in row)) or 1.0
        for k in range(3):
            row[k] /= length
    # rows are the axes, so the rotation matrix is the transpose
    a = [[r[0][0], r[1][0], r[2][0]], [r[0][1], r[1][1], r[2][1]], [r[0][2], r[1][2], r[2][2]]]
    trace = a[0][0] + a[1][1] + a[2][2]
    if trace > 0:
        s = math.sqrt(trace + 1.0) * 2
        return [(a[2][1] - a[1][2]) / s, (a[0][2] - a[2][0]) / s, (a[1][0] - a[0][1]) / s, 0.25 * s]
    if a[0][0] > a[1][1] and a[0][0] > a[2][2]:
        s = math.sqrt(1.0 + a[0][0] - a[1][1] - a[2][2]) * 2
        return [0.25 * s, (a[0][1] + a[1][0]) / s, (a[0][2] + a[2][0]) / s, (a[2][1] - a[1][2]) / s]
    if a[1][1] > a[2][2]:
        s = math.sqrt(1.0 + a[1][1] - a[0][0] - a[2][2]) * 2
        return [(a[0][1] + a[1][0]) / s, 0.25 * s, (a[1][2] + a[2][1]) / s, (a[0][2] - a[2][0]) / s]
    s = math.sqrt(1.0 + a[2][2] - a[0][0] - a[1][1]) * 2
    return [(a[0][2] + a[2][0]) / s, (a[1][2] + a[2][1]) / s, 0.25 * s, (a[1][0] - a[0][1]) / s]


#-------------------------------------------------------------------------------
def vec2(x, y):
    return {"x": x, "y": y}


def vec3(v):
    return {"x": float(v[0]), "y": float(v[1]), "z": float(v[2])}


def vec4(v):
    return {"x": float(v[0]), "y": float(v[1]), "z": float(v[2]), "w": float(v[3])}


def frange(a, b):
    return {"min": float(min(a, b)), "max": float(max(a, b))}


def sanitize(name):
    return re.sub(r"[^A-Za-z0-9_]+", "_", name).strip("_") or "emitter"


class Converter:

    def __init__(self, project, folder, flatc):
        self.project = Path(project).resolve()
        self.folder = folder
        self.flatc = str(flatc)
        self.out_dir = self.project / "work" / "assets" / folder
        self.source_dir = self.project / "work" / "source" / folder
        self.copied = {}            # source image -> URN
        self.used_names = set()     # effect names in this run, lower case
        self.check_failures = []
        self.check_count = 0

    # --- textures -------------------------------------------------------------
    def find_image(self, root, folder, name):
        for base in ("textures", "assets"):
            d = root / "work" / base / folder
            if not d.is_dir():
                continue
            for ext in IMAGE_EXTENSIONS:
                for candidate in d.iterdir():
                    if candidate.is_file() and candidate.name.lower() == ("%s.%s" % (name, ext)).lower():
                        return candidate
        return None

    def copy_image(self, source, notes):
        """Copies an image into work/source/<folder>, where the batcher imports images from,
        and returns the URN of the texture the import makes."""
        source = source.resolve()
        if source in self.copied:
            return self.copied[source]
        ext = source.suffix.lower()
        if ext in IMPORTABLE_EXTENSIONS:
            data = source.read_bytes()
        else:
            # the importer can't read it, convert it to png
            try:
                import io
                from PIL import Image
                buffer = io.BytesIO()
                Image.open(source).save(buffer, "PNG")
                data, ext = buffer.getvalue(), ".png"
                notes.append("converted %s to png" % source.name)
            except Exception as ex:
                notes.append("can't convert %s (%s), using system:white:tex" % (source, ex))
                return "system:white:tex"
        self.source_dir.mkdir(parents=True, exist_ok=True)
        stem = sanitize(source.stem)
        target = self.source_dir / (stem + ext)
        n = 2
        # another image of the same name gets a number, the same image is used again
        while target.exists() and target.read_bytes() != data:
            target = self.source_dir / ("%s_%d%s" % (stem, n, ext))
            n += 1
        if not target.exists():
            target.write_bytes(data)
            notes.append("copied %s to %s" % (source, target.relative_to(self.project)))
        urn = "%s:%s:tex" % (self.folder, target.stem)
        self.copied[source] = urn
        return urn

    def resolve_texture(self, value, old_root, notes):
        if value.startswith("file:"):
            return self.copy_image(Path(value[5:]), notes)
        resource = value.split(":", 1)[1] if value.startswith("tex:") else value
        resource = re.sub(r"\.(dds|tga|png|psd|jpg|jpeg)$", "", resource, flags=re.I)
        if "/" not in resource:
            notes.append("texture %s has no folder, using system:white:tex" % value)
            return "system:white:tex"
        folder, name = resource.split("/", 1)
        if (self.project / "export" / "textures" / folder / (name + ".dds")).exists():
            return "%s:%s:tex" % (folder, name)
        source = self.find_image(old_root, folder, name) if old_root else None
        if source is None:
            # an earlier conversion may have brought an image of that name into the folder
            stem = sanitize(Path(name).name)
            if self.source_dir.is_dir():
                for f in sorted(self.source_dir.iterdir()):
                    if f.stem.lower() == stem.lower() and f.suffix.lower() in IMPORTABLE_EXTENSIONS:
                        notes.append("texture %s not in the old project, using %s already in %s"
                                     % (value, f.name, f.parent.relative_to(self.project)))
                        return "%s:%s:tex" % (self.folder, f.stem)
            notes.append("texture %s not found, using system:white:tex" % value)
            return "system:white:tex"
        return self.copy_image(source, notes)

    # --- materials --------------------------------------------------------------
    def write_material(self, name, em, old_root, notes):
        template = em.material_template
        if template not in PARTICLE_TEMPLATES:
            notes.append("material template %s becomes ParticleUnlit" % (template or "(none)"))
            template = "ParticleUnlit"
        value_names, values = [], []
        for slot, value in em.textures:
            new_slot = TEXTURE_SLOTS.get(slot)
            if new_slot is None:
                notes.append("material: texture %s dropped" % slot)
                continue
            if new_slot in value_names:
                continue
            value_names.append(new_slot)
            values.append(self.resolve_texture(value, old_root, notes))
        if em.dropped_material_params:
            notes.append("material: dropped %s" % ", ".join(em.dropped_material_params))
        if "AlbedoMap" not in value_names:
            value_names.insert(0, "AlbedoMap")
            values.insert(0, "system:white:tex")
            notes.append("material has no albedo texture, using system:white:tex")
        self.compile({"template_name": template, "value_names": value_names, "values": values},
                     MATERIAL_SCHEMA, name)
        return "%s:%s:mat" % (self.folder, name)

    # --- flatc ------------------------------------------------------------------
    def compile(self, data, schema, name):
        self.out_dir.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="oldparticles") as tmp:
            json_path = Path(tmp) / (name + ".json")
            json_path.write_text(json.dumps(data, indent=1))
            result = subprocess.run([self.flatc, "--binary", "-I", str(FLATBUFFER_INCLUDE), "-o", str(self.out_dir),
                                     str(schema), str(json_path)], capture_output=True, text=True)
            if result.returncode != 0:
                raise RuntimeError("flatc failed for %s:\n%s%s" % (name, result.stdout, result.stderr))

    # --- curves -----------------------------------------------------------------
    def curve_keys(self, em, curve_name, label, scale=1.0, clamp=None):
        envelope = em.curve(curve_name)
        keys = envelope.keys(scale, clamp)
        if not envelope.has_amplitude() and clamp is None:
            self.check_count += 1
            error = check_curve(envelope, keys, scale)
            if error > CHECK_TOLERANCE:
                self.check_failures.append("%s.%s: %g" % (em.name, curve_name, error))
        return {"keys": keys}

    # --- emitters ---------------------------------------------------------------
    def convert_emitter(self, effect, em, old_root, notes):
        n = []                          # notes for this emitter
        e = {"name": em.name,
             "translation": vec3(em.translation),
             "rotation": vec4(em.rotation)}
        emitter_name = sanitize(em.name)
        e["material"] = self.write_material("%s_%s" % (effect, emitter_name), em, old_root, n)

        # timing
        e["duration"] = em.f("EmissionDuration", 1.0)
        e["looping"] = em.b("Looping", True)
        e["start_delay"] = em.f("StartDelay")
        e["prewarm"] = em.f("PrecalcTime")

        # spawn
        e["spawn_rate"] = self.curve_keys(em, "EmissionFrequency", "spawn_rate")

        # shape: the old default emitter mesh is a point emitting along +y
        e["shape"] = "Point"
        e["shape_size"] = vec3([0, 0, 0])
        if em.mesh:
            n.append("emitter mesh %s dropped, emits from a point along +y" % em.mesh)

        # lifetime
        life = em.curve("LifeTime")
        e["lifetime"] = frange(life.minimum(), life.maximum())
        if not life.is_constant():
            n.append("LifeTime varies over the emitter's time %s, written as a range" % life.describe())
        if life.minimum() < 1.0:
            n.append("LifeTime under 1s: the old runtime did not age such particles")

        # size: the old size was a half extent, times 1 - rand * SizeRandomize
        sr = em.f("SizeRandomize")
        e["size"] = {"min": vec2(min(1.0 - sr, 1.0), min(1.0 - sr, 1.0)), "max": vec2(max(1.0 - sr, 1.0), max(1.0 - sr, 1.0))}
        e["uniform_size"] = True
        e["size_x_over_life"] = self.curve_keys(em, "Size", "size_x_over_life", scale=2.0)

        # rotation: start in radians, the rate in radians per second sampled over the particle's life
        rot_min, rot_max = math.degrees(em.f("StartRotationMin")), math.degrees(em.f("StartRotationMax"))
        if abs(rot_max - rot_min) >= 360.0:
            # more than a full turn is any angle
            n.append("StartRotation %g..%g rad covers a full turn, written as 0..360 deg" % (em.f("StartRotationMin"), em.f("StartRotationMax")))
            rot_min, rot_max = 0.0, 360.0
        e["rotation_start"] = frange(rot_min, rot_max)
        rotvel = em.curve("RotationVelocity")
        peak = max(abs(rotvel.minimum()), abs(rotvel.maximum()))
        if peak > 0.0:
            rr = em.f("RotationRandomize")
            deg = math.degrees(peak)
            if em.b("RandomizeRotation"):
                e["rotation_rate"] = frange(-deg, deg)
                n.append("RandomizeRotation (a random sign) written as a rate range of -%g..%g deg/s" % (deg, deg))
            else:
                e["rotation_rate"] = frange(deg * (1.0 - rr), deg)
            if rotvel.is_constant():
                pass
            else:
                e["rotation_rate_over_life"] = self.curve_keys(em, "RotationVelocity", "rotation_rate_over_life", scale=1.0 / peak)
        else:
            e["rotation_rate"] = frange(0.0, 0.0)

        e["mass"] = frange(1.0, 1.0)
        e["color"] = {"min": vec4([1, 1, 1, 1]), "max": vec4([1, 1, 1, 1])}

        # velocity
        vr = em.f("VelocityRandomize")
        sv = em.curve("StartVelocity")
        candidates = [sv.minimum(), sv.maximum(), sv.minimum() * (1.0 - vr), sv.maximum() * (1.0 - vr)]
        e["velocity_mode"] = "Normal"
        e["speed"] = frange(min(candidates), max(candidates))
        if vr > 1.0:
            n.append("VelocityRandomize %g > 1 gives negative speeds" % vr)
        if not sv.is_constant():
            n.append("StartVelocity varies over the emitter's time, written as a range")
        smin, smax = em.curve("SpreadMin"), em.curve("SpreadMax")
        e["spread"] = frange(smin.average(), smax.average())
        if not smin.is_constant() or not smax.is_constant():
            n.append("Spread varies over the emitter's time, written as the averages %.4g..%.4g deg" % (smin.average(), smax.average()))

        # forces: the old acceleration was (wind * AirResistance + gravity) * Mass, over the particle's life
        mass = em.curve("Mass")
        air = em.curve("AirResistance")
        ms, airs = mass.samples(), air.samples()
        avg_mass = mass.average()
        avg_air_mass = (sum(a * m for a, m in zip(airs, ms)) - 0.5 * (airs[0] * ms[0] + airs[-1] * ms[-1])) / (len(ms) - 1)
        g = em.f("Gravity")
        gravity = [em.wind[0] * avg_air_mass, g * avg_mass + em.wind[1] * avg_air_mass, em.wind[2] * avg_air_mass]
        e["gravity"] = vec3(gravity)
        if not mass.is_constant() or (any(em.wind) and not air.is_constant()):
            n.append("Mass/AirResistance vary over life, gravity uses their averages")

        # over life
        clamp_alpha = any(s < 0.0 or s > 1.0 for s in em.curve("Alpha").samples(101))
        for channel in ("Red", "Green", "Blue"):
            e[channel.lower() + "_over_life"] = self.curve_keys(em, channel, channel.lower() + "_over_life")
        e["alpha_over_life"] = self.curve_keys(em, "Alpha", "alpha_over_life", clamp=(0.0, 1.0) if clamp_alpha else None)
        if clamp_alpha:
            n.append("Alpha leaves 0..1, sampled into %d clamped keys" % AMPLITUDE_KEYS)
        e["velocity_over_life"] = self.curve_keys(em, "VelocityFactor", "velocity_over_life")

        # rendering
        if em.b("StretchToStart") or em.f("ParticleStretch") > 0.0:
            e["facing"] = "Velocity"
            if em.f("ParticleStretch") > 0.0:
                e["stretch"] = em.f("ParticleStretch")
            if em.b("StretchToStart"):
                stretch = e["lifetime"]["max"] * 0.5 if em.f("ParticleStretch") <= 0.0 else em.f("ParticleStretch")
                e["stretch"] = stretch
                n.append("StretchToStart written as a velocity stretch of %g s" % stretch)
        elif em.b("Billboard", True):
            e["facing"] = "Camera"
        else:
            e["facing"] = "Axis"
            e["facing_axis"] = vec3([0, 1, 0])
        e["view_angle_fade"] = em.b("ViewAngleFade")
        e["render_oldest_first"] = em.b("RenderOldestFirst", True)

        tiles = int(min(max(em.f("TextureTile"), 1.0), 16.0))
        phases = em.i("AnimPhases", 1)
        e["subuv_mode"] = "Random"
        if tiles > 1:
            e["subuv_rows"] = tiles
        if phases > 1:
            e["subuv_columns"] = phases
            e["subuv_mode"] = "FramesPerSecond"
            e["subuv_fps"] = em.f("PhasesPerSecond")
            if tiles > 1:
                n.append("TextureTile %d rows played by frames per second, not picked at random" % tiles)

        # dropped
        tm = em.curve("TimeManipulator")
        if not tm.is_constant(0.0) and not tm.is_constant(1.0):
            n.append("TimeManipulator %s dropped" % tm.describe())
        if em.f("ActivityDistance"):
            n.append("ActivityDistance %g dropped" % em.f("ActivityDistance"))
        if em.i("StretchDetail"):
            n.append("StretchDetail %d dropped" % em.i("StretchDetail"))
        for name, c in em.curves.items():
            if name not in EMITTER_TIME_CURVES + PARTICLE_LIFE_CURVES and not c.is_constant(0.0):
                n.append("curve %s dropped" % name)
        for name, c in em.curves.items():
            if c.has_amplitude():
                n.append("%s has amplitude, sampled into %d keys" % (name, AMPLITUDE_KEYS))

        notes.extend("%s: %s" % (em.name, x) for x in n)
        return {"emitter": e, "enabled": True}

    # --- effects ----------------------------------------------------------------
    def existing_source(self, name):
        """The source an effect of this name (in any case) already in the folder was converted
        from, "" when it has none, None when there is no such effect."""
        if not self.out_dir.is_dir():
            return None
        for f in self.out_dir.iterdir():
            if f.suffix == ".napar" and f.stem.lower() == name.lower():
                with tempfile.TemporaryDirectory(prefix="oldparticles") as tmp:
                    result = subprocess.run([self.flatc, "--json", "--strict-json", "--raw-binary", "-o", tmp,
                                             "-I", str(FLATBUFFER_INCLUDE), str(PARTICLE_SCHEMA), "--", str(f)],
                                            capture_output=True, text=True)
                    decoded = Path(tmp) / (f.stem + ".json")
                    if result.returncode != 0 or not decoded.exists():
                        return ""
                    return json.loads(decoded.read_text()).get("source", "")
        return None

    def effect_name(self, path, old_root):
        """The file's name, unless this run or an earlier one used it for another source:
        then with the old project's name."""
        def taken(candidate):
            if candidate.lower() in self.used_names:
                return True
            source = self.existing_source(candidate)
            return source is not None and source != str(path)

        name = sanitize(Path(path).stem)
        if taken(name):
            suffix = sanitize(old_root.name if old_root else Path(path).parent.name)
            candidate = "%s_%s" % (name, suffix)
            n = 2
            while taken(candidate):
                candidate = "%s_%s%d" % (name, suffix, n)
                n += 1
            name = candidate
        self.used_names.add(name.lower())
        return name

    def convert(self, path):
        path = Path(path).resolve()
        notes = []
        if path.suffix.lower() == ".attributes":
            emitters = read_attributes(path, notes)
        else:
            emitters = read_editor_par(path, notes)
        old_root = find_old_root(path)
        if not emitters:
            print("%s: no particle emitters, skipped" % path)
            return None
        name = self.effect_name(path, old_root)
        work = {"emitters": [self.convert_emitter(name, em, old_root, notes) for em in emitters],
                "source": str(path)}
        self.compile(work, PARTICLE_SCHEMA, name)
        print("%s -> %s:%s:par (%d emitter%s)" % (path, self.folder, name, len(emitters), "" if len(emitters) == 1 else "s"))
        for note in notes:
            print("    " + note)
        return name


#-------------------------------------------------------------------------------
def is_editor_par(path):
    try:
        with open(path, "rb") as f:
            head = f.read(64).lstrip()
        return head.startswith(b"{")
    except OSError:
        return False


def collect(inputs):
    files = []
    for item in inputs:
        p = Path(item)
        if p.is_dir():
            for f in sorted(p.rglob("*")):
                if f.suffix.lower() == ".attributes" or (f.suffix.lower() == ".par" and is_editor_par(f)):
                    files.append(f)
        elif p.is_file():
            files.append(p)
        else:
            print("warning: %s not found" % item, file=sys.stderr)
    return files


def main():
    parser = argparse.ArgumentParser(description="Convert old Nebula particle effects into .napar work files")
    parser.add_argument("inputs", nargs="+", help=".attributes or JSON .par files, or folders with them")
    parser.add_argument("--project", default=str(DEFAULT_PROJECT), help="the project directory")
    parser.add_argument("--folder", required=True, help="asset folder under work/assets")
    parser.add_argument("--flatc", default=str(DEFAULT_FLATC), help="the flatc executable")
    args = parser.parse_args()

    converter = Converter(args.project, args.folder, args.flatc)
    converted = 0
    for f in collect(args.inputs):
        try:
            if converter.convert(f):
                converted += 1
        except Exception as ex:
            print("%s: failed: %s" % (f, ex), file=sys.stderr)

    print("converted %d effect%s into %s" % (converted, "" if converted == 1 else "s", converter.out_dir))
    if converter.check_failures:
        print("self-check FAILED for %d of %d curves:" % (len(converter.check_failures), converter.check_count))
        for failure in converter.check_failures:
            print("    " + failure)
        return 1
    print("self-check: %d curves without amplitude match the old envelopes at %d points within %g"
          % (converter.check_count, CHECK_POINTS, CHECK_TOLERANCE))
    return 0


if __name__ == "__main__":
    sys.exit(main())
