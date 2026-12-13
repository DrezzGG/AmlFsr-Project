#pragma once
#include <GLES3/gl31.h>

// Compiles the vendored SGSR1 fragment shader on the current EGL/GLES context.
// This is a shader-stage milestone; it does not yet redirect GTA SA's scene.
bool GSR_CompileProgram();
void GSR_ShutdownProgram();
GLuint GSR_GetProgram();
const char* GSR_GetLastError();
// Applies persisted SGSR1 tuning uniforms while preserving the caller GL program binding.
bool GSR_ApplySettings();
