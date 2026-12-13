#include "gsr_engine.h"
#include "gsr_shader_embedded.h"
#include "gsr_config.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>

static GLuint g_gsrProgram = 0;
static char g_gsrError[1024] = "SGSR1 program not compiled";

static const char* kGsrVertexShader =
    "#version 310 es\n"
    "precision highp float;\n"
    "layout(location=0) in vec2 aPosition;\n"
    "layout(location=0) out highp vec4 in_TEXCOORD0;\n"
    "void main(){ vec2 uv=aPosition*0.5+0.5; "
    "in_TEXCOORD0=vec4(uv,0.0,1.0); gl_Position=vec4(aPosition,0.0,1.0); }\n";

static GLuint CompileStage(GLenum type, const char* source, const char* label)
{
    GLuint shader = glCreateShader(type);
    if (!shader) {
        snprintf(g_gsrError, sizeof(g_gsrError), "%s: glCreateShader failed (0x%x)", label, glGetError());
        return 0;
    }
    glShaderSource(shader, 1, &source, NULL);
    glCompileShader(shader);
    GLint ok = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok != GL_TRUE) {
        GLsizei length = 0;
        glGetShaderInfoLog(shader, sizeof(g_gsrError)-1, &length, g_gsrError);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

bool GSR_CompileProgram()
{
    if (g_gsrProgram) return true;
    const char* version = (const char*)glGetString(GL_VERSION);
    int major = 0, minor = 0;
    if (!version || !strstr(version, "OpenGL ES ") ||
        sscanf(strstr(version, "OpenGL ES ") + 10, "%d.%d", &major, &minor) != 2 ||
        major < 3 || (major == 3 && minor < 1)) {
        snprintf(g_gsrError, sizeof(g_gsrError), "GLES 3.1+ context required; version=%s", version ? version : "NULL");
        return false;
    }

    GLuint vs = CompileStage(GL_VERTEX_SHADER, kGsrVertexShader, "SGSR1 vertex");
    if (!vs) return false;
    GLuint fs = CompileStage(GL_FRAGMENT_SHADER, kGsrFragmentShader, "SGSR1 fragment");
    if (!fs) { glDeleteShader(vs); return false; }

    GLuint program = glCreateProgram();
    if (!program) {
        glDeleteShader(vs); glDeleteShader(fs);
        snprintf(g_gsrError, sizeof(g_gsrError), "glCreateProgram failed");
        return false;
    }
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glLinkProgram(program);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint linked = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (linked != GL_TRUE) {
        GLsizei length = 0;
        glGetProgramInfoLog(program, sizeof(g_gsrError)-1, &length, g_gsrError);
        glDeleteProgram(program);
        return false;
    }
    g_gsrProgram = program;
    snprintf(g_gsrError, sizeof(g_gsrError), "OK");
    return true;
}

void GSR_ShutdownProgram()
{
    if (g_gsrProgram) glDeleteProgram(g_gsrProgram);
    g_gsrProgram = 0;
}
GLuint GSR_GetProgram() { return g_gsrProgram; }
const char* GSR_GetLastError() { return g_gsrError; }

bool GSR_ApplySettings()
{
    if (!g_gsrProgram) {
        snprintf(g_gsrError, sizeof(g_gsrError), "SGSR1 program is not compiled");
        return false;
    }
    GLint oldProgram = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &oldProgram);
    glUseProgram(g_gsrProgram);
    const GLint sharpness = glGetUniformLocation(g_gsrProgram, "uEdgeSharpness");
    const GLint threshold = glGetUniformLocation(g_gsrProgram, "uEdgeThreshold");
    if (sharpness >= 0)
        glUniform1f(sharpness, (float)GetGSREdgeSharpness() / 100.0f);
    if (threshold >= 0)
        glUniform1f(threshold, (float)GetGSREdgeThreshold() / 255.0f);
    glUseProgram((GLuint)oldProgram);
    GLenum error = glGetError();
    if (error != GL_NO_ERROR) {
        snprintf(g_gsrError, sizeof(g_gsrError), "Applying SGSR1 settings failed: GL=0x%x", error);
        return false;
    }
    snprintf(g_gsrError, sizeof(g_gsrError), "OK");
    return true;
}
