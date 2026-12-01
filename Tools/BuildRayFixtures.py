"""An original floor and off-camera emissive wall for real geometry GI proof."""
import base64
import copy
import json
import math
import pathlib
import struct
import sys
import zlib


def build(root):
    root.mkdir(parents=True, exist_ok=True)
    right = (34 / math.hypot(34, 22), 0, -22 / math.hypot(34, 22))
    forward = (-right[2], 0, right[0])
    floor = [(-4, 0, -4), (4, 0, -4), (4, 0, 4), (-4, 0, 4)]
    wall = [tuple(right[i] * 9 + forward[i] * side + (height if i == 1 else 0) for i in range(3))
            for side, height in [(-9, 0), (9, 0), (9, 14), (-9, 14)]]
    positions = floor + wall
    normals = [(0, 1, 0)] * 4 + [tuple(-value for value in right)] * 4
    vertices = b"".join(struct.pack("<8f", *position, *normal, 0, 0) for position, normal in zip(positions, normals))
    indices = struct.pack("<12I", 0, 2, 1, 0, 3, 2, 4, 5, 6, 4, 6, 7)
    binary = vertices + indices
    document = {"asset": {"version": "2.0", "generator": "Bellwether offscreen triangle-ray GI fixture"},
                "buffers": [{"byteLength": len(binary), "uri": "data:application/octet-stream;base64," + base64.b64encode(binary).decode()}],
                "bufferViews": [{"buffer": 0, "byteLength": len(vertices), "byteStride": 32},
                                {"buffer": 0, "byteOffset": len(vertices), "byteLength": len(indices)}],
                "accessors": [{"bufferView": 0, "componentType": 5126, "count": 8, "type": "VEC3",
                               "min": [min(p[i] for p in positions) for i in range(3)], "max": [max(p[i] for p in positions) for i in range(3)]},
                              {"bufferView": 0, "byteOffset": 12, "componentType": 5126, "count": 8, "type": "VEC3"},
                              {"bufferView": 0, "byteOffset": 24, "componentType": 5126, "count": 8, "type": "VEC2"},
                              {"bufferView": 1, "componentType": 5125, "count": 6, "type": "SCALAR"},
                              {"bufferView": 1, "byteOffset": 24, "componentType": 5125, "count": 6, "type": "SCALAR"}],
                "materials": [{"pbrMetallicRoughness": {"baseColorFactor": [.65, .65, .65, 1], "metallicFactor": 0}},
                              {"pbrMetallicRoughness": {"baseColorFactor": [0, 0, 0, 1], "metallicFactor": 0},
                               "emissiveFactor": [1, 0, 0]}],
                "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2}, "indices": 3, "material": 0},
                                            {"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2}, "indices": 4, "material": 1}]}],
                "nodes": [{"mesh": 0}], "scenes": [{"nodes": [0]}], "scene": 0}
    (root / "Emissive.gltf").write_text(json.dumps(document) + "\n", encoding="utf-8")
    ao_document = copy.deepcopy(document)

    def chunk(kind, payload):
        return struct.pack(">I", len(payload)) + kind + payload + struct.pack(">I", zlib.crc32(kind + payload))

    black = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 1, 1, 8, 6, 0, 0, 0))
             + chunk(b"IDAT", zlib.compress(bytes([0, 0, 0, 0, 255]))) + chunk(b"IEND", b""))
    ao_document["images"] = [{"uri": "data:image/png;base64," + base64.b64encode(black).decode()}]
    ao_document["textures"] = [{"source": 0}]
    ao_document["materials"][0]["occlusionTexture"] = {"index": 0}
    (root / "ZeroAO.gltf").write_text(json.dumps(ao_document) + "\n", encoding="utf-8")
    document["materials"][1]["emissiveFactor"] = [0, 0, 0]
    (root / "Dark.gltf").write_text(json.dumps(document) + "\n", encoding="utf-8")
    document["meshes"][0]["primitives"].pop()
    (root / "Open.gltf").write_text(json.dumps(document) + "\n", encoding="utf-8")
    distant = copy.deepcopy(document)
    distant["nodes"][0]["translation"] = [999999, 0, 0]
    distant["nodes"][0]["scale"] = [10, 10, 10]
    (root / "BeyondRayBounds.gltf").write_text(json.dumps(distant) + "\n", encoding="utf-8")
    large = copy.deepcopy(document)
    repeated_indices = struct.pack("<600I", *([0, 2, 1, 0, 3, 2] * 100))
    large_binary = vertices + repeated_indices
    large["buffers"][0] = {"byteLength": len(large_binary), "uri": "data:application/octet-stream;base64," + base64.b64encode(large_binary).decode()}
    large["bufferViews"][1]["byteLength"] = len(repeated_indices)
    large["accessors"][3]["count"] = 600
    large["accessors"].pop()
    large["nodes"] = [{"mesh": 0, "translation": [0 if index == 0 else 1000 + index * 2, 0, 0]} for index in range(8001)]
    large["scenes"][0]["nodes"] = list(range(8001))
    (root / "OverBudget.gltf").write_text(json.dumps(large) + "\n", encoding="utf-8")
    (root / "Fixture.json").write_text(json.dumps({"Fixture": "BellwetherRayGI_v1", "WallVertices": wall}) + "\n", encoding="utf-8")


if __name__ == "__main__":
    build(pathlib.Path(sys.argv[1]))
