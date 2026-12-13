# AML FSR Project

**An experimental Android Mod Loader (AML) graphics plugin for Grand Theft Auto: San Andreas Android.**

AML FSR Project explores AMD FidelityFX Super Resolution 1 (FSR 1) integration in the game's RenderWare/OpenGL ES rendering path. The goal is to render eligible 3D scene content at a reduced internal resolution, upscale it with EASU, apply RCAS sharpening, and present the processed frame correctly while preserving the game's HUD and interface.

> **Development status:** experimental. A successful compile or shader self-test does not prove that the final in-game frame is being upscaled. Visual correctness and performance must be confirmed on the target device.

## Central goal

Deliver a stable, configurable FSR 1 rendering path for GTA San Andreas Android that:

1. Captures the intended RenderWare 3D scene target safely.
2. Processes that scene through FSR EASU upscaling and RCAS sharpening.
3. Composites the processed scene into the correct final framebuffer.
4. Preserves HUD, menus, text, and other overlays.
5. Falls back safely whenever the rendering state is not valid.

## Project progress

Progress values below are **engineering estimates**, not test pass rates or claims of finished functionality. They should change only when source checks, CI results, and on-device evidence justify an update.

| Workstream | Progress | Current meaning |
|---|---:|---|
| FSR EASU + RCAS engine | 85% | Engine and shader integration are present; device-wide correctness and final output still need proof. |
| RenderWare scene target integration | 60% | Scene redirection and framebuffer diagnostics exist; target lifecycle and replacement cases remain under validation. |
| Final framebuffer presentation | 30% | Destination validation and resolve path are under development; visible in-game output is not yet accepted as complete. |
| Runtime stability and fallback | 45% | Diagnostics and guarded paths exist; more gameplay and failure-state testing is required. |
| Configuration and usability | 65% | INI configuration and AML settings integration are present; final UX and compatibility checks remain. |
| Release readiness | 20% | Packaging, supported-device matrix, and repeatable end-to-end validation remain. |

**Overall project estimate: 45%.** This is a planning indicator only. It is not a measured FSR performance gain or a declaration that the project is nearly finished.

## Current capabilities

- AMD FidelityFX Super Resolution 1 EASU + RCAS compute-shader integration.
- OpenGL ES 3.2 rendering path.
- AML plugin integration and SAUtils settings support.
- Quality presets: Ultra Quality (85%), Quality (75%), Balanced (67%), and Performance (50%).
- RCAS sharpness configuration with automatic saving.
- Runtime and diagnostic logging, including framebuffer and RenderWare target lifecycle tracing in the diagnostic development line.
- Automatic 900-present diagnostic capture with passive EGL context/surface transition markers and periodic checkpoints; no on-screen GL overlay.
- ARM32 build pipeline. ARM64 output is not currently part of the verified diagnostic artifact.

## Roadmap

### 1. Complete scene capture
- Track the active RenderWare target and its lifecycle.
- Validate EGL context/surface, framebuffer completeness, attachments, viewport, and dimensions.
- Handle target resize, deletion, and replacement without using stale framebuffer IDs.

**Completion evidence:** repeated gameplay captures show the intended 3D scene entering the FSR source target without invalid framebuffer operations.

### 2. Complete FSR processing
- Validate EASU input/output dimensions and dispatch state.
- Validate RCAS output and sharpening configuration.
- Keep shader self-tests separate from proof of live game-frame processing.

**Completion evidence:** repeatable processing of actual scene frames with valid output and no relevant GL errors.

### 3. Complete final presentation
- Resolve the upscaled scene to the correct destination framebuffer.
- Preserve HUD, menus, text, and overlays.
- Verify frame sequencing through buffer swap.
- Keep a safe fallback when any precondition fails.

**Completion evidence:** the game world visibly renders through FSR while UI composition remains correct during normal gameplay and transitions.

### 4. Optimize and harden
- Measure frame time and GPU cost on target hardware.
- Tune render scale and RCAS sharpness based on visual and performance measurements.
- Test configuration changes, scene transitions, resize, pause, menus, and recovery.
- Reduce diagnostic overhead in release builds.

**Completion evidence:** repeatable device tests with documented quality/performance trade-offs and no critical regressions.

### 5. Prepare a release
- Verify clean installation, update, and configuration recovery.
- Document game version, AML version, Android version, GPU, and supported architectures.
- Produce reproducible release artifacts and publish known limitations.

**Completion evidence:** repeatable end-to-end installation and gameplay validation on the documented compatibility matrix.

## Compatibility target

| Component | Development target |
|---|---|
| Game | Grand Theft Auto: San Andreas for Android |
| Mod loader | Android Mod Loader (AML) |
| Graphics API | OpenGL ES 3.2 |
| Primary test GPU | PowerVR Rogue GE8320 |
| Primary test architecture | ARM32 (`armeabi-v7a`) |
| Build system | Android NDK / ndk-build |

Compatibility with other game builds, GPUs, drivers, Android versions, and architectures is not guaranteed until tested.

## Repository layout

```text
.github/workflows/   CI build workflow
docs/                Engineering and reverse-engineering notes
third_party/         Third-party FSR reference/source files
tools/               Shader embedding and development utilities
Android.mk           Native build definition
Application.mk       NDK application configuration
main.cpp             AML plugin entry point
egl_hook.cpp         EGL/OpenGL integration
fsr_engine.*         FSR processing engine
render_trace.*       RenderWare and framebuffer diagnostics
renderer_config.*    Runtime configuration
```

Some files are present only on the active diagnostic development branch. Check the branch before assuming every listed development component exists on the default branch.

## Build and test

GitHub Actions builds the native plugin and publishes downloadable artifacts when the workflow succeeds. Use artifacts from the intended branch and run; do not install an artifact solely because its CI job passed.

## Diagnostic capture behavior

The diagnostic build captures 900 successful presents (typically about 15–45 seconds depending on frame pacing) without drawing a progress overlay over the game. It writes passive EGL context/surface transition markers and periodic checkpoints to `AmlFsr-Diagnostic.log`. The larger bounded event history is intended to retain a pause/resume reproduction during this capture window. A completed CI build is not proof of device stability; pause/resume and visible scene output must still be tested on hardware.

Recommended device-test sequence:

1. Install the artifact that matches the intended test build.
2. Launch GTA San Andreas and verify that the game world, HUD, and menus remain visible.
3. Play through a short scene and test a menu/scene transition.
4. Retrieve `AmlFsr.log` and `AmlFsr-Diagnostic.log` from the game's plugin files directory.
5. Upload the logs with the build number and device details when reporting a problem.

Keep original timestamps and log contents intact. Diagnostic reports display local time in WIB (UTC+7) when available.

## Development and contribution notes

- Keep changes focused and avoid unrelated rewrites of RenderWare or game-owned memory.
- Do not assume a framebuffer ID or RenderWare target remains valid after deletion or resize.
- Record evidence before changing runtime behavior.
- Keep diagnostic instrumentation clearly separated from release behavior.
- Do not copy implementation code from external reverse-engineering projects without checking version compatibility and license obligations.
- Preserve source files, build definitions, workflow files, and user-uploaded diagnostic logs during repository cleanup.

## Credits and acknowledgements

- Drezz — project author.
- Android Mod Loader contributors — plugin framework.
- SAUtils contributors — settings and utility integration.
- AMD — FidelityFX Super Resolution 1 technology.
- Reverse-engineering references are documented separately in `docs/REVERSE_ENGINEERING_REFERENCE.md`.

## Disclaimer

This is an independent community project. It is not affiliated with, endorsed by, or supported by Rockstar Games or AMD. Grand Theft Auto and Rockstar Games are trademarks of their respective owners. FidelityFX is a trademark of Advanced Micro Devices, Inc.

## License

See [LICENSE](LICENSE) for the license applicable to this repository. Third-party components may have their own license terms.
