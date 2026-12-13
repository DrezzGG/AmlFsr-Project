#pragma once
#include <EGL/egl.h>
void InstallRenderTraceHooks(void* glHandle);
void DisableRenderTraceCapture();
bool AppendRenderTraceDiagnostic();
void InstallRenderWareTraceHooks(void* gameHandle);
// 0=idle, 1=collecting gameplay log, 2=log snapshot finished.
void SetRenderTraceStatus(int status);
void EndSceneResolutionRedirectAtFrameBoundary();
void SceneResolutionRedirectCapturePresentBoundary();
void SceneResolutionRedirectOnSuccessfulPresent();
void RenderTraceOnSwapBegin(EGLDisplay display,EGLSurface surface);
void RenderTraceOnSwapEnd(bool success);
void AbandonRenderTraceContext(EGLContext context);
// Abort an in-flight low-resolution scene when the same EGL context is attached to a different draw surface.
void SceneResolutionRedirectOnEglSurfaceTransition(EGLContext context, EGLSurface previousSurface, EGLSurface newSurface);
// Restore the native target before an EGL context is detached or switched away.
void SceneResolutionRedirectOnEglContextDetaching(EGLContext context);
// Mark plugin-owned GL calls so the RenderWare hooks do not remap or record them.
bool BeginRenderTraceInternalGL();
void EndRenderTraceInternalGL(bool previousState);
