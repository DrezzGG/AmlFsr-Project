# AML FSR Project — DISCONTINUED

**Status: DISCONTINUED — development is paused indefinitely.**

This repository contains the source code and development history of an experimental Android Mod Loader (AML) graphics plugin exploring AMD FidelityFX Super Resolution 1 (FSR 1) integration in Grand Theft Auto: San Andreas for Android.

> **Please read:** This project is discontinued, not completed. The code is published publicly so other developers can study it, fork it, debug it, or continue development. It is not presented as a stable release.

## Why development stopped

Development was discontinued for two main reasons:

1. The project became substantially more difficult than originally expected. Integrating an upscaler into the game's RenderWare/OpenGL ES rendering path requires careful handling of scene capture, framebuffer ownership, EGL state, frame sequencing, HUD composition, and runtime recovery.
2. The project was being developed with limited resources: an entry-level Android phone and the free ChatGPT experience. Those constraints made the repeated source investigation, debugging, build iteration, and device validation needed for this project difficult to sustain.

This is a resource and maintenance decision. It does not mean that the technical approach is impossible, and it does not mean that the remaining work has been solved.

## Project progress at discontinuation

The percentages below are **historical engineering estimates**, not test pass rates, measured performance gains, or proof of completed functionality.

| Workstream | Estimated progress | Status at discontinuation |
|---|---:|---|
| FSR EASU + RCAS engine | 85% | Engine and shader integration are present; live-game output still needs complete validation. |
| RenderWare scene target integration | 60% | Scene redirection and framebuffer diagnostics exist; lifecycle and replacement cases remain. |
| Final framebuffer presentation | 30% | Destination validation and resolve path remain incomplete; final visual output is not accepted as complete. |
| Runtime stability and fallback | 45% | Guarded paths and diagnostics exist; gameplay and recovery testing remain. |
| Configuration and usability | 65% | Presets, configuration, and AML settings integration are present; compatibility and UX checks remain. |
| Release readiness | 20% | Repeatable device validation, compatibility documentation, and release hardening remain. |

**Overall estimated progress: 45%.**

These values are approximate and were not calculated as a strict mathematical average. The project must be treated as unfinished.

## What the code is intended to do

The intended rendering pipeline is:

1. Identify and capture the game's 3D RenderWare scene target.
2. Redirect eligible scene rendering to a reduced internal resolution.
3. Process the captured scene using FSR 1 EASU upscaling.
4. Apply RCAS sharpening.
5. Present the processed scene to the correct final framebuffer.
6. Preserve the game's HUD, menus, text, and other overlays.
7. Fall back safely when the rendering context or target is not valid.

A successful native build or shader self-test does **not** prove that this full pipeline works in the game.

## Source code guide

The repository is public. The following guide is intended to help a future maintainer find the main parts of the implementation. Exact filenames and availability can differ between branches, so inspect the branch tree before making assumptions.

| File or directory | Purpose |
|---|---|
| `.github/workflows/` | GitHub Actions workflows used to build the native plugin and publish CI artifacts. |
| `main.cpp` | AML plugin entry point, initialization, settings integration, and preset-change callback/diagnostics. |
| `egl_hook.cpp` | EGL buffer-swap integration and frame-boundary hooks; coordinates scene-redirection lifecycle and post-present recovery. |
| `fsr_engine.cpp/.h` | FSR processing setup and execution, including the EASU/RCAS path. |
| `renderer_config.cpp/.h` | Runtime configuration, quality presets, render scale, sharpness, and mode-generation state. |
| `render_trace.cpp/.h` | RenderWare/framebuffer tracing and diagnostic state used to investigate scene targets. |
| `loading_diagnostics.cpp/.h` | Startup and loading diagnostics. |
| `third_party/` | Third-party reference/source material. Check the included license notices before modifying or redistributing these files. |
| `tools/` | Development utilities, including shader/source preparation tools where present. |
| `docs/` | Engineering notes and reverse-engineering references. |
| `Android.mk` | Android NDK native build definitions. |
| `Application.mk` | NDK application and ABI configuration. |

### Important implementation areas

- **AML lifecycle:** Start by understanding plugin initialization and the AML/SAUtils integration in `main.cpp`.
- **EGL frame lifecycle:** Study `egl_hook.cpp` before changing when scene redirection begins or ends. The order of operations around buffer swapping matters.
- **Scene capture:** Follow the RenderWare target tracking and framebuffer diagnostics in `render_trace.*`. Do not assume framebuffer IDs remain valid after resize, deletion, or target replacement.
- **FSR processing:** Inspect `fsr_engine.*` and the shader sources. Confirm input/output dimensions, texture formats, dispatch state, and GL state before changing the processing path.
- **Configuration:** Review `renderer_config.*` for preset values and configuration-generation behavior.
- **Diagnostics:** Preserve diagnostic logs and add targeted evidence before attempting broad rendering changes.

## Known unfinished issue

A significant issue remained at discontinuation: changing the FSR preset during gameplay could cause the 3D world image to stop updating while the HUD or radar continued to update. Pausing and resuming the game had been used as a temporary workaround, but this was **not a verified fix**.

A later diagnostic capture showed successful FSR frame processing and matching scene/present framebuffer checks during the captured session. However, that capture did not include a recorded preset-change event. It therefore could not establish that preset-change recovery worked.

A callback diagnostic was added to record whether the preset UI callback ran and whether the FSR mode generation changed. A future maintainer should capture a fresh log while changing a preset and inspect the callback and recovery sequence before altering framebuffer routing or frame-skip behavior.

## Suggested continuation roadmap

1. **Reproduce the preset-change issue:** capture logs from a session that includes an actual in-game preset change.
2. **Trace the callback:** verify the UI callback, mode update, generation increment, and recovery arming in order.
3. **Trace frame recovery:** inspect the frame-boundary, successful-present, and pending-recovery sequence.
4. **Validate scene output:** confirm that the world image updates continuously and that HUD composition remains correct.
5. **Test transitions and failure paths:** include pause/resume, menus, scene changes, target resize/replacement, and invalid EGL/FBO states.
6. **Measure performance:** compare frame time and visual quality on each supported device; do not infer gains from render scale alone.
7. **Prepare a release only after validation:** document tested game/AML versions, Android versions, GPUs, and ABIs.

Do not mark a stage complete based only on compilation, a successful CI run, or a shader self-test. Require reproducible in-game evidence.

## Build and testing notes

The project uses the Android NDK/ndk-build workflow. GitHub Actions may publish downloadable artifacts for successful workflow runs. An artifact is a build output, not proof of runtime correctness.

When continuing development:

1. Check the branch and latest commit before editing.
2. Read the build workflow and NDK configuration before changing toolchain versions or ABIs.
3. Build the intended ABI and inspect the workflow result.
4. Test on a device with the target game and AML installation.
5. Capture `AmlFsr.log` and `AmlFsr-Diagnostic.log`, if those files are enabled in that build.
6. Record the device, GPU, Android version, game version, AML version, build commit, and exact reproduction steps with each report.

The original development target was an ARM32 Android device using a PowerVR Rogue GE8320 GPU and OpenGL ES 3.2. Compatibility with other devices is not guaranteed.

## For future maintainers

- Fork the repository if you want to continue development independently.
- Read the source and documentation before reusing individual components.
- Keep changes small and evidence-driven; avoid unrelated rewrites of game-owned memory or RenderWare internals.
- Preserve fallback behavior and diagnostic instrumentation while investigating rendering state.
- Check the license of this repository and every third-party component before redistribution.
- Clearly document any fixes, tested devices, and known limitations in your own fork.

No ongoing maintenance or support is promised by the original project author.

## Credits and acknowledgements

- Drezz — original project author.
- Android Mod Loader contributors — plugin framework.
- SAUtils contributors — settings and utility integration.
- AMD — FidelityFX Super Resolution 1 technology.
- Reverse-engineering references are documented in `docs/REVERSE_ENGINEERING_REFERENCE.md`.

## Disclaimer

This is an independent community project. It is not affiliated with, endorsed by, or supported by Rockstar Games or AMD. Grand Theft Auto and Rockstar Games are trademarks of their respective owners. FidelityFX is a trademark of Advanced Micro Devices, Inc.

## License

See [LICENSE](LICENSE) for the license applicable to this repository. Third-party components may have their own license terms.
