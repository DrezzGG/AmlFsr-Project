# GTA SA Android RenderWare reverse-engineering notes

This file records the external reference used to interpret RenderWare target lifecycle events. It is a research note, not copied implementation code.

## Reference project

- Repository: https://github.com/Almamu/gtasa-android-matching
- License stated by that repository: GNU GPL-3.0
- Its README identifies its target binary as GTA San Andreas Android v2.10.
- Relevant reference files:
  - src/RWMBR/SDK/rq/RQRenderTarget.h
  - src/RWMBR/SDK/rq/es2/RQES2Texture.cpp
  - src/RWMBR/SDK/rq/RenderQueue.h
  - src/RWMBR/SDK/gl2toes2/EmuRenderTarget.cpp

## Lifecycle model used by our diagnostics

The reference implementation describes this broad sequence:

1. RQRenderTarget::Create(...) constructs a target object and queues rqTargetCreate with its object pointer.
2. RQRenderTarget::Select(target, force) queues rqTargetSelect when the selected target changes or force is true.
3. RQRenderTarget::Delete(target) first queues a selection of NULL when the object being deleted is currently selected, then queues rqTargetDelete.
4. The alternate-render-target resize path can delete the previous backTarget and create a replacement when render dimensions change.

The current diagnostic trace therefore labels command IDs 26/27/28 as create/select/delete and records their first payload word as an opaque object pointer. It does not dereference that pointer, patch RenderWare memory, or assume that a pointer is never reused.

## Compatibility and licensing guardrails

The reference project targets v2.10. Our runtime binary/version and ABI must be verified independently before applying version-specific offsets, layouts, or function bodies. The reference is used to understand command semantics and expected ordering only; no GPL implementation code is copied into this project by this note. If future work incorporates code from that GPL-3.0 project, the licensing impact must be reviewed before distribution.

## Why this matters to FSR

An old RenderWare scene target can legitimately be retired during a resize. A deleted FBO name must not be treated as a valid destination. FSR should only retarget after the current RenderWare object, active EGL context/surface, framebuffer completeness, and dimensions all agree. The lifecycle timeline is diagnostic evidence; it does not itself authorize a retarget.
