# Triangle ray traced diffuse lighting

Bellwether now has a real triangle-intersection ray path, implemented as **software BVH traversal in a Vulkan compute shader**. It is optional and defaults off. This is not hardware accelerated Vulkan ray queries, path tracing, ray traced reflections, or the older shadow-map contact approximation.

## Rendering contract

The renderer builds a median-split, stackless BVH from all static world placements, including geometry outside the raster camera frustum. CPU reference traversal and GPU traversal use slab bounds and Moller-Trumbore triangle intersections. Static glTF/GLB scenes and the existing game content bridge both supply geometry. Invalid scene replacement preserves the old raster and ray resources.

The raster pass supplies depth, world normal, diffuse material transfer and the actual diffuse ambient contribution. The compute pass reconstructs positions, traces one to eight cosine-weighted hemisphere rays per quarter-resolution pixel, and evaluates one diffuse bounce from emissive geometry or sunlit geometry. A second triangle ray tests sun visibility at a secondary hit. Rays that miss sample the loaded HDR sky, or the existing hemisphere ambient when no environment is loaded. Spatial depth/normal filtering upsamples the result before tone mapping.

Composition replaces diffuse ambient only. It includes material occlusion, metallic/Fresnel diffuse weighting and fog transmission; direct light, indirect specular and emission remain intact. An AO=0 direct-lit regression and a dense-fog regression protect this separation. Terrain snow/strata/sparkle effects require the explicit terrain surface flag; arbitrary imported model materials retain their authored values.

`RenderSettings` persists `RayTracedGI` (default false), `GIIntensity` (0..4), `GIRange` (0.5..100 world units) and `GIRays` (1..8). The editor uses these shared settings. `GetRayTracingBackend()` identifies the software backend. `GetRayStatistics()` explicitly waits for GPU readback and returns ray count, node visits and traversal-budget exhaustion; it is a diagnostic operation rather than a per-frame UI query.

## Bounds and fallback

- At most 1,600,000 placed triangles enter the BVH. Its largest triangle storage buffer is 128,000,000 bytes, below Vulkan's 128 MiB minimum `maxStorageBufferRange`. Oversized scenes keep raster rendering and expose a clear unavailable reason. Enabling unavailable GI rejects the settings transaction. Oversized individual meshes also skip the extra CPU ray-triangle copy.
- A ray visits at most 4,096 BVH nodes. Exceeding that budget discards that pixel's correction, preserving its raster result, and increments the diagnostic counter. It never treats an incomplete traversal as an unobstructed sky ray.
- Each ray has a finite user-selected range and an origin offset/minimum hit distance to avoid self-intersections. Degenerate triangles are removed. Nonfinite positions, radiance, metallic values and invalid CPU ray intervals are rejected. Valid raster instances whose composed positions exceed the tighter ray numerical bounds also retain raster rendering with an explicit GI-unavailable reason.
- Geometry is static until scene replacement. Alpha cutouts are conservatively opaque to secondary rays, so holes can overocclude. Secondary materials use linear averaged texture and vertex colors; hit UV textures, normal maps, alpha tests, point-light bounce and animated/skinned geometry are not evaluated.
- There is one diffuse bounce, quarter-resolution sampling and a spatial filter. There is no temporal accumulation or denoiser. Noise and loss of small detail remain possible, especially at the two-ray default. Large scenes and long rays can be expensive.
- Four RGBA16 raster targets and depth are currently allocated even with GI disabled; GI adds a full-resolution RGBA16 composite and quarter-resolution RGBA16 ray target. At 960x600 these targets total about 24.4 MiB with GI enabled, excluding shadows, textures, geometry, swapchain and verification staging. The 8192 dimension validation limit does not guarantee that such targets fit available VRAM.

The Vulkan limits reference is [Khronos Vulkan Limits](https://docs.vulkan.org/spec/latest/chapters/limits.html). No hardware RT extensions are enabled by this implementation. Windows on an RTX 3070 is the tested platform; other platforms and GPUs remain unverified.

## Native verification, 2026-10-23

Strict Release build and all 16 CTest suites pass in `BuildGraphics`. The ray CPU suite has 19 checks, including agreement against independent planar geometry for 500 deterministic rays. Native ray GPU fixtures demonstrate a red emissive wall entirely outside the camera frustum changing the floor's indirect red lighting; turning its emission off retains geometric occlusion. Tests also cover distance limits, zero intensity, scene replacement/rollback, resize, initialized traversal counters, AO/fog composition, oversized-scene raster fallback and NVRHI-clean teardown.

On an NVIDIA GeForce RTX 3070, the original bridge world produced 681,828 nondegenerate placed ray triangles. At 960x600, two rays and range 24, the recorded frame dispatched 79,369 rays with 7,591,331 node visits and zero exhausted traversals. Eight alternating GPU timer samples gave approximately 0.679 ms raster and 1.567 ms with software ray GI. These timings cover renderer commands, exclude readback and scene loading, and compare the same new renderer with GI off/on. They do not establish performance against the earlier renderer or other hardware.

For the small 640x400 eight-ray fixture, median renderer times were 0.053 ms raster and 0.094 ms GI. The center floor's linear RGB changed from (0.208, 0.279, 0.383) in the open raster baseline to (0.173, 0.232, 0.319) with the dark off-camera wall, and (0.282, 0.232, 0.319) with that wall emitting red. This isolates geometry occlusion and colored energy from screen-space effects.

Commands from the workspace root:

```powershell
cmake --build Engine/BuildGraphics --parallel 4
ctest --test-dir Engine/BuildGraphics --output-on-failure
ctest --test-dir Engine/BuildGraphics -R '^Environment$' --repeat until-fail:20 --output-on-failure
& Engine/BuildGraphics/BellwetherRayGPUTests.exe Engine/BuildGraphics/RayFixtures Engine/BuildGraphics/Evidence/RayWorld Engine/Cache/Bellwether
```

Generated evidence remains local and ignored: `BuildGraphics/Evidence/RayWorld/RayGI.json` (19 checks passed), `WorldRaster.ppm`, `WorldRayGI.ppm`, `EmissiveBounce.ppm`, `Occluded.ppm`, plus PNG conversions. Both source-world captures and the off-camera emitter capture were inspected. Coarse white snow patches were replaced with sparse smooth crystal spots, derivative footprint fading, reduced intensity and sun-shadow visibility gating; distant snow remains visually continuous. The result shows stronger local geometric occlusion; it does not establish final art quality or a production-ready renderer. Full game migration, hardware RT, animation and platform verification remain separate unfinished work.
