"""Offline texture resampling regression tests; writes only inside a temporary workspace directory."""
import hashlib
import importlib.util
import json
from pathlib import Path
import tempfile
import sys
import unittest
from unittest import mock

from PIL import Image

ENGINE = Path(__file__).resolve().parents[1]
sys.dont_write_bytecode = True
SPEC = importlib.util.spec_from_file_location("UpscaleTextures", ENGINE / "Tools" / "UpscaleTextures.py")
TOOL = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(TOOL)


class TextureUpscaleTests(unittest.TestCase):
    def setUp(self):
        cache = ENGINE / "Cache"
        cache.mkdir(exist_ok=True)
        self.temporary = tempfile.TemporaryDirectory(prefix="TextureTests-", dir=cache)
        self.root = Path(self.temporary.name)
        self.source = self.root / "Source"
        self.source.mkdir()
        self.jobs = self.root / "Jobs.json"
        self.output = self.root / "Output"
        self.image = Image.new("RGBA", (2, 1))
        self.image.putdata([(0, 0, 0, 255), (255, 255, 255, 255)])
        self.image.save(self.source / "source.png")
        self.write_jobs()

    def tearDown(self):
        self.temporary.cleanup()

    def write_jobs(self, textures=None):
        self.jobs.write_text(json.dumps({"Version": 1, "Textures": textures or [
            {"Source": "source.png", "Output": "Textures/result.png", "Role": "color"}]}), encoding="utf-8")

    def test_linear_light_color_differs_from_encoded_interpolation(self):
        result = TOOL.resample(self.image, 2, "color", "bilinear")
        self.assertEqual(result.size, (4, 2))
        self.assertEqual(result.getpixel((1, 0)), (137, 137, 137, 255))  # Encoded-space interpolation would be 64.
        self.assertEqual(result.getpixel((2, 0)), (225, 225, 225, 255))

    def test_edge_aware_filter_preserves_high_contrast_boundary(self):
        result = TOOL.resample(self.image, 4, "color", "edge-aware")
        self.assertLess(result.getpixel((3, 0))[0], 3)
        self.assertGreater(result.getpixel((4, 0))[0], 252)

    def test_premultiplied_alpha_prevents_invisible_color_fringe(self):
        self.image.putdata([(255, 0, 0, 0), (0, 255, 0, 255)])
        result = TOOL.resample(self.image, 2, "color", "bilinear")
        self.assertEqual(result.getpixel((0, 0)), (0, 0, 0, 0))
        self.assertEqual(result.getpixel((1, 0)), (0, 255, 0, 64))

    def test_data_channels_are_independent_and_linear(self):
        self.image.putdata([(0, 255, 128, 0), (255, 0, 64, 255)])
        result = TOOL.resample(self.image, 2, "data")
        self.assertEqual(result.getpixel((1, 0)), (64, 191, 112, 64))

    def test_normal_map_vectors_are_renormalized(self):
        self.image.putdata([(255, 128, 128, 255), (128, 255, 128, 64)])
        result = TOOL.resample(self.image, 3, "normal")
        for pixel in result.get_flattened_data():
            vector = [value / 127.5 - 1 for value in pixel[:3]]
            self.assertAlmostEqual(sum(value * value for value in vector), 1, delta=.015)
        midpoint = result.getpixel((2, 0))
        self.assertGreater(midpoint[0], 220)
        self.assertGreater(midpoint[1], 175)

    def test_preservation_manifest_and_repeatable_output(self):
        original = (self.source / "source.png").read_bytes()
        report = TOOL.upscale(self.source, self.jobs, self.output)
        self.assertEqual(original, (self.source / "source.png").read_bytes())
        record = report["Textures"][0]
        encoded = (self.output / "Textures/result.png").read_bytes()
        self.assertEqual(record["SourceSHA256"], hashlib.sha256(original).hexdigest())
        self.assertEqual(record["OutputSHA256"], hashlib.sha256(encoded).hexdigest())
        self.assertEqual(record["OutputSize"], [4, 2])
        self.assertFalse(report["GeneratedDetail"])
        self.assertEqual(json.loads((self.output / "manifest.json").read_text()), report)
        TOOL.upscale(self.source, self.jobs, self.root / "Again")
        self.assertEqual(encoded, (self.root / "Again/Textures/result.png").read_bytes())

    def test_existing_output_is_never_overwritten(self):
        self.output.mkdir()
        with self.assertRaises(ValueError):
            TOOL.upscale(self.source, self.jobs, self.output)
        self.assertEqual(list(self.output.iterdir()), [])

    def test_publication_rejects_existing_directory_atomically(self):
        stage = self.root / "Stage"
        stage.mkdir()
        (stage / "data").write_text("candidate")
        self.output.mkdir()
        with self.assertRaises(OSError):
            TOOL.publish_directory(stage, self.output)
        self.assertTrue((stage / "data").exists())
        self.assertEqual(list(self.output.iterdir()), [])

    def test_traversal_absolute_and_portable_path_failures(self):
        for path in ("../source.png", "/source.png", "a/../b.png", "a\\b.png", "C:/file.png", "a//b.png", "NUL.png", "a./b.png"):
            with self.subTest(path=path), self.assertRaises(ValueError):
                TOOL.relative_path(path)

    def test_output_paths_are_distinct_across_case_sensitive_platforms(self):
        self.write_jobs([{ "Source": "source.png", "Output": name, "Role": "color"}
                         for name in ("result.png", "RESULT.png")])
        with self.assertRaises(ValueError):
            TOOL.upscale(self.source, self.jobs, self.output)
        self.assertFalse(self.output.exists())

    def test_escaping_symlink_is_rejected_if_supported(self):
        external = self.root / "outside.png"
        self.image.save(external)
        link = self.source / "link.png"
        try:
            link.symlink_to(external)
        except OSError:
            self.skipTest("Host does not permit creating symbolic links")
        self.write_jobs([{ "Source": "link.png", "Output": "result.png", "Role": "color"}])
        with self.assertRaises(ValueError):
            TOOL.upscale(self.source, self.jobs, self.output)

    def test_dimension_limit_is_checked_before_upscale(self):
        image = Image.new("RGBA", (1025, 1025))
        image.save(self.source / "source.png")
        with self.assertRaisesRegex(ValueError, "output"):
            TOOL.upscale(self.source, self.jobs, self.output)
        self.assertFalse(self.output.exists())

    def test_corrupt_and_unsupported_role_reject_without_publication(self):
        (self.source / "source.png").write_bytes(b"invalid image")
        with self.assertRaises(OSError):
            TOOL.upscale(self.source, self.jobs, self.output)
        self.write_jobs([{ "Source": "source.png", "Output": "result.png", "Role": "unknown"}])
        with self.assertRaises(ValueError):
            TOOL.upscale(self.source, self.jobs, self.output)
        self.assertFalse(self.output.exists())

    def test_mid_batch_failure_removes_staging_and_preserves_sources(self):
        self.write_jobs([{ "Source": "source.png", "Output": name, "Role": "color"}
                         for name in ("first.png", "second.png")])
        original = (self.source / "source.png").read_bytes()
        with mock.patch.object(TOOL, "resample", side_effect=[self.image, ValueError("injected failure")]):
            with self.assertRaisesRegex(ValueError, "injected"):
                TOOL.upscale(self.source, self.jobs, self.output)
        self.assertFalse(self.output.exists())
        self.assertEqual(list(self.root.glob(".texture-upscale-*")), [])
        self.assertEqual(original, (self.source / "source.png").read_bytes())


if __name__ == "__main__":
    unittest.main(verbosity=2)
