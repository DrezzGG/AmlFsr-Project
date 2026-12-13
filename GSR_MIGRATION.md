# FSR to GSR1 migration

## Working branch
`gsr/migration-v0.1`

## Migration strategy

- Keep the existing FSR implementation and RenderWare/EGL tracing intact as the reference baseline during the port.
- Introduce SGSR1 as a separate fragment-shader pipeline; do not rename the FSR compute engine and claim it is GSR.
- Reuse only verified lifecycle, EGL context, diagnostics, and scene-boundary investigation code after reviewing each integration point.
- Preserve Qualcomm Innovation Center's BSD-3-Clause notice for the vendored shader.

## SGSR1 shader integration checks

The upstream mobile shader currently declares GLSL ES 3.00 while using `textureGather`. The port must validate the required GLSL ES version on the target driver and use a compatible shader version. The component selector passed to `textureGather` must be a compile-time constant; the upstream local runtime variable `mode` must be reviewed before compiling the port.

Target device: PowerVR Rogue GE8320, OpenGL ES 3.2. Compatibility and performance are unverified until on-device tests.

## v0.1 milestones

1. Vendor upstream SGSR1 shader and license.
2. Build an isolated GLES fragment program with compile/link diagnostics.
3. Add a full-screen pass with explicit input/output texture and framebuffer state preservation.
4. Connect only the verified GTA SA scene target; keep UI/HUD at native resolution.
5. Add presets and runtime diagnostics after the pass is visually verified.

No performance claim is made before measurement on the target device.


## Ported FSR foundations

- AML/SAUtils settings UI pattern, author entry, callbacks, and auto-save behavior.
- Shared config path resolver and diagnostics/session infrastructure.
- EGL context lifecycle and RenderWare scene investigation remain shared foundations.
- GSR has its own config file (`Configs/net.drezzamlgsr.ini`) and a dedicated `GSR Setting` tab.
- FSR compute shaders and EASU/RCAS processing are not reused by SGSR1.

The settings UI/config is implemented, but Enable/Preset controls are not yet connected to a live scene pass. Do not treat the menu or successful native compilation as proof of active upscaling.
