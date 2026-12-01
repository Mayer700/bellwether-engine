# Native authoring and preview UI

The native editor has a docked hierarchy, inspector, asset browser, lighting controls, console and diagnostic panels. It edits the same `Scene` schema and `ApplyCommands` operations as the agent CLI. This is an authoring milestone; it is not a port of the survival game's HUD, crafting journal or gameplay systems.

## Workflows

- Create an entity, select it, edit its name/transform/model path, then choose **Apply Changes**. Transform inputs keep a draft until applied, avoiding a model reload for every mouse movement. Right-click a transform input to reset its vector.
- Double-click a `.glb` or `.gltf` asset to assign it to the selection, or instantiate it when nothing is selected. Creation and model assignment form a single validated batch. A bad model import cannot leave an empty orphan entity.
- The **Scene & Lighting** dock has Look, Lighting and Camera tabs. Color controls use the shared `ColorGradingControls` widget. Labels sit above full-width sliders so narrow panels remain readable. `Ctrl+click` supports exact entry. Lift accepts negative RGB values; gamma and gain use numeric RGB sliders rather than an inaccurately named color wheel.
- Lighting edits preview live and commit to the scene when the active control is released. Undo restores the scene and the visible lighting draft. Time-of-day lighting presets change the sun and fog without erasing unrelated grading or GI settings.
- `Ctrl+S` saves the scene; `Ctrl+Z` and `Ctrl+Y` undo and redo; `Ctrl+D` duplicates the selected entity; `F` focuses it. A duplicate is one undo operation. Duplication of script attachments reports an explicit pending-command limitation rather than silently dropping the script.
- Save As rejects moving scenes with relative model **or script** references into another folder. Asset relocation is not implemented. Invalid edits and failed opens preserve the current scene and remain visible in the status/console until a successful action clears them.
- Script preview uses an isolated scene owned for the entire Lua runtime lifetime. Stopping it preserves the authoring scene's entity IDs, attachments, renderer settings, path, dirty state and undo history. The current preview supports one scene script; per-entity script lifecycles remain pending.

`EditorUI::GetViewportBounds()` reports the actual central dock rectangle in logical window coordinates. The host converts it to framebuffer pixels for world rendering. It excludes docked panels; UI overlay rendering continues over the full framebuffer.

## Runtime Color Grading Studio

The scene-preview HUD has a compact summary and optional diagnostics. Color Grading Studio opens as a right-anchored, scrollable panel that remains inside the window after resize. It has look presets, reset, exposure/white balance/saturation/contrast, RGB lift/gamma/gain and optical controls. Geometry GI controls describe the software BVH backend and its cost, without claiming hardware RT.

Runtime changes preview immediately and are temporary. The interface states this; the editor saves persistent scene looks. A bounded local history supports Undo/Redo and A/B reference comparison. These operations copy only color-studio fields, preserving camera and sun changes. Hiding the HUD advances an empty ImGui frame, clears stale draw data and releases mouse/keyboard capture. The host uses `WantsMouseInput()` / `WantsKeyboardInput()` to gate world input.

UI typography loads `Fonts/Roboto-Medium.ttf` beside the executable from the pinned ImGui dependency. Missing packaged fonts fall back to ImGui's built-in font; installed OS fonts are not searched. NVRHI draws the atlas with alpha blending and scissor clipping, including vertex-offset support. Native readback captures use the same renderer. A capture failure is reported; it does not return a fabricated image.

## Verification and limits

`EditorDocumentTests.cpp` covers dirty-state restoration, save/open, invalid command rollback, failed preview rollback, branching history, relative model/script Save As protection and shared preview invocation.

`EditorUITests.cpp` drives the actual native ImGui widgets using mouse and keyboard events. It checks creation, renaming, keyboard undo/redo, atomic duplication, invalid inspector edits, persistent error feedback, grading commit/undo/draft synchronization, an updating Lua preview, dirty close/cancel, runtime grade history/comparison, input capture, hidden-frame clearing, resize bounds, viewport separation and clean NVRHI shutdown. It writes GPU readback images plus `UIVerification.json` into the selected evidence directory. The first resize test only checked `DisplaySize`; visual inspection found the studio was mostly offscreen. The regression now asserts the actual window rectangle is fully within 800×600.

Windows/RTX 3070 native tests have run. Other platforms and HiDPI execution remain unverified. Interactive transform gizmos, native file pickers, multi-selection, complete per-entity simulation and survival-game UI parity are still pending. UI-only readbacks demonstrate UI rendering; combined world-and-UI captures are separate host verification.
