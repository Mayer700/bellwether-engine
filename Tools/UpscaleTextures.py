"""Offline, role-aware texture resampling. Never modifies source assets.

Requires Pillow 12.3.0. This interpolates existing samples; it does not generate detail.
"""
from __future__ import annotations

import argparse
import ctypes
import errno
import hashlib
import io
import json
import math
import os
from pathlib import Path, PurePosixPath
import shutil
import sys
import tempfile

from PIL import Image, __version__ as PILLOW_VERSION

MAX_FILE_BYTES = 32 * 1024 * 1024
MAX_MANIFEST_BYTES = 1024 * 1024
MAX_INPUT_PIXELS = 4 * 1024 * 1024
MAX_OUTPUT_PIXELS = 4 * 1024 * 1024
MAX_BATCH_PIXELS = 16 * 1024 * 1024
MAX_FILES = 128
LINEAR = tuple(value / 255 / 12.92 if value / 255 <= .04045
               else ((value / 255 + .055) / 1.055) ** 2.4 for value in range(256))


def digest(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def bounded_read(path: Path, maximum: int) -> bytes:
    with path.open("rb") as source:
        data = source.read(maximum + 1)
    if len(data) > maximum:
        raise ValueError("File exceeds processing budget: " + str(path))
    return data


def publish_directory(stage: Path, destination: Path) -> None:
    """Atomic no-replace rename, including when another process races publication."""
    if os.name == "nt":
        os.rename(stage, destination)  # Windows rename refuses an existing destination.
        return
    library = ctypes.CDLL(None, use_errno=True)
    if sys.platform.startswith("linux") and hasattr(library, "renameat2"):
        rename = library.renameat2
        rename.argtypes = (ctypes.c_int, ctypes.c_char_p, ctypes.c_int, ctypes.c_char_p, ctypes.c_uint)
        rename.restype = ctypes.c_int
        result = rename(-100, os.fsencode(stage), -100, os.fsencode(destination), 1)  # RENAME_NOREPLACE
    elif sys.platform == "darwin" and hasattr(library, "renamex_np"):
        rename = library.renamex_np
        rename.argtypes = (ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint)
        rename.restype = ctypes.c_int
        result = rename(os.fsencode(stage), os.fsencode(destination), 4)  # RENAME_EXCL
    else:
        raise OSError(errno.ENOTSUP, "Atomic no-replace directory publication is unavailable")
    if result != 0:
        code = ctypes.get_errno()
        raise OSError(code, os.strerror(code), str(destination))


def relative_path(value: object) -> Path:
    if not isinstance(value, str) or not value or len(value.encode("utf-8")) > 1024:
        raise ValueError("Texture paths must be nonempty relative UTF-8 paths, at most 1024 bytes")
    if any(ord(character) < 32 or character in '\\:"<>|?*' for character in value):
        raise ValueError("Texture path contains a non-portable character")
    parts = value.split("/")
    if any(not part or part in {".", ".."} or part.endswith((".", " ")) for part in parts):
        raise ValueError("Texture path contains an invalid segment")
    reserved = {"CON", "PRN", "AUX", "NUL"} | {prefix + str(i) for prefix in ("COM", "LPT") for i in range(1, 10)}
    if any(part.split(".")[0].upper() in reserved for part in parts):
        raise ValueError("Texture path contains a reserved device name")
    return Path(*PurePosixPath(value).parts)


def load_jobs(path: Path) -> list[dict]:
    document = json.loads(bounded_read(path, MAX_MANIFEST_BYTES).decode("utf-8"),
                          parse_constant=lambda value: (_ for _ in ()).throw(ValueError("Nonfinite JSON value: " + value)))
    if not isinstance(document, dict) or set(document) != {"Version", "Textures"} or type(document["Version"]) is not int or document["Version"] != 1:
        raise ValueError("Job manifest requires Version=1 and Textures")
    jobs = document["Textures"]
    if not isinstance(jobs, list) or not 1 <= len(jobs) <= MAX_FILES:
        raise ValueError("Job manifest requires 1 to 128 textures")
    outputs: set[str] = set()
    for job in jobs:
        if not isinstance(job, dict) or set(job) != {"Source", "Output", "Role"}:
            raise ValueError("Each texture requires exactly Source, Output and Role")
        relative_path(job["Source"])
        output = relative_path(job["Output"])
        if output.suffix.lower() != ".png" or output.as_posix().casefold() == "manifest.json":
            raise ValueError("Each texture output must be a PNG")
        if job["Role"] not in ("color", "normal", "data"):
            raise ValueError("Texture role must be color, normal or data")
        key = output.as_posix().casefold()
        if key in outputs:
            raise ValueError("Texture outputs must be distinct, including on case-insensitive filesystems")
        outputs.add(key)
    return jobs


def encode_color(value: float) -> int:
    value = min(1., max(0., value))
    return quantize(value * 12.92 if value <= .0031308 else 1.055 * value ** (1 / 2.4) - .055)


def quantize(value: float) -> int:
    return min(255, max(0, int(value * 255 + .5)))


def axis_samples(length: int, scale: int) -> list[tuple[int, int, float]]:
    result = []
    for coordinate in range(length * scale):
        sample = (coordinate + .5) / scale - .5
        first = math.floor(sample)
        result.append((min(length - 1, max(0, first)), min(length - 1, max(0, first + 1)), sample - first))
    return result


def resample(image: Image.Image, scale: int, role: str, color_filter: str = "edge-aware") -> Image.Image:
    """Positive bilinear weights; color optionally weights against nearest-sample edges.

    Color works in linear premultiplied RGBA. Data channels remain independent.
    Normals interpolate signed vectors and normalize; alpha remains a scalar.
    """
    if type(scale) is not int or scale not in (2, 3, 4) or role not in ("color", "normal", "data") or color_filter not in ("edge-aware", "bilinear"):
        raise ValueError("Unsupported resampling scale, role or color filter")
    if image.width * image.height * scale * scale > MAX_OUTPUT_PIXELS or max(image.size) * scale > 4096:
        raise ValueError("Texture exceeds the 4 Mi-pixel / 4096-side output cap")
    image = image.convert("RGBA")
    source = image.tobytes()
    width, height = image.width * scale, image.height * scale
    output = bytearray(width * height * 4)
    xs, ys = axis_samples(image.width, scale), axis_samples(image.height, scale)
    for y, (y0, y1, fy) in enumerate(ys):
        for x, (x0, x1, fx) in enumerate(xs):
            offsets = ((y0 * image.width + x0) * 4, (y0 * image.width + x1) * 4,
                       (y1 * image.width + x0) * 4, (y1 * image.width + x1) * 4)
            weights = ((1 - fx) * (1 - fy), fx * (1 - fy), (1 - fx) * fy, fx * fy)
            samples = []
            for offset in offsets:
                rgba = source[offset:offset + 4]
                if role == "color":
                    alpha = rgba[3] / 255
                    samples.append((LINEAR[rgba[0]] * alpha, LINEAR[rgba[1]] * alpha, LINEAR[rgba[2]] * alpha, alpha))
                elif role == "normal":
                    samples.append(tuple(component / 127.5 - 1 for component in rgba[:3]) + (rgba[3] / 255,))
                else:
                    samples.append(tuple(component / 255 for component in rgba))
            if role == "color" and color_filter == "edge-aware":
                anchor = samples[(2 if fy >= .5 else 0) + (1 if fx >= .5 else 0)]
                # Bilateral range weighting prevents strong color/alpha boundaries bleeding.
                weights = tuple(weight * math.exp(-sum((a - b) ** 2 for a, b in zip(sample, anchor)) / .125)
                                for weight, sample in zip(weights, samples))
            total = sum(weights)
            value = [sum(weight * sample[channel] for weight, sample in zip(weights, samples)) / total for channel in range(4)]
            if role == "color":
                rgba = [encode_color(component / value[3]) if value[3] > 1.e-12 else 0 for component in value[:3]] + [quantize(value[3])]
            elif role == "normal":
                length = math.sqrt(sum(component * component for component in value[:3]))
                normal = [component / length for component in value[:3]] if length > 1.e-12 else [0., 0., 1.]
                rgba = [quantize(component * .5 + .5) for component in normal] + [quantize(value[3])]
            else:
                rgba = [quantize(component) for component in value]
            start = (y * width + x) * 4
            output[start:start + 4] = bytes(rgba)
    return Image.frombytes("RGBA", (width, height), bytes(output))


def upscale(source_root: Path, jobs_path: Path, output_directory: Path, scale: int = 2,
            color_filter: str = "edge-aware") -> dict:
    if type(scale) is not int or scale not in (2, 3, 4) or color_filter not in ("edge-aware", "bilinear"):
        raise ValueError("Scale must be 2, 3 or 4 and color filter must be edge-aware or bilinear")
    root = source_root.resolve(strict=True)
    if not root.is_dir():
        raise ValueError("Source root must be a directory")
    destination = output_directory.absolute()
    if destination.exists() or destination.is_symlink():
        raise ValueError("Output directory already exists; source/output replacement is forbidden")
    parent = destination.parent.resolve(strict=True)
    destination = parent / destination.name
    jobs = load_jobs(jobs_path)
    total_pixels = 0
    sources = []
    for job in jobs:
        source = (root / relative_path(job["Source"])).resolve(strict=True)
        if not source.is_relative_to(root) or not source.is_file():
            raise ValueError("Source texture escapes its root or is not a regular file")
        if source.stat().st_size > MAX_FILE_BYTES:
            raise ValueError("Source texture exceeds 32 MiB")
        encoded = bounded_read(source, MAX_FILE_BYTES)
        with Image.open(io.BytesIO(encoded)) as image:
            if image.format not in ("PNG", "JPEG") or getattr(image, "n_frames", 1) != 1:
                raise ValueError("Source texture must be a static PNG or JPEG")
            if image.width * image.height > MAX_INPUT_PIXELS or max(image.size) > 4096:
                raise ValueError("Source texture dimensions exceed import limits")
            if image.info.get("icc_profile") or image.mode not in ("RGB", "RGBA", "L", "LA", "P"):
                raise ValueError("Convert ICC-profiled or non-8-bit textures explicitly before resampling")
            pixels = image.width * image.height * scale * scale
            if pixels > MAX_OUTPUT_PIXELS or max(image.size) * scale > 4096:
                raise ValueError("Texture exceeds output pixel/dimension cap")
            total_pixels += pixels
            if total_pixels > MAX_BATCH_PIXELS:
                raise ValueError("Batch exceeds 16 Mi output pixels")
            # Validate full decode before publishing any output; release pixels between files.
            image.load()
        sources.append((job, source, digest(encoded), len(encoded)))
    stage = Path(tempfile.mkdtemp(prefix=".texture-upscale-", dir=parent))
    report = {"Version": 1, "Tool": "Bellwether offline texture resampler", "PillowVersion": PILLOW_VERSION,
              "Scale": scale, "ColorFilter": color_filter, "GeneratedDetail": False, "Textures": []}
    try:
        for job, source, source_hash, source_bytes in sources:
            encoded = bounded_read(source, MAX_FILE_BYTES)
            if digest(encoded) != source_hash:
                raise ValueError("Source changed during upscale: " + job["Source"])
            with Image.open(io.BytesIO(encoded)) as image:
                size = image.size
                result = resample(image, scale, job["Role"], color_filter)
            target = stage / relative_path(job["Output"])
            target.parent.mkdir(parents=True, exist_ok=True)
            result.save(target, format="PNG", compress_level=9)
            report["Textures"].append({**job, "SourceSHA256": source_hash, "SourceBytes": source_bytes,
                                       "SourceSize": list(size), "OutputSize": list(result.size),
                                       "OutputSHA256": digest(target.read_bytes()),
                                       "Processing": {"color": "linear-sRGB, premultiplied alpha, " + color_filter,
                                                      "normal": "bilinear signed tangent vectors, renormalized RGB",
                                                      "data": "bilinear independent linear RGBA channels"}[job["Role"]]})
        (stage / "manifest.json").write_text(json.dumps(report, indent=2, allow_nan=False) + "\n", encoding="utf-8")
        # Atomic directory rename publishes a complete package. Never replace an existing package.
        if destination.exists() or destination.is_symlink():
            raise ValueError("Output directory appeared during processing")
        publish_directory(stage, destination)
    finally:
        if stage.exists():
            if stage.resolve().parent != parent or not stage.name.startswith(".texture-upscale-") or stage.is_symlink():
                raise RuntimeError("Refusing to clean an unexpected staging path")
            shutil.rmtree(stage)
    return report


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source-root", type=Path, required=True)
    parser.add_argument("--jobs", type=Path, required=True)
    parser.add_argument("--output-directory", type=Path, required=True)
    parser.add_argument("--scale", type=int, choices=(2, 3, 4), default=2)
    parser.add_argument("--color-filter", choices=("edge-aware", "bilinear"), default="edge-aware")
    args = parser.parse_args()
    try:
        report = upscale(args.source_root, args.jobs, args.output_directory, args.scale, args.color_filter)
        print(json.dumps({"Success": True, "Textures": len(report["Textures"]), "GeneratedDetail": False,
                          "Manifest": str(args.output_directory.absolute() / "manifest.json")}))
        return 0
    except (OSError, ValueError, Image.DecompressionBombError) as error:
        print(json.dumps({"Success": False, "Error": str(error)}), file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
