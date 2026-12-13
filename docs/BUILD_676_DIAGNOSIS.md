# AML FSR Build 676 — Diagnostic Notes

Date: 2026-12-13
Target: GTA San Andreas Android, ARM32 / OpenGL ES 3.2
Baseline: Build 674 (commit 3691090349e35c5ed66cd5b616b95f194b578981)
Build 676 source commit: 7ea7e98cde1fd5e7b274902180f77b7388c3d4a6

## Findings from the Build 674 device trace

- EGL context was created and OpenGL ES 3.2 was verified on PowerVR Rogue GE8320.
- 600 successful eglSwapBuffers boundaries were captured.
- RenderWare scene redirect: 600 attempts, 600 activations.
- FSR completed 599 frames, with 0 FSR failures.
- 599/599 present-boundary re-arm attempts succeeded.
- Scene destination and present framebuffer correlation reported YES.
- CPU-side submission averaged about 52 ms/frame in the captured samples.
- Most of that measured CPU submission time was attributed to state-query/setup (about 47–55 ms/frame). This is CPU submission timing, not GPU execution timing, and is not by itself proof of the game's loading delay.

## Build 676 change

No rendering decisions, shader code, render scale, redirect rules, or GL state behavior were changed.

The FSR CPU timing diagnostic now splits the existing state-query/setup interval into:
1. GL state capture (queries and error check)
2. Source texture/sampler setup
3. Uniform-buffer setup

This is instrumentation only. It is intended to identify which setup block contributes most to the measured CPU overhead before attempting a performance optimization.

## Device validation still required

After installing Build 676, launch the game and allow loading to continue long enough to determine whether it eventually reaches gameplay. Then upload the fresh `AmlFsr-Diagnostic.log`.

Look for the new line:

`State setup breakdown ms/frame: capture=... texture-setup=... uniform-buffer=...`

Do not treat the existing `AmlFsr.log` as a runtime performance trace; it records settings and initialization status. The runtime timing breakdown is written to `AmlFsr-Diagnostic.log`.

## Current limitations

- Build success does not prove device-side visual correctness.
- The 3% loading report is currently classified as very slow / not yet confirmed stuck.
- No claim is made that Build 676 fixes loading time or increases FPS.
