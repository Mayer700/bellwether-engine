# Offline texture resampling

`Tools/UpscaleTextures.py` creates separate, role-tagged PNG derivatives. It is deterministic resampling of existing pixels, **not AI upscaling, recovered texture detail or replacement artwork**. It does not alter model references, the Godot game, source images or player saves. Decide whether a derivative looks useful before importing it into a scene.

## Run

Use Python 3.10+ with Pillow 12.3.0. Install dependencies into a workspace-local environment when needed:

```powershell
py -3 -m venv Engine/Cache/TextureTools
Engine/Cache/TextureTools/Scripts/python.exe -m pip install Pillow==12.3.0
```

Create a UTF-8 job manifest:

```json
{
  "Version": 1,
  "Textures": [
    {"Source": "ui/frost/button.png", "Output": "frost/button.png", "Role": "color"},
    {"Source": "ui/journal/wood.png", "Output": "journal/wood.png", "Role": "color"}
  ]
}
```

From the game workspace, run with a **new** output directory:

```powershell
py -3 Engine/Tools/UpscaleTextures.py --source-root assets --jobs Engine/Cache/TextureUpscaleDemo/Jobs.json --output-directory Engine/Cache/TextureUpscaleDemo/Another2x --scale 2
py -3 Engine/Tests/TextureUpscaleTests.py
```

The tool accepts scales 2, 3 and 4. Outputs include `manifest.json` with source/output sizes, SHA-256 hashes, role, processing method, scale, Pillow version and `GeneratedDetail: false`. Changing the role changes the mathematics; choose it explicitly rather than inferring it from filenames.

## Processing and limits

- `color`: treats RGB as sRGB, decodes into linear light, premultiplies by alpha, interpolates, then unpremultiplies and re-encodes. The default `edge-aware` filter applies bilateral range weights against the nearest source sample to limit bleeding across strong color/alpha boundaries. `--color-filter bilinear` gives smooth linear-light interpolation. Alpha is coverage and receives no gamma conversion. Completely transparent output pixels have zero RGB.
- `normal`: treats RGB as signed tangent-space vectors, interpolates and renormalizes. Alpha remains an independent scalar. A cancelling vector falls back to +Z. This is not suitable for octahedral or packed two-channel normals without explicit conversion.
- `data`: independently interpolates linear RGBA channels, suitable for roughness, metallic, occlusion and packed data maps. It never applies gamma correction or color-dependent edge weights. Use original assets for categorical/index textures; interpolation is inappropriate for those.

Only static 8-bit PNG/JPEG sources are accepted. ICC-profiled and unsupported image modes fail clearly; convert them deliberately first. No color management is inferred beyond the declared role. Hard caps are 128 jobs, 32 MiB compressed per source, 1 MiB manifest, 4 Mi source pixels, 4 Mi output pixels per texture, 4096 pixels per side and 16 Mi output pixels per batch. Pure Python processing is offline and may take tens of seconds for large jobs.

Source paths are validated beneath an explicit root, including canonical symlink resolution. Output paths are relative PNG names, distinct on case-insensitive filesystems. Existing output directories are refused. Preflight validates all sources and dimensions; processing happens in a new sibling staging directory. Publication uses an atomic no-replace directory rename (Windows rename, Linux `renameat2`, macOS `renamex_np`); unsupported platforms/filesystems fail instead of silently replacing anything. Failure removes only the tool-created staging directory. Linux/macOS publication branches are implemented but have **not** run on this Windows host.

## Current source inventory and actual sample

On 2026-10-23, the preserved `assets/` directory contained 48 raster images: 33 journal icons and 15 frost UI textures. All 22 GLB files under `assets/models` and `assets/production` contained **zero image entries and zero texture entries**; their surfaces use solid material colors. Enlarging these UI images cannot add surface detail to the village, player or wildlife models. Better world surfaces require authored materials, UVs and actual texture assets.

The actual preserved-source demonstration is in ignored `Engine/Cache/TextureUpscaleDemo/`:

- `Inventory.json`: per-model image/texture/material counts and raster dimensions.
- `Jobs.json`: explicit two-image input job.
- `Output2x/frost/button.png`: 256x256 to 512x512.
- `Output2x/journal/wood.png`: 384x384 to 768x768, visually inspected after generation.
- `Output2x/manifest.json`: actual image hashes and processing provenance.

The wood icon retains the original flat stylized shape. The operation provides more samples for enlarged UI display; it does not create wood grain. Original image hashes still match the manifest. The tool does not automatically install these derivatives.

Regression tests cover linear-light color, strong boundaries, premultiplied alpha, independent data channels, normal length, exact output repeatability, source preservation, manifests, invalid paths/roles, caps, corrupt images, existing output protection, native no-replace publication and mid-batch cleanup. Windows passed 13 tests; the symlink-creation test was skipped because this host lacks symbolic-link privileges. No rendered-game fidelity or performance improvement is claimed by these tests.
