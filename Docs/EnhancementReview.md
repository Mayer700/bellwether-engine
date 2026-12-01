# Engine enhancement review — 2026-10-23

This pass extends the user's existing native UI, environment and grading changes. The base revision is `99dfa057dcdbae00718a9a44602f8357c142dbd7`; the evidence refers to the integrated working sources, not the earlier binary. The original Godot project, assets and player saves were preserved. This is a renderer/editor milestone, not completion of the survival-game port.

## Delivered behavior

- Optional triangle ray traced diffuse GI uses a CPU-built static BVH and real Vulkan compute intersections, including off-camera geometry. It supplies occlusion and one-bounce sun/emissive/environment lighting. The composition preserves direct light, specular, material AO and fog. Zero intensity preserves raster output exactly. Oversized scenes keep a usable raster scene and reject unavailable GI explicitly. See [RayTracing.md](RayTracing.md) for budgets, memory, limitations and measured GPU evidence.
- Terrain-only procedural crust, drifts, slope rock and sparse filtered snow glints preserve imported object materials. HDR environment sky, diffuse/specular convolution and BRDF integration are verified independently. Flat RGBE decoding was corrected after optimized builds exposed nondeterministic upstream fallback behavior; flat and RLE fixture pixels now agree.
- Color lift/gamma/gain now save, load and pass through transactional scene commands. Presets reset deterministically. Time-of-day changes preserve the selected grade and GI. GPU readback compares the complete grade against independent numeric expectations.
- The editor renders into its actual docked canvas instead of cropping a full-window view behind panels. UI uses packaged, licensed typography and clearer full-width controls. Native resizing, live grading, undo, save, error handling, simulation ownership and input capture have regression coverage. See [EditorUI.md](EditorUI.md) and [EditorUIReview.md](EditorUIReview.md).
- Offline texture derivatives use role-aware color/data/normal processing, source hashes and transactional publication. Actual 2x UI examples were generated without changing original files. All 22 inspected source GLBs contain no texture images; no world texture-resolution improvement is claimed. See [TextureUpscaling.md](TextureUpscaling.md).

From the Engine directory, run `preview-enhanced.bat` for the exported local world with `Scenes/WinterPreview.json`. Press **C** to open Color Grading Studio; expand **Geometry ray-traced illumination** to compare GI. WASD pans and the wheel zooms. Runtime look edits are temporary; save renderer preferences in an editor scene for persistence. The default renderer keeps GI off; the enhanced launcher opts in with two rays and range 24.

## Review and corrections

Dedicated graphics and UI implementation was followed by an independent import/renderer review and parent integration review. Resolved findings include incorrect ray-tracing labels; snow detail affecting unrelated objects; GI bypassing material AO/fog; a storage-buffer cap above Vulkan's portable minimum; hardcoded village lights leaking into imported scenes; uninitialized sky push data; shader derivative aliasing in snow glints; dangling simulation/entity references; partial duplicate transactions; grading edits missing document history; relative script Save As breakage; stale HUD input; hidden viewport cropping; incorrect vertex counts/camera axes/frame telemetry; Unicode PNG output; and concurrent Windows atomic replacement errors.

`PostProcessing::Process` was an unfinished independent SSAO/composite scaffold that returned success. It now reports an explicit unsupported error. Integrated WorldRenderer bloom/grade and software GI are separate implemented paths. No hardware ray-query extensions, traced reflections, animated import or integrated SSAO are claimed.

## Verification

Executed on Windows with NVIDIA GeForce RTX 3070, Vulkan/NVRHI validation, GNU 16.1 and CMake 4.4.1. Both Debug and Release use warnings as errors. The current suite contains 16 registered tests: physics foundation, model import, texture processing, CPU ray tracing, render settings, HDR environment, core/Lua, agent commands, dock viewport GPU, ray GI GPU, environment GPU, feature scene renderer, model renderer, Vulkan lifecycle, editor document and native UI.

Reproduce the integrated Debug gate from Engine:

```powershell
cmake -S . -B Build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON -DBELLWETHER_GPU_TESTS=ON -DBELLWETHER_WARNINGS_AS_ERRORS=ON
cmake --build Build --parallel 4
ctest --test-dir Build --output-on-failure
& Build/BellwetherEditor.exe --capture-ui Cache/Enhancement/FinalEditor.ppm
& Build/BellwetherRuntime.exe --gpu-test --world Cache/Bellwether --settings Scenes/WinterPreview.json --capture Cache/Enhancement/WinterPreview.ppm --readback Cache/Enhancement/WinterReadback.ppm
```

The independent Release build uses `BuildGraphics` and the same strict flags. Texture tests require Pillow 12.3.0 and register only when available. One Windows symlink test is skipped because this host lacks symlink-creation privileges; its platform behavior is not verified.

Local evidence is generated and excluded from source control:

- `Cache/EnhancementConfigure.log`, `EnhancementBuild.log`, `EnhancementTests.log`: integrated configure/build/test output.
- `Cache/Enhancement/Verification.json`: source SHA-256 inventory and evidence metadata for this pass.
- `Cache/Enhancement/FinalEditor.png`: combined native world/UI with docked viewport, visually inspected.
- `Build/Evidence/NativeUI/`: native UI event/readback report and resized grading captures, visually inspected.
- `BuildGraphics/Evidence/RayWorld/`: same-renderer GI off/on world captures, actual GPU traversal statistics and bounded timing samples, visually inspected.
- `Cache/TextureUpscaleDemo/Output2x/`: generated UI texture examples with provenance.

GPU timers compare the current renderer with GI disabled/enabled. They exclude loading/readback and do not establish whole-game FPS, superiority to Godot or a speedup over the user's previous renderer. UI-only captures and combined host captures are distinguished. Image coverage counters are heuristic and do not count exact geometric pixels under grading or overlays.

## Remaining acceptance work

Full playable survival migration, animated/skinned actors, authored textured world materials, integrated SSAO, hardware RT, physics/audio/gameplay authoring, transform gizmos, standalone game export, long-running failure/performance tests and native macOS/Linux verification remain outstanding. Quarter-resolution one-bounce GI uses finite rays/range and averaged secondary materials with opaque cutouts; no temporal denoiser exists. A successful Windows suite does not certify other platforms, GPUs or production readiness.
