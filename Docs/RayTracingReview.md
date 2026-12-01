# Graphics implementation review, 2026-10-23

Reviewed the new ray geometry builder, CPU traversal, Vulkan compute/composition bindings, material transfer, fallback, HDR input and native evidence before handing the changes to the parent integration task. Baseline source was commit `99dfa057dcdbae00718a9a44602f8357c142dbd7`; this review covers the subsequent uncommitted enhancement work, not that old binary.

Findings corrected during review:

1. A two-million triangle buffer could exceed Vulkan's portable storage-buffer range. Reduced the placed-triangle cap to 1.6 million and made excess geometry explicitly unavailable for GI while preserving raster loading. Added an 8,001-instance/1,600,200-triangle GPU regression that renders successfully with GI off and rejects enabling it.
2. Replacing a guessed ambient color could erase direct light on AO=0 surfaces and introduce unfogged indirect light. Added actual diffuse-ambient and transfer G-buffer values including AO/Fresnel/metallic/fog transmission. Added direct-preservation and dense-fog GPU checks.
3. The compute layout reused constant-buffer/push register b0. Moved ray push data to b1 and validated clean creation, dispatch, resize and teardown. Sky now explicitly supplies the required 112-byte object push range before drawing.
4. Procedural snow and rock effects previously changed arbitrary upward-facing glTF surfaces. Added explicit terrain classification. Default bridge point lights now belong only to bridge-world loading and clear for unauthored imported scenes. Contact visibility now obeys its shared setting and remains labeled a shadow-map approximation.
5. Traversal work needed a bounded failure path and evidence. Added a 4,096-node cap and GPU counters; exhausted samples preserve raster lighting. Initialize counters before first dispatch and test the initial readback.
6. Optimized Release runs exposed nondeterministic flat RGBE decoding through the upstream STB raw/fallback path. Flat packets now use direct checked RGBE conversion after strict packet-length validation; RLE retains the existing STB implementation. A wide flat fixture must match every RLE-decoded pixel exactly. All environment tests passed twenty consecutive optimized runs.
7. Added finite/range validation for the ray metallic factor and skipped the extra CPU ray copy for individually oversized raster meshes. Invalid replacement still commits neither raster nor ray resources.
8. Composed glTF transforms can be valid for raster rendering while exceeding the ray tracer's tighter position bounds. Such scenes now retain raster rendering and a diagnostic, with a dedicated native GPU regression.
9. Actual source-world capture exposed coarse white snow patches. Replaced them with sparse smooth crystal spots, much lower energy, derivative-based footprint fading and the same sun visibility as direct lighting. Derivatives are evaluated outside the divergent shadow branch. Rebuilt shaders, reran all 16 suites and recaptured the actual world after the change.

Validation: strict Release build, all 16 CTest suites, native glTF and original-world ray fixtures, GPU readback and timer measurements, NVRHI clean shutdown. Details, exact commands and limitations are in `RayTracing.md`. Debug/integrated main-build results are maintained by the parent integration task. No commit or push was performed by this graphics agent.

Remaining risks are explicit: static one-bounce diffuse only, conservative opaque secondary alpha, averaged secondary texture colors, finite ray range, quarter-resolution noise, no temporal denoising, extra render-target memory, and no hardware RT or cross-platform validation. The inspected source-world image is not evidence of uniformly finished art quality.
