"""Prepare local YZX geometry, keyed wavelength replay and iFE observation geometry."""
import argparse
import json
from pathlib import Path
import re
import struct

import numpy as np


def read_trace(path):
    # Recover full scans only. Never borrow a channel from the preceding scan.
    samples = [[] for _ in range(30)]
    frames, scan = [], []
    for line in path.read_text(encoding="utf-8-sig", errors="replace").splitlines():
        match = re.fullmatch(r"CH([02468])_S([0-5])\s*=\s*(\d+(?:\.\d+)?)", line.strip())
        if not match:
            scan = []
            continue
        ch, sensor, value = match.groups()
        index = int(ch) // 2 * 6 + int(sensor)
        value = float(value)
        samples[index].append(value)
        if index == 0:
            scan = []
        if index != len(scan):
            scan = []
            continue
        scan.append(value)
        if len(scan) == 30:
            frames.append(scan)
            scan = []
    if not frames or not all(samples):
        raise ValueError(f"Missing CH0/2/4/6/8 S0..5 scans in {path}")
    print(path.name, len(frames), "complete scans")
    return [float(np.mean(a)) for a in samples], frames


def write_mesh(path, triangles):
    # Coordinates and normals are little-endian floats per the binary STL layout.
    records = np.zeros(len(triangles), dtype=[("n", "<f4", 3), ("v", "<f4", (3, 3)), ("attr", "<u2")])
    records["v"] = triangles
    u, v = triangles[:, 1] - triangles[:, 0], triangles[:, 2] - triangles[:, 0]
    normals = np.cross(u, v)
    records["n"] = normals / np.maximum(np.linalg.norm(normals, axis=1)[:, None], 1e-15)
    with path.open("wb") as out:
        out.write(struct.pack("<80sI", b"YZX five beam | +Y film | mm", len(records)))
        records.tofile(out)


def refine_upper_tubes(triangles, intervals=6):
    # In the CAD tessellation the two long sides of a tube triangle span the
    # entire tube. Split both in equal fractions so adjacent faces stay welded.
    edges = np.linalg.norm(triangles - np.roll(triangles, -1, axis=1), axis=2)
    mask = ((edges > 500).sum(axis=1) == 2) & (triangles[:, :, 1].min(axis=1) > -45)
    selected = triangles[mask]
    apex = (edges[mask].argmin(axis=1) + 2) % 3
    row = np.arange(len(apex))
    a, b, c = [selected[row, (apex + i) % 3] for i in range(3)]
    pieces = [triangles[~mask]]
    for k in range(intervals):
        def cut(vertex, j):
            return (a * (intervals-j) + vertex * j) / intervals
        pieces.append(np.stack([cut(b,k), cut(b,k+1), cut(c,k+1)], axis=1))
        if k:
            pieces.append(np.stack([cut(b,k), cut(c,k+1), cut(c,k)], axis=1))
    return np.concatenate(pieces)


def cylinder(a, b, radius, spans, sides=12):
    """Closed rendering tube with evenly spaced stations, outward winding."""
    axis = b - a
    axis /= np.linalg.norm(axis)
    up = [0., 1., 0.] if abs(axis[1]) < .9 else [1., 0., 0.]
    u = np.cross(axis, up)
    u /= np.linalg.norm(u)
    v = np.cross(axis, u)
    angle = np.arange(sides)[:, None] * (2*np.pi / sides)
    rim = radius * (np.cos(angle)*u + np.sin(angle)*v)
    p = np.linspace(a, b, spans+1)[:, None, :] + rim
    q = np.roll(p, -1, axis=1)
    strip = np.stack([p[:-1], q[:-1], q[1:], p[1:]], axis=2).reshape(-1, 4, 3)
    return np.concatenate([strip[:, [0,1,2]], strip[:, [0,2,3]],
                           np.stack([np.tile(a,(sides,1)), q[0], p[0]], axis=1),
                           np.stack([np.tile(b,(sides,1)), p[-1], q[-1]], axis=1)])


def display_truss(parts, origin, rotation):
    # Preserve each CAD axis, length and outer radius. Use the vertical strut
    # endpoints as the joint centers and bridge the physical connector gaps.
    def xyz(point):
        return (np.asarray(point) - origin) @ rotation.T

    rods = [(xyz(p["origin"]), xyz(p["end"]), p) for p in parts if "end" in p]
    if len(rods) != 31:
        raise ValueError("Expected a single 31-member cell")
    hubs = {}
    faces = []
    for a, b, part in rods:
        if abs(a[1]-b[1]) < 700:
            continue
        faces.append(cylinder(a, b, part["outerRadius"], 4))
        middle = part["outerRadius"] == 20
        for point, joint in zip((a, b), part["nearbyFittings"]):
            center = point.copy()
            center[1] = 0. if point[1] > -380 else -760.
            hubs[joint] = center
            outer = np.array([0., 1. if center[1] == 0 else -1., 0.])
            faces.append(cylinder(center - outer*(13 if middle else 37),
                                  center + outer*14, 68 if middle else 19, 1,
                                  6 if middle else 12))
    if len(hubs) != 14:
        raise ValueError("Invalid fitting topology")
    for a, b, part in rods:
        if abs(a[1]-b[1]) >= 700:
            continue
        # Only the top rim needs fine sampling for cubic beam deflection.
        rim = part["nearbyFittings"][0] not in (4, 7) and part["nearbyFittings"][1] not in (4, 7)
        spans = (16 if rim else 6) if a[1] > -380 else 1
        faces.append(cylinder(a, b, part["outerRadius"], spans))
        for point, joint in zip((a, b), part["nearbyFittings"]):
            if joint not in (4, 7):
                faces.append(cylinder(hubs[joint], point, 12, 1, 8))
    return np.concatenate(faces)


def build_film(apothem, height, sensors, rows):
    faces, markers = [], []
    # 6 triangular sectors with identical boundary samples. Outward normal is +Y.
    for side in range(6):
        a = side * np.pi / 3
        axis = np.array([np.cos(a), 0, np.sin(a)])
        normal = np.array([np.sin(a), 0, -np.cos(a)])
        half = apothem / np.sqrt(3)
        center = np.array([0., height, 0.])

        def point(i, j, n=rows):
            return center + (normal * (apothem * i) + axis * (half * (2*j-i))) / n

        for i in range(rows):
            for j in range(i + 1):
                faces.append([point(i,j), point(i+1,j+1), point(i+1,j)])
                if j < i:
                    faces.append([point(i,j), point(i,j+1), point(i+1,j+1)])
        if side == 5:
            continue
        for x, _, _ in sensors[side]:
            # Raised location glyphs for visibility only, not the actual grating size.
            pos = center + normal * (apothem - 15) + axis * ((x / 900 - .5) * 898.89)
            markers.append(pos.tolist())
            circle = [pos + 8*(axis*np.cos(t)+normal*np.sin(t))
                      for t in np.arange(12)*np.pi/6]
            for k in range(12):
                faces.append([circle[k-1], circle[k], pos + [0, 5, 0]])
    return np.array(faces), markers


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path, help="YZX directory containing 111.docx")
    parser.add_argument("--output", type=Path, default=Path("data/Model"))
    parser.add_argument("--detailed", action="store_true",
                        help="Keep original STL bores, fittings and dense film grid")
    parser.add_argument("--height", type=float, default=15.)
    parser.add_argument("--first", type=int, choices=range(6), default=0,
                        help="CH0 edge in order 5,34,25,27,26,24")
    args = parser.parse_args()
    root, out = args.root, args.output
    out.mkdir(parents=True, exist_ok=True)
    ref = json.loads((root/"三维重构分析/YZX-reference.json").read_text(encoding="utf8"))
    parts = {p["id"]: np.array(p["origin"]) for p in ref["step"]}
    ring = [20, 1, 29, 21, 22, 23]
    x = parts[ring[(args.first+1)%6]] - parts[ring[args.first]]
    y = parts[4] - parts[7]
    x, y = x/np.linalg.norm(x), y/np.linalg.norm(y)
    z = np.cross(x, y)
    rotation = np.array([np.cross(y, z), y, z])
    origin = parts[4] - 15*y
    vertices = np.array([line.split()[1:] for line in (root/"新新单元.stl").read_bytes().splitlines()
                         if line.lstrip().startswith(b"vertex ")], dtype=float)
    vertices = (vertices - origin) @ rotation.T
    bounds = np.array([vertices.min(0), vertices.max(0)])
    if (len(vertices) != 185504*3 or not np.allclose(bounds, [[-1056,-774,-916],[1056,14,916]],atol=1)
            or not np.isfinite(args.height) or args.height <= bounds[1,1]):
        raise ValueError(f"Check STL revision, units or film clearance: {bounds}")
    case = ref["cases"]["exp1"]
    profile = {key: case[key] for key in ("sensorPos","sectionX","beta")}
    film, markers = build_film(897.927, args.height, case["sensorPos"],
                               44 if args.detailed else 24)
    truss = (refine_upper_tubes(vertices.reshape(-1,3,3)) if args.detailed
             else display_truss(ref["step"], origin, rotation))
    if not np.allclose([truss.min((0,1)), truss.max((0,1))], bounds, atol=1):
        raise ValueError("Display truss and STL bounds disagree")
    mesh = np.concatenate([truss, film])
    write_mesh(out/"YZX5.stl", mesh)
    trace = root/"final/应变处理"
    baseline, _ = read_trace(trace/"00.txt")
    frames = []
    for file in ("01", "02", "03"):
        _, block = read_trace(trace/(file+".txt"))
        frames.extend(block)
    profile.update(meshDetail="detailed" if args.detailed else "display",
                   version=1, referenceNm=baseline, first=args.first,
                   cadOrigin=origin.tolist(), cadAxes=rotation.tolist(), markers=markers,
                   bounds=[mesh.min((0,1)).tolist(), mesh.max((0,1)).tolist()])
    for name, content in [("YZX5.json",profile), ("YZX5.replay.json",frames)]:
        (out/name).write_text(json.dumps(content,allow_nan=False),encoding="utf8")
    print(out, len(mesh), "triangles,",len(frames),"replay frames")


if __name__ == "__main__":
    main()
