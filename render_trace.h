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
void SceneResolutionRedirectMarkPresetChangeForResume(bool fsrEnabled);
void SceneResolutionRedirectApplyPendingPresetResumeRecovery();
void RenderTraceOnSwapBegin(EGLDisplay display,EGLSurface surface);
void RenderTraceOnSwapEnd(bool success);
void AbandonRenderTraceContext(EGLContext context);
void SceneResolutionRedirectOnEglContextDetaching(EGLContext context);
void SceneResolutionRedirectOnEglSurfaceTransition(
    EGLContext context, EGLSurface previousSurface, EGLSurface newSurface);
void SceneResolutionRedirectOnEglContextLost(EGLContext context);
void SceneResolutionRedirectOnPresentationGap(
    EGLContext context, EGLSurface surface, unsigned long long gapMs);
