"""Original deterministic HDR environments and metallic-roughness test geometry."""
import base64
import json
import math
import pathlib
import struct
import sys


def rgbe(rgb):
    peak = max(rgb)
    if peak < 1e-32:
        return bytes(4)
    mantissa, exponent = math.frexp(peak)
    scale = mantissa * 256 / peak
    return bytes([min(255, int(channel * scale)) for channel in rgb] + [exponent + 128])


def hdr(width, height, function, rle=True):
    encoded = bytearray(f"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y {height} +X {width}\n".encode())
    for y in range(height):
        theta = (y + .5) / height * math.pi
        scanline = []
        for x in range(width):
            phi = ((x + .5) / width - .5) * math.tau
            direction = (math.sin(theta) * math.cos(phi), math.cos(theta), math.sin(theta) * math.sin(phi))
            scanline.append(rgbe(function(direction)))
        if not rle or width < 8:
            encoded.extend(b"".join(scanline))
            continue
        encoded.extend(bytes([2, 2, width >> 8, width & 255]))
        for channel in range(4):
            for start in range(0, width, 127):
                values = bytes(pixel[channel] for pixel in scanline[start:start + 127])
                encoded.extend(bytes([len(values)]) + values)
    return bytes(encoded)


def build(root):
    root.mkdir(parents=True, exist_ok=True)
    (root / "Constant.hdr").write_bytes(hdr(32, 16, lambda d: (.5, 1, 2)))
    (root / "Flat.hdr").write_bytes(hdr(4, 2, lambda d: (.5, 1, 2), False))
    (root / "FlatWide.hdr").write_bytes(hdr(32, 16, lambda d: (.5, 1, 2), False))
    (root / "Black.hdr").write_bytes(hdr(32, 16, lambda d: (0, 0, 0)))
    (root / "Directional.hdr").write_bytes(hdr(128, 64, lambda d: (1 + .75 * d[0], .6 + .4 * d[1], .3 + .2 * d[2])))
    sun = (.4, .8, -.4472135955)

    def sky(direction):
        horizon = math.exp(-abs(direction[1]) * 5)
        glow = 18 * math.exp((sum(a * b for a, b in zip(direction, sun)) - 1) * 180)
        return (.12 + .35 * max(direction[1], 0) + .5 * horizon + glow,
                .2 + .5 * max(direction[1], 0) + .4 * horizon + glow * .8,
                .35 + .8 * max(direction[1], 0) + .3 * horizon + glow * .55)

    # Authored, not a photograph; this tests small high-radiance features.
    (root / "WinterSky.hdr").write_bytes(hdr(256, 128, sky))
    (root / "BadRatio.hdr").write_bytes(hdr(16, 16, lambda d: (1, 1, 1)))
    (root / "Excessive.hdr").write_bytes(hdr(2, 1, lambda d: (20000, 1, 1)))
    valid = (root / "Constant.hdr").read_bytes()
    for name, payload in [("Truncated.hdr", valid[:-1]), ("TruncatedFlat.hdr", (root / "Flat.hdr").read_bytes()[:-1]),
                          ("Trailing.hdr", valid + b"unexpected"), ("NotHDR.hdr", b"not an image")]:
        (root / name).write_bytes(payload)

    vertices, indices = [], []
    rings, segments = 24, 48
    for y in range(rings + 1):
        theta = y / rings * math.pi
        for x in range(segments + 1):
            phi = x / segments * math.tau
            normal = (math.sin(theta) * math.cos(phi), math.cos(theta), math.sin(theta) * math.sin(phi))
            vertices.extend((*normal, *normal, x / segments, y / rings))
    for y in range(rings):
        for x in range(segments):
            a = y * (segments + 1) + x
            indices.extend((a, a + 1, a + segments + 1, a + 1, a + segments + 2, a + segments + 1))
    vertex_bytes = struct.pack(f"<{len(vertices)}f", *vertices)
    index_bytes = struct.pack(f"<{len(indices)}I", *indices)
    binary = vertex_bytes + index_bytes
    materials, meshes, nodes = [], [], []
    for metal in range(2):
        for rough in range(5):
            index = len(materials)
            materials.append({"pbrMetallicRoughness": {"baseColorFactor": [.8, .55, .25, 1],
                             "metallicFactor": metal, "roughnessFactor": max(.045, rough / 4)}})
            meshes.append({"primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2},
                                           "indices": 3, "material": index}]})
            nodes.append({"name": f"{'Metal' if metal else 'Dielectric'}_{rough}", "mesh": index,
                          "translation": [(rough - 2) * 2.8, 1, metal * 3.5 + 10]})
    document = {"asset": {"version": "2.0", "generator": "Bellwether environment verification"},
                "buffers": [{"byteLength": len(binary), "uri": "data:application/octet-stream;base64," + base64.b64encode(binary).decode()}],
                "bufferViews": [{"buffer": 0, "byteOffset": 0, "byteLength": len(vertex_bytes), "byteStride": 32},
                                {"buffer": 0, "byteOffset": len(vertex_bytes), "byteLength": len(index_bytes)}],
                "accessors": [{"bufferView": 0, "byteOffset": 0, "componentType": 5126, "count": len(vertices) // 8,
                               "type": "VEC3", "min": [-1, -1, -1], "max": [1, 1, 1]},
                              {"bufferView": 0, "byteOffset": 12, "componentType": 5126, "count": len(vertices) // 8, "type": "VEC3"},
                              {"bufferView": 0, "byteOffset": 24, "componentType": 5126, "count": len(vertices) // 8, "type": "VEC2"},
                              {"bufferView": 1, "componentType": 5125, "count": len(indices), "type": "SCALAR"}],
                "materials": materials, "meshes": meshes, "nodes": nodes, "scenes": [{"nodes": list(range(len(nodes)))}], "scene": 0}
    (root / "Spheres.gltf").write_text(json.dumps(document, separators=(",", ":")) + "\n", encoding="utf-8")
    (root / "Fixture.json").write_text(json.dumps({"Fixture": "BellwetherEnvironment_v1"}) + "\n", encoding="utf-8")


if __name__ == "__main__":
    build(pathlib.Path(sys.argv[1]))
