# UI review — 2026-10-23

Reviewed the existing editor/HUD implementation before changing it, preserving its docked panels, asset workflows, theme, console, renderer controls and runtime preview. Changes concentrate on correctness and readability rather than replacing the user's work wholesale.

## Findings resolved

1. **Dangling simulation scene.** `ScriptRuntime` retained a reference to a local scene destroyed on return from StartSimulation. It now references a persistent isolated member scene. Stop no longer reconstructs the document with new IDs and lost script metadata.
2. **Dangling selection references.** Duplicate and focus read entity references after a transactional document replacement. Both copy the needed entity values before committing.
3. **Partial authoring transactions.** Duplicate and both model-instantiation routes used separate create/update batches. They now apply a single shared command batch, giving complete rollback and one undo record.
4. **Idle browser erased errors.** Wrapping every asset-browser frame in a success-clearing Try discarded unrelated validation errors. Only actual successful actions clear errors now. Filesystem directory errors use error-code paths so an exception does not leave ImGui window stacks unbalanced.
5. **Grading and history diverged.** Renderer controls previously previewed without making the scene dirty, and undo did not resynchronize their draft. Edits now commit on release and undo/redo synchronize the visible renderer controls.
6. **Runtime undo moved the camera.** Grade history previously risked replacing complete renderer settings. Undo/redo and A/B now copy only studio-owned grade/GI fields.
7. **Resize left the studio offscreen.** A native 1280→800 resize capture exposed a mostly hidden panel. It now anchors and resizes every frame, with a geometric bounds regression rather than a DisplaySize-only assertion.
8. **Unimplemented controls looked functional.** The viewport's Translate/Rotate/Scale buttons did not implement gizmos; its Top button only zoomed. These controls were removed. The real camera hints/focus action use the actual central dock ID and fit within it.
9. **Asset migration broke scripts.** Save As protected model paths but omitted relative Lua attachments. It now protects both and has a regression.
10. **Typography depended on unrelated installed paths.** The interface now loads a packaged pinned font beside the executable with a built-in fallback, instead of scanning OS font directories.
11. **Hidden HUD retained stale interaction.** An invisible HUD now builds an empty frame, clearing stale draw data/capture. Constructor failure cleans up ImGui; renderer teardown waits for submitted UI work. Capture creation checks targets and GPU completion and creates the output directory.
12. **Labels overstated effects.** RGB sliders are not called color wheels. Shadow-map contact approximation is distinguished from geometry ray tracing; software GI is not advertised as hardware RT.

## Gates

UI sources use the project's clang-format rules and warnings-as-errors targets. The parent integration run rebuilt the final viewport-bounds and script Save As changes and passed all 16 Debug CTest targets on Windows with RTX 3070. Document tests passed; native editor/HUD input and readback passed 28 checks, recorded in `Build/Evidence/NativeUI/UIVerification.json`. The combined `Cache/Enhancement/FinalEditor.png` capture was inspected with the world rendered inside the central dock viewport, rather than behind the authoring panels.

The subsequent runtime-settings rejection message adds two native checks for persistent visible feedback, dismissal and preservation of valid grading history; that addition requires a fresh native test run. No staging, commits or pushes were performed by the UI agent.

This review does not establish whole-game UI parity, complete editor production readiness, frame-rate improvement or macOS/Linux support.
