"""Generate the glTF boats and camera route for the sample 84 wake demo."""

import argparse
import json
import math
import struct
from collections import defaultdict
from pathlib import Path


COLOURS = [
    (.84, .045, .014), (.02, .30, .63), (.96, .91, .72), (.025, .056, .069),
    (.024, .20, .27), (.51, .21, .066), (1, .58, .035),
]

CAMERA = """EugenixCamera 1 84 4
0 -.28 .50 1.1 -78 -21 0 1
2 -.07 .34 .96 -86 -15 0 0
4 .10 .43 1.04 -96 -19 0 0
6 .23 .52 1.13 -101 -21 0 0
"""


def boat(paint):
    triangles = defaultdict(list)

    def face(material, *points):
        for i in range(1, len(points) - 1):
            triangles[material].extend((points[0], points[i], points[i + 1]))

    def loft(material, lower, upper):
        for i in range(len(upper)):
            face(material, lower[i - 1], upper[i - 1], upper[i], lower[i])
        face(material, *lower)
        face(material, *reversed(upper))

    def box(material, x, y, z, width, height, depth):
        def ring(level):
            return [(x + u * width * .5, level, z + v * depth * .5)
                    for u, v in ((-1, -1), (1, -1), (1, 1), (-1, 1))]

        loft(material, ring(y), ring(y + height))

    def hull(y, scale=1):
        outline = [(0, -.55), (.106, -.433), (.166, -.25), (.182, -.056), (.18, .28), (.155, .43),
                   (-.155, .43), (-.18, .28), (-.182, -.056), (-.166, -.25), (-.106, -.433)]
        return [(x * scale, y + (max(0, -z - .12) * .15 if y > .1 else 0), z * scale) for x, z in outline]

    loft(3, hull(0, .64), hull(.108, .91))
    loft(paint, hull(.108, .91), hull(.19))
    loft(2, hull(.19), hull(.205, 1.015))
    loft(5, hull(.205, .93), hull(.211, .93))

    # Wheelhouse, roof, mast, outboard and fenders.
    box(2, 0, .207, .04, .282, .076, .395)
    box(4, 0, .282, .042, .261, .084, .33)
    for x in (-.122, .122):
        for z in (-.117, .02, .203):
            box(2, x, .28, z, .021, .1, .021)
    box(2, 0, .369, .04, .297, .022, .39)
    box(paint, 0, .391, .04, .245, .016, .344)
    box(3, 0, .405, .1, .018, .137, .018)
    box(6, 0, .529, .1, .035, .038, .035)
    box(3, 0, .135, .467, .112, .129, .087)
    box(2, 0, .264, .467, .112, .012, .087)
    for x in (-.17, .17):
        for z in (.12, .28, -.175):
            box(3, x, .153, z, .05, .058, .081)
    return triangles


def harbor():
    """Sheltered berth facing east beside the long edge of an L-shaped quay."""
    def sample(x, z):
        if .36 <= x <= 1.77 and -1.60 <= z <= -1.22:
            return 220
        if 1.58 <= x <= 1.77 and -1.22 < z < -.57:
            return 220
        if z < -1.45 or x < -.85:
            return round(218 + 20 * math.sin(5 * x) * math.cos(8 * z))
        return 95

    pixels = bytes(sample(x / 32 - 2, z / 32 - 2) for z in range(129) for x in range(129))
    return b"P5\n129 129\n255\n" + pixels


def ledge():
    """A shallow ridge close enough to require backing out before turning."""
    pixels = bytes(255 if x / 32 - 2 <= .55 and abs(z / 32 - 1.6) <= .05 else 0
                   for z in range(129) for x in range(129))
    return b"P5\n129 129\n255\n" + pixels


def island():
    """A long, low island between the orange boat and the far waypoint."""
    def sample(x, z):
        dx = max(0, abs(x - .18) - .59)
        dz = z + .81 + .045 * math.sin(5 * x)
        distance = math.hypot(dx, dz)
        height = 1.06 - 1.65 * distance + .06 * math.sin(12 * x + 7 * z)
        return round(255 * min(1, max(.38, height)))

    pixels = bytes(sample(x / 32 - 2, z / 32 - 2) for z in range(129) for x in range(129))
    return b"P5\n129 129\n255\n" + pixels


def fleet(*, head_on=False, traffic=False, encounter=None):
    data = bytearray()
    views, accessors, meshes = [], [], []
    paints = (0, 1, 7, 8) if traffic or encounter in ("intersection", "corridor") else (0, 1)
    for paint in paints:
        primitives = []
        for material, positions in boat(paint).items():
            index = len(views)
            axes = list(zip(*positions))
            views.append(dict(buffer=0, byteOffset=len(data), byteLength=12 * len(positions)))
            accessors.append(dict(bufferView=index, componentType=5126, count=len(positions), type="VEC3",
                                  min=list(map(min, axes)), max=list(map(max, axes))))
            for point in positions:
                data.extend(struct.pack("<fff", *point))
            primitives.append(dict(attributes=dict(POSITION=index), material=material))
        meshes.append(dict(primitives=primitives))

    # Rotating the common parent moves the two hulls on opposite sides of the lake.
    nodes = [dict(mesh=0, translation=[.81, 0, 0]), dict(mesh=1, translation=[-.81, 0, 0], rotation=[0, 1, 0, 0])]
    if encounter == "crossing":
        q = math.sqrt(.5)
        nodes = [dict(mesh=0, translation=[0, 0, 3.2]),
                 dict(mesh=1, translation=[3.2, 0, 0], rotation=[0, q, 0, q])]
    elif encounter in ("head-on", "overtaking", "channel"):
        side = .55 if encounter == "channel" else 0
        nodes = [dict(mesh=0, translation=[side, 0, 2.5]), dict(mesh=1, translation=[-side, 0, -2.5])]
        if encounter != "overtaking":
            nodes[1]["rotation"] = [0, 1, 0, 0]
    elif head_on:
        for node in nodes:
            node["translation"] = [0, 0, node["translation"][0]]
    colours = COLOURS
    if traffic or encounter in ("intersection", "corridor"):
        colours = COLOURS + [(.035, .66, .32), (.99, .53, .02)]
        q = math.sqrt(.5)
    if traffic:
        # First pair head-on. The green boat crosses their course from the east.
        nodes = [dict(mesh=0, translation=[-1.1, 0, 1.55]),
                 dict(mesh=1, translation=[-1.1, 0, -1.55], rotation=[0, 1, 0, 0]),
                 dict(mesh=2, translation=[1.55, 0, 0], rotation=[0, q, 0, q]),
                 dict(mesh=3, translation=[1.55, 0, 1.55])]
    if encounter == "intersection":
        # North, west, south and eastbound boats on the starboard lanes.
        nodes = [dict(mesh=0, translation=[1.1, 0, 5]),
                 dict(mesh=1, translation=[5, 0, -1.1], rotation=[0, q, 0, q]),
                 dict(mesh=2, translation=[-1.1, 0, -5], rotation=[0, 1, 0, 0]),
                 dict(mesh=3, translation=[-5, 0, 1.1], rotation=[0, -q, 0, q])]
    if encounter == "corridor":
        # Opposing through traffic and two local crossings.
        nodes = [dict(mesh=0, translation=[-10.5, 0, 1.6], rotation=[0, -q, 0, q]),
                 dict(mesh=1, translation=[10.5, 0, -1.6], rotation=[0, q, 0, q]),
                 dict(mesh=2, translation=[8, 0, 6]),
                 dict(mesh=3, translation=[-8, 0, -6], rotation=[0, 1, 0, 0])]
    materials = [dict(doubleSided=True, pbrMetallicRoughness=dict(baseColorFactor=[*rgb, 1],
                      roughnessFactor=.28, metallicFactor=.15)) for rgb in colours]
    gltf = dict(asset=dict(version="2.0"), scene=0, scenes=[dict(nodes=list(range(len(nodes))))], nodes=nodes, meshes=meshes,
                buffers=[dict(byteLength=len(data))], bufferViews=views, accessors=accessors, materials=materials)
    description = json.dumps(gltf).encode()
    description += b" " * (-len(description) % 4)
    header = struct.pack("<4sIIII", b"glTF", 2, len(data) + len(description) + 28, len(description), 0x4e4f534a)
    return header + description + struct.pack("<II", len(data), 0x004e4942) + data


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    formation = parser.add_mutually_exclusive_group()
    formation.add_argument("--encounter", choices=("head-on", "crossing", "overtaking", "channel", "intersection", "corridor"),
                           help="Lay out powerboats for the traffic demos.")
    formation.add_argument("--traffic", action="store_true", help="Generate four boats on intersecting courses.")
    formation.add_argument("--head-on", action="store_true", help="Line up both bows for a straight collision.")
    parser.add_argument("--island", action="store_true", help="Generate the navigation demo heightmap.")
    parser.add_argument("--ledge", action="store_true", help="Generate the Hybrid A* reversing demo.")
    parser.add_argument("--harbor", action="store_true", help="Generate the automatic docking demo.")
    args = parser.parse_args()
    folder = args.folder
    folder.mkdir(parents=True, exist_ok=True)
    if args.harbor:
        (folder / "Harbor.pgm").write_bytes(harbor())
    if args.ledge:
        (folder / "Ledge.pgm").write_bytes(ledge())
    if args.island:
        (folder / "Island.pgm").write_bytes(island())
    (folder / "LakeTenders.glb").write_bytes(fleet(head_on=args.head_on, traffic=args.traffic, encounter=args.encounter))
    (folder / "LakeTenders.cam").write_text(CAMERA, encoding="ascii")
