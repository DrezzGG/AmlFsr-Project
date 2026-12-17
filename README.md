# AML FSR Project

**Experimental AMD FidelityFX Super Resolution 1 integration for GTA: San Andreas Android through Android Mod Loader (AML).**

The project explores rendering the game's 3D RenderWare scene at a reduced internal resolution, upscaling it with FSR 1 EASU, applying RCAS sharpening, and presenting the result while preserving the game's HUD and interface.

> **Status: experimental community continuation.** The current source baseline is available on `main` for study and further development. It is not a finished release. A successful CI build does not prove that the in-game image is correct or stable.

## Project goals

- Capture the intended RenderWare 3D scene target without taking ownership of unrelated game/UI rendering.
- Process eligible scene frames using FSR 1 EASU upscaling and RCAS sharpening.
- Present the processed scene to the correct framebuffer.
- Preserve the HUD, radar, menus, text, and other overlays.
- Recover safely from EGL context/surface changes, invalid framebuffer state, and unsupported rendering conditions.

## Current implementation

The current baseline includes:

- FSR 1 EASU + RCAS compute-shader integration and a script to embed shader sources.
- OpenGL ES 3.2 rendering integration.
- AML plugin initialization and SAUtils settings integration.
- Quality presets (Ultra Quality, Quality, Balanced, and Performance), render-scale and sharpness configuration.
- Configuration persistence in `Configs/net.drezzamlfsr.ini`.
- EGL context/surface lifecycle handling and RenderWare/framebuffer tracing.
- Bounded diagnostic capture for frame presentation, FBO state, pause/resume transitions, and preset-change recovery.
- Android NDK build workflow targeting the ARM32 `armeabi-v7a` library.

These are implementation features, not a claim that every path has been validated on-device.

## Validation status and known issue

GitHub Actions completed successfully for the diagnostic baseline on **15 December 2026**. The workflow builds the ARM32 native library and verifies the expected build outputs. This confirms that the CI build pipeline completed; it does **not** establish visual correctness, runtime stability, or a performance improvement.

A known issue still requires an on-device fix and verification:

- Changing the FSR preset during gameplay can leave the 3D world image no longer updating while the HUD or radar continues to update.
- EGL pause/resume and scene-target recovery handling has been added, but it must not be treated as a confirmed fix for every preset-change or lifecycle case.
- Preset-callback and frame-recovery diagnostics are available to help determine whether the settings callback ran and whether the render path re-armed correctly.

**Do not describe this issue as solved until a device test shows the 3D world continuing to animate after changing presets, with the HUD and radar still composing correctly.** A pause/resume workaround, a successful compile, a shader self-test, or a log showing that FSR processing ran is not sufficient proof.

No FPS gain, image-quality gain, or broad device compatibility claim is made without repeatable measurements.

## Main development areas

| File or directory | Purpose |
|---|---|
| `main.cpp` | AML entry point, initialization, settings integration, and diagnostics |
| `egl_hook.cpp` | EGL hooks and frame/present lifecycle |
| `fsr_engine.cpp/.h` | FSR processing and EASU/RCAS execution |
| `render_trace.cpp/.h` | RenderWare scene target, framebuffer, and recovery diagnostics |
| `renderer_config.cpp/.h` | Presets, render scale, sharpness, mode generation, and configuration persistence |
| `loading_diagnostics.cpp/.h` | Startup/loading diagnostics |
| `third_party/amd_fsr/` | FSR reference/source files; retain their applicable license notices |
| `tools/embed_fsr.py` | Generates the embedded FSR shader header |
| `docs/` | Engineering and reverse-engineering notes |
| `Android.mk`, `Application.mk` | Android NDK build configuration |
| `.github/workflows/build.yml` | GitHub Actions build workflow |

## Build

The repository uses Android NDK `ndk-build`. The GitHub Actions workflow:

1. Sets up Android NDK r27c.
2. Downloads the required Android Mod Loader, SAUtils, and AML PSDK sources.
3. Checks required project/dependency files.
4. Runs `tools/embed_fsr.py` to generate `fsr_shaders_embedded.h`.
5. Builds the native plugin and verifies the ARM32 output.
6. Publishes the `AML-FSR-ARM32` workflow artifact.

To build from GitHub, open **Actions → Build AML FSR → Run workflow**. Pushes to `main` also trigger the workflow.

The current workflow publishes `output/libSaFsr32.so` plus the loading and resume/FBO diagnosis reports. **The workflow does not currently publish a verified ARM64 library.** Do not assume ARM64 support from the presence of an ABI setting elsewhere in the project.

## Device testing and diagnostics

The primary development target is GTA: San Andreas for Android with AML, using OpenGL ES 3.2. The PowerVR Rogue GE8320 is the primary recorded test GPU; other GPUs, drivers, game builds, and Android versions need separate validation.

For a useful test report:

1. Record the exact artifact/commit, game build, AML version, Android version, GPU, and ABI.
2. Launch the game and confirm that the world, HUD, radar, and menus are visible.
3. Test normal gameplay, each FSR preset, and render-scale/sharpness changes.
4. Test pause/resume, menu transitions, scene changes, and framebuffer/context recreation.
5. After a preset change, verify that the 3D world keeps updating—not only the HUD or radar.
6. Preserve and share `AmlFsr.log` and `AmlFsr-Diagnostic.log`, together with the reproduction steps.

Keep original log contents and timestamps intact. Prefer a short, reproducible test with clear before/after evidence over a large unstructured log dump.

## Contribution guide

- Start from the latest `main` branch and make focused changes in a separate feature or diagnostic branch.
- Explain the observed problem, the hypothesis, and the evidence for each rendering change.
- Keep diagnostic instrumentation bounded and avoid unnecessary per-frame work in normal gameplay.
- Do not reuse stale EGL contexts, surfaces, framebuffer IDs, or attachments after lifecycle changes.
- Verify both scene continuity and HUD composition on a device before marking a rendering fix complete.
- Include the exact build/commit and relevant logs in pull requests.
- Preserve third-party license notices and document any added dependency.

The default branch, `main`, is the canonical integration baseline. New work should be proposed against `main` so maintainers and contributors have one shared starting point.

## Credits and disclaimer

- **Drezz** — project author.
- **Android Mod Loader contributors** — plugin framework.
- **SAUtils contributors** — settings and utility integration.
- **AMD** — FidelityFX Super Resolution 1 technology.

This is an independent community project and is not affiliated with, endorsed by, or supported by Rockstar Games or AMD. Grand Theft Auto and Rockstar Games are trademarks of their respective owners. FidelityFX is a trademark of Advanced Micro Devices, Inc.

## License

See [LICENSE](LICENSE) for the repository license. Third-party components may carry separate license terms; check their notices before modification or redistribution.
