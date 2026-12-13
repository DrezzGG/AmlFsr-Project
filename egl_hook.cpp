#include <mod/amlmod.h>
#include <mod/logger.h>
#include <EGL/egl.h>
#include <GLES3/gl32.h>
#include <cstring>
#include <cstdio>
#include <cerrno>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <time.h>
#include "renderer_config.h"
#include "fsr_engine.h"
#include "render_trace.h"

// Start each plugin load with a clean diagnostic session. The previous
// append-only log could contain several launches and make old redirect counters
// look like results from the current build/device run.
void BeginDiagnosticSession()
{
    char path[1200] = {};
    if (!GetRendererFilePath("AmlFsr-Diagnostic.log", path, sizeof(path))) {
        if (logger) logger->Error("[AML FSR] DIAGNOSTIC_SESSION_PATH_ERROR");
        return;
    }
    FILE* file = fopen(path, "w");
    if (!file) {
        if (logger) logger->Error("[AML FSR] DIAGNOSTIC_SESSION_OPEN_ERROR: %s errno=%d", path, errno);
        return;
    }
    const time_t now = time(NULL);
    const time_t wibEpoch = now + 7 * 60 * 60;
    struct tm utcTime = {}, wibTime = {};
    char utcText[32] = {}, wibText[32] = {};
    if (gmtime_r(&now, &utcTime))
        strftime(utcText, sizeof(utcText), "%Y-%m-%d %H:%M:%S", &utcTime);
    if (gmtime_r(&wibEpoch, &wibTime))
        strftime(wibText, sizeof(wibText), "%Y-%m-%d %H:%M:%S", &wibTime);
    fprintf(file, "[AML FSR Diagnostic Session]\n");
    fprintf(file, "Started UTC: %s\n", utcText[0] ? utcText : "UNAVAILABLE");
    fprintf(file, "Started WIB (UTC+7): %s\n", wibText[0] ? wibText : "UNAVAILABLE");
    fprintf(file, "Started Unix time: %lld\n", (long long)now);
    fprintf(file, "Each file now contains one plugin-load session only.\n");
    const bool flushOk = fflush(file) == 0;
    const int closeResult = fclose(file);
    if (logger && (!flushOk || closeResult != 0))
        logger->Error("[AML FSR] DIAGNOSTIC_SESSION_WRITE_ERROR: flush=%s close=%d errno=%d",
            flushOk ? "OK" : "FAILED", closeResult, errno);
}

static void AppendRuntimeCapabilities(bool computeAttempted, bool computeReady, const char* computeError)
{
    char path[1200] = {};
    if (!GetRendererFilePath("AmlFsr-Diagnostic.log", path, sizeof(path))) { if (logger) logger->Error("[AML FSR] DIAGNOSTIC_APPEND_PATH_ERROR: runtime capabilities"); return; }
    FILE* file = fopen(path, "a");
    if (!file) { if (logger) logger->Error("[AML FSR] DIAGNOSTIC_APPEND_OPEN_ERROR: %s errno=%d", path, errno); return; }

    const char* shading = (const char*)glGetString(GL_SHADING_LANGUAGE_VERSION);
    const char* extensions = (const char*)glGetString(GL_EXTENSIONS);
    GLint maxTexture = 0, maxImageUnits = 0, maxComputeTextureUnits = 0;
    GLint maxComputeInvocations = 0, maxComputeCount[3] = {}, maxComputeSize[3] = {};
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTexture);
    glGetIntegerv(GL_MAX_IMAGE_UNITS, &maxImageUnits);
    glGetIntegerv(GL_MAX_COMPUTE_TEXTURE_IMAGE_UNITS, &maxComputeTextureUnits);
    glGetIntegerv(GL_MAX_COMPUTE_WORK_GROUP_INVOCATIONS, &maxComputeInvocations);
    // Android exposes this GLES 3.1+ entry point through eglGetProcAddress
    // on some drivers; a direct symbol reference can fail ARM32 linking.
    typedef void (GL_APIENTRYP GetIntegeriVFn)(GLenum, GLuint, GLint*);
    GetIntegeriVFn getIntegeriV =
        (GetIntegeriVFn)eglGetProcAddress("glGetIntegeri_v");
    if (getIntegeriV)
    {
        getIntegeriV(GL_MAX_COMPUTE_WORK_GROUP_COUNT, 0, &maxComputeCount[0]);
        getIntegeriV(GL_MAX_COMPUTE_WORK_GROUP_COUNT, 1, &maxComputeCount[1]);
        getIntegeriV(GL_MAX_COMPUTE_WORK_GROUP_COUNT, 2, &maxComputeCount[2]);
        getIntegeriV(GL_MAX_COMPUTE_WORK_GROUP_SIZE, 0, &maxComputeSize[0]);
        getIntegeriV(GL_MAX_COMPUTE_WORK_GROUP_SIZE, 1, &maxComputeSize[1]);
        getIntegeriV(GL_MAX_COMPUTE_WORK_GROUP_SIZE, 2, &maxComputeSize[2]);
    }

    fprintf(file, "\n[OpenGL ES 3.2 Compute Capability]\n");
    fprintf(file, "GLSL version: %s\n", shading ? shading : "NOT AVAILABLE");
    fprintf(file, "Context role: bootstrap EGL context; live render context is validated separately\n");
    fprintf(file, "FSR shader initialization on this context: %s\n",
        computeReady ? "SUCCESS" : (computeAttempted ? "FAILED" : "DEFERRED"));
    fprintf(file, "FSR shader initialization for live game rendering: %s\n",
        computeAttempted ? (computeReady ? "SUCCESS" : "FAILED") : "DEFERRED");
    if (!computeAttempted && computeError && computeError[0])
        fprintf(file, "Initialization note: %s\n", computeError);
    else if (computeAttempted && !computeReady)
        fprintf(file, "FSR initialization error: %s\n", (computeError && computeError[0]) ? computeError : "no error string");
    fprintf(file, "GL_MAX_TEXTURE_SIZE: %d\nGL_MAX_IMAGE_UNITS: %d\n", maxTexture, maxImageUnits);
    fprintf(file, "GL_MAX_COMPUTE_TEXTURE_IMAGE_UNITS: %d\n", maxComputeTextureUnits);
    fprintf(file, "GL_MAX_COMPUTE_WORK_GROUP_INVOCATIONS: %d\n", maxComputeInvocations);
    fprintf(file, "GL_MAX_COMPUTE_WORK_GROUP_COUNT: %d, %d, %d\n",
        maxComputeCount[0], maxComputeCount[1], maxComputeCount[2]);
    fprintf(file, "GL_MAX_COMPUTE_WORK_GROUP_SIZE: %d, %d, %d\n",
        maxComputeSize[0], maxComputeSize[1], maxComputeSize[2]);
    fprintf(file, "GL_EXT_color_buffer_float: %s\n",
        (extensions && strstr(extensions, "GL_EXT_color_buffer_float")) ? "YES" : "NO");
    fprintf(file, "GL_EXT_color_buffer_half_float: %s\n",
        (extensions && strstr(extensions, "GL_EXT_color_buffer_half_float")) ? "YES" : "NO");
    bool flushOk = fflush(file) == 0; int closeResult = fclose(file);
    if (logger && (!flushOk || closeResult != 0)) logger->Error("[AML FSR] DIAGNOSTIC_APPEND_WRITE_ERROR: capabilities flush=%s close=%d errno=%d", flushOk ? "OK" : "FAILED", closeResult, errno);
}

static bool g_contextProbeDone = false;
static EGLContext g_lastObservedContext = EGL_NO_CONTEXT;
static EGLContext g_pendingDestroyedContext = EGL_NO_CONTEXT;
static bool g_renderTraceInstalled = false;
static const unsigned int kRenderTraceCaptureFrames = 240;
static unsigned int g_presentedFrames = 0;
static bool g_traceSnapshotWritten = false;
static int g_logSaveState = 0;
static bool g_fsrSelfTestDone = false;
static bool g_fsrSelfTestPassed = false;
static char g_fsrSelfTestDetails[256] = "NOT RUN";

static EGLint g_presentSurfaceWidth = 0, g_presentSurfaceHeight = 0;
static GLint g_presentDrawFbo = -1, g_presentReadFbo = -1;
static GLint g_presentViewport[4] = {};
static GLint g_presentScissor[4] = {};
static GLint g_presentSampleBuffers = -1, g_presentSamples = -1;
static GLint g_presentRedBits = -1, g_presentGreenBits = -1;
static GLint g_presentBlueBits = -1, g_presentAlphaBits = -1;
static GLint g_presentDepthBits = -1, g_presentStencilBits = -1;
static GLenum g_presentGlError = GL_NO_ERROR;
// Completion text is shown once after the capture is finalized; never issue
// permanent diagnostic GL clears on every gameplay frame.
static bool g_diagnosticCompletionOverlayPresented = false;
static unsigned long long g_lastPresentTimestampNs = 0;
static unsigned long long g_presentIntervalTotalNs = 0;
static unsigned long long g_presentIntervalMinNs = 0;
static unsigned long long g_presentIntervalMaxNs = 0;
static unsigned int g_presentIntervalSamples = 0;
static unsigned int g_presentIntervalsOver33Ms = 0;
static unsigned int g_presentIntervalsOver50Ms = 0;
static unsigned int g_presentIntervalsOver100Ms = 0;

static unsigned long long GetPresentMonotonicNs()
{
    struct timespec ts = {};
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
    return (unsigned long long)ts.tv_sec * 1000000000ULL +
           (unsigned long long)ts.tv_nsec;
}

static void RecordSuccessfulPresentInterval()
{
    const unsigned long long now = GetPresentMonotonicNs();
    if (!now) return;
    if (g_lastPresentTimestampNs && now >= g_lastPresentTimestampNs) {
        const unsigned long long delta = now - g_lastPresentTimestampNs;
        if (g_presentIntervalSamples == 0 || delta < g_presentIntervalMinNs)
            g_presentIntervalMinNs = delta;
        if (delta > g_presentIntervalMaxNs) g_presentIntervalMaxNs = delta;
        g_presentIntervalTotalNs += delta;
        ++g_presentIntervalSamples;
        if (delta > 33333333ULL) ++g_presentIntervalsOver33Ms;
        if (delta > 50000000ULL) ++g_presentIntervalsOver50Ms;
        if (delta > 100000000ULL) ++g_presentIntervalsOver100Ms;
    }
    g_lastPresentTimestampNs = now;
}


// Draw a persistent diagnostic label directly onto the presented game frame.
// Uses scissored color clears, so it does not depend on GTA HUD symbols/fonts.
static unsigned char DiagnosticGlyphRow(char c, int row)
{
    static const unsigned char glyphs[][7] = {
        {14,17,17,31,17,17,17}, // a
        {30,17,17,17,17,17,30}, // d
        {31,16,16,30,16,16,31}, // e
        {14,17,16,23,17,17,14}, // g
        {17,17,17,31,17,17,17}, // h
        {4,4,4,4,4,4,4},        // i
        {16,16,16,16,16,16,31},// l
        {17,25,21,19,17,17,17},// n
        {14,17,17,17,17,17,14},// o
        {15,16,16,14,1,1,30},  // s
        {17,17,17,17,17,17,14},// u
        {14,17,19,21,25,17,14},// 0
        {4,12,4,4,4,4,14},     // 1
        {14,17,1,2,4,8,31},    // 2
        {30,1,1,14,1,1,30},    // 3
        {2,6,10,18,31,2,2},    // 4
        {31,16,16,30,1,1,30},  // 5
        {14,16,16,30,17,17,14},// 6
        {31,1,2,4,8,8,8},      // 7
        {14,17,17,14,17,17,14},// 8
        {14,17,17,15,1,1,14},  // 9
        {25,25,2,4,8,19,19},   // %
        {0,0,0,0,0,0,0}        // space
    };
    int index = -1;
    switch (c) {
        case 'a': case 'A': index=0; break;
        case 'd': case 'D': index=1; break;
        case 'e': case 'E': index=2; break;
        case 'g': case 'G': index=3; break;
        case 'h': case 'H': index=4; break;
        case 'i': case 'I': index=5; break;
        case 'l': case 'L': index=6; break;
        case 'n': case 'N': index=7; break;
        case 'o': case 'O': index=8; break;
        case 's': case 'S': index=9; break;
        case 'u': case 'U': index=10; break;
        case '0': index=11; break; case '1': index=12; break;
        case '2': index=13; break; case '3': index=14; break;
        case '4': index=15; break; case '5': index=16; break;
        case '6': index=17; break; case '7': index=18; break;
        case '8': index=19; break; case '9': index=20; break;
        case '%': index=21; break; case ' ': index=22; break;
        default: return 0;
    }
    return (index >= 0 && row >= 0 && row < 7) ? glyphs[index][row] : 0;
}

// Diagnostic-only status overlay. Keep it on the game's default draw framebuffer
// using the established scissored-clear path: no private FBO, texture, or
// glBlitFramebuffer state is introduced at the presentation boundary. The
// bounded capture window makes this temporary diagnostic cost acceptable.
static const int kDiagnosticOverlayWidth = 352;
static const int kDiagnosticOverlayHeight = 36;
static const int kDiagnosticOverlayScale = 3;
static const int kDiagnosticOverlayCharAdvance = 18;
static const int kDiagnosticOverlayPadding = 6;
static GLuint g_diagnosticOverlayTexture = 0;
static GLuint g_diagnosticOverlayFramebuffer = 0;
static EGLContext g_diagnosticOverlayContext = EGL_NO_CONTEXT;
static char g_diagnosticOverlayCachedMessage[40] = {};
static unsigned char g_diagnosticOverlayPixels[
    kDiagnosticOverlayWidth * kDiagnosticOverlayHeight * 4] = {};
typedef void (GL_APIENTRYP PFN_DREZZ_DIAGNOSTIC_BLIT_FRAMEBUFFER)(
    GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum);
static PFN_DREZZ_DIAGNOSTIC_BLIT_FRAMEBUFFER g_diagnosticBlitFramebuffer = NULL;

class DiagnosticInternalGLScope
{
    bool previousState;
public:
    DiagnosticInternalGLScope() : previousState(BeginRenderTraceInternalGL()) {}
    ~DiagnosticInternalGLScope() { EndRenderTraceInternalGL(previousState); }
    DiagnosticInternalGLScope(const DiagnosticInternalGLScope&) = delete;
    DiagnosticInternalGLScope& operator=(const DiagnosticInternalGLScope&) = delete;
};

static bool EnsureDiagnosticOverlayTarget()
{
    DiagnosticInternalGLScope internalGl;
    const EGLContext context = eglGetCurrentContext();
    if (context == EGL_NO_CONTEXT) return false;
    if (g_diagnosticOverlayContext != context) {
        // GL object names belong to their creating context. Do not delete names
        // from a previous context while another context is current.
        g_diagnosticOverlayTexture = 0;
        g_diagnosticOverlayFramebuffer = 0;
        g_diagnosticOverlayCachedMessage[0] = '\0';
        g_diagnosticOverlayContext = context;
    }
    if (g_diagnosticOverlayTexture && g_diagnosticOverlayFramebuffer)
        return true;

    if (!g_diagnosticBlitFramebuffer)
        g_diagnosticBlitFramebuffer =
            (PFN_DREZZ_DIAGNOSTIC_BLIT_FRAMEBUFFER)eglGetProcAddress("glBlitFramebuffer");
    if (!g_diagnosticBlitFramebuffer) return false;

    GLint oldReadFramebuffer = 0, oldDrawFramebuffer = 0, oldTexture = 0;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &oldReadFramebuffer);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &oldDrawFramebuffer);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &oldTexture);

    glGenTextures(1, &g_diagnosticOverlayTexture);
    if (!g_diagnosticOverlayTexture) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)oldReadFramebuffer);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)oldDrawFramebuffer);
        glBindTexture(GL_TEXTURE_2D, (GLuint)oldTexture);
        return false;
    }
    glBindTexture(GL_TEXTURE_2D, g_diagnosticOverlayTexture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA,
        kDiagnosticOverlayWidth, kDiagnosticOverlayHeight, 0,
        GL_RGBA, GL_UNSIGNED_BYTE, NULL);

    glGenFramebuffers(1, &g_diagnosticOverlayFramebuffer);
    if (g_diagnosticOverlayFramebuffer) {
        glBindFramebuffer(GL_FRAMEBUFFER, g_diagnosticOverlayFramebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
            GL_TEXTURE_2D, g_diagnosticOverlayTexture, 0);
    }
    const GLenum framebufferStatus = g_diagnosticOverlayFramebuffer
        ? glCheckFramebufferStatus(GL_FRAMEBUFFER) : 0;

    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)oldReadFramebuffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)oldDrawFramebuffer);
    glBindTexture(GL_TEXTURE_2D, (GLuint)oldTexture);

    if (framebufferStatus != GL_FRAMEBUFFER_COMPLETE) {
        if (g_diagnosticOverlayFramebuffer)
            glDeleteFramebuffers(1, &g_diagnosticOverlayFramebuffer);
        if (g_diagnosticOverlayTexture)
            glDeleteTextures(1, &g_diagnosticOverlayTexture);
        g_diagnosticOverlayFramebuffer = 0;
        g_diagnosticOverlayTexture = 0;
        return false;
    }
    return true;
}

static bool UpdateDiagnosticOverlayTexture(const char* message)
{
    DiagnosticInternalGLScope internalGl;
    if (!message || !EnsureDiagnosticOverlayTarget()) return false;
    if (strcmp(g_diagnosticOverlayCachedMessage, message) == 0) return true;

    const size_t pixelCount =
        (size_t)kDiagnosticOverlayWidth * (size_t)kDiagnosticOverlayHeight;
    for (size_t i = 0; i < pixelCount; ++i) {
        const size_t p = i * 4;
        g_diagnosticOverlayPixels[p + 0] = 5;
        g_diagnosticOverlayPixels[p + 1] = 5;
        g_diagnosticOverlayPixels[p + 2] = 5;
        g_diagnosticOverlayPixels[p + 3] = 255;
    }

    const size_t messageLength = strlen(message);
    const int textWidth = (int)messageLength * kDiagnosticOverlayCharAdvance -
        kDiagnosticOverlayScale;
    if (textWidth + kDiagnosticOverlayPadding * 2 > kDiagnosticOverlayWidth)
        return false;

    for (size_t i = 0; i < messageLength; ++i) {
        for (int row = 0; row < 7; ++row) {
            const unsigned char bits = DiagnosticGlyphRow(message[i], row);
            for (int col = 0; col < 5; ++col) {
                if ((bits & (1u << (4 - col))) == 0) continue;
                for (int dy = 0; dy < kDiagnosticOverlayScale; ++dy) {
                    for (int dx = 0; dx < kDiagnosticOverlayScale; ++dx) {
                        const int x = kDiagnosticOverlayPadding +
                            (int)i * kDiagnosticOverlayCharAdvance +
                            col * kDiagnosticOverlayScale + dx;
                        const int yTop = kDiagnosticOverlayPadding +
                            row * kDiagnosticOverlayScale + dy;
                        const int y = kDiagnosticOverlayHeight - 1 - yTop;
                        const size_t p =
                            ((size_t)y * kDiagnosticOverlayWidth + (size_t)x) * 4;
                        g_diagnosticOverlayPixels[p + 0] = 255;
                        g_diagnosticOverlayPixels[p + 1] = 255;
                        g_diagnosticOverlayPixels[p + 2] = 255;
                        g_diagnosticOverlayPixels[p + 3] = 255;
                    }
                }
            }
        }
    }

    GLint oldTexture = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &oldTexture);
    glBindTexture(GL_TEXTURE_2D, g_diagnosticOverlayTexture);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0,
        kDiagnosticOverlayWidth, kDiagnosticOverlayHeight,
        GL_RGBA, GL_UNSIGNED_BYTE, g_diagnosticOverlayPixels);
    glBindTexture(GL_TEXTURE_2D, (GLuint)oldTexture);
    snprintf(g_diagnosticOverlayCachedMessage,
        sizeof(g_diagnosticOverlayCachedMessage), "%s", message);
    return true;
}

// The glyph bitmap is uploaded only when the displayed percentage/status
// changes. Each frame then needs one framebuffer blit instead of hundreds of
// scissored glClear calls, avoiding the loading-time cost of the old overlay.
static void DrawDiagnosticStatusOverlay(EGLDisplay display, EGLSurface surface)
{
    if (!g_renderTraceInstalled && g_logSaveState != 2 && g_logSaveState != 3)
        return;

    EGLint width = 0, height = 0;
    if (!eglQuerySurface(display, surface, EGL_WIDTH, &width) ||
        !eglQuerySurface(display, surface, EGL_HEIGHT, &height) ||
        width < kDiagnosticOverlayWidth + 12 ||
        height < kDiagnosticOverlayHeight + 24) return;

    char message[40] = {};
    if (g_logSaveState == 2) {
        snprintf(message, sizeof(message), "Log Selesai");
    } else if (g_logSaveState == 3) {
        snprintf(message, sizeof(message), "Log Gagal Disimpan");
    } else {
        unsigned int percent = (unsigned int)(
            ((unsigned long long)g_presentedFrames * 100ULL) /
            (unsigned long long)kRenderTraceCaptureFrames);
        if (percent > 99) percent = 99;
        snprintf(message, sizeof(message), "Loading Log %u%%", percent);
    }

    DiagnosticInternalGLScope internalGl;
    if (!UpdateDiagnosticOverlayTexture(message)) return;

    GLint oldReadFramebuffer = 0, oldDrawFramebuffer = 0, oldScissor[4] = {};
    const GLboolean oldScissorEnabled = glIsEnabled(GL_SCISSOR_TEST);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &oldReadFramebuffer);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &oldDrawFramebuffer);
    glGetIntegerv(GL_SCISSOR_BOX, oldScissor);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, g_diagnosticOverlayFramebuffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glDisable(GL_SCISSOR_TEST);
    g_diagnosticBlitFramebuffer(
        0, 0, kDiagnosticOverlayWidth, kDiagnosticOverlayHeight,
        12, height - 12 - kDiagnosticOverlayHeight,
        12 + kDiagnosticOverlayWidth, height - 12,
        GL_COLOR_BUFFER_BIT, GL_NEAREST);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)oldReadFramebuffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)oldDrawFramebuffer);
    glScissor(oldScissor[0], oldScissor[1], oldScissor[2], oldScissor[3]);
    if (oldScissorEnabled) glEnable(GL_SCISSOR_TEST);
    else glDisable(GL_SCISSOR_TEST);
}

static void CapturePresentationBoundary(EGLDisplay display, EGLSurface surface)
{
    // Read-only snapshot immediately before eglSwapBuffers. This does not bind,
    // allocate, clear, or modify any game framebuffer or texture.
    eglQuerySurface(display, surface, EGL_WIDTH, &g_presentSurfaceWidth);
    eglQuerySurface(display, surface, EGL_HEIGHT, &g_presentSurfaceHeight);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &g_presentDrawFbo);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &g_presentReadFbo);
    glGetIntegerv(GL_VIEWPORT, g_presentViewport);
    glGetIntegerv(GL_SCISSOR_BOX, g_presentScissor);
    glGetIntegerv(GL_SAMPLE_BUFFERS, &g_presentSampleBuffers);
    glGetIntegerv(GL_SAMPLES, &g_presentSamples);
    glGetIntegerv(GL_RED_BITS, &g_presentRedBits);
    glGetIntegerv(GL_GREEN_BITS, &g_presentGreenBits);
    glGetIntegerv(GL_BLUE_BITS, &g_presentBlueBits);
    glGetIntegerv(GL_ALPHA_BITS, &g_presentAlphaBits);
    glGetIntegerv(GL_DEPTH_BITS, &g_presentDepthBits);
    glGetIntegerv(GL_STENCIL_BITS, &g_presentStencilBits);
    g_presentGlError = glGetError();
}
 

static bool g_liveFrameProbeAttempted = false;
static bool g_liveFrameProbePassed = false;
static char g_liveFrameProbeDetails[512] = "NOT RUN";
static GLuint g_liveFrameTexture = 0;
static GLuint g_liveFrameFramebuffer = 0;
static EGLint g_liveFrameWidth = 0, g_liveFrameHeight = 0;
static EGLint g_liveLowWidth = 0, g_liveLowHeight = 0;
typedef void (GL_APIENTRYP PFN_DREZZ_EGL_BLIT_FRAMEBUFFER)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum);
static PFN_DREZZ_EGL_BLIT_FRAMEBUFFER g_liveBlitFramebuffer = NULL;
static bool g_liveFrameProbeSkipped = false;

// One-shot presentation-boundary integration probe. It copies the completed
// back buffer into a private low-resolution RGBA8 target, runs EASU+RCAS,
// and presents the result. It never redirects or edits GTA's scene rendering.
static void SetLiveProbeFailure(const char* stage, GLenum glError, EGLint eglError)
{
    snprintf(g_liveFrameProbeDetails, sizeof(g_liveFrameProbeDetails),
        "%s | GL=0x%X EGL=0x%X", stage ? stage : "unknown", (unsigned int)glError, (unsigned int)eglError);
    logger->Error("[AML FSR] Live-frame probe: %s", g_liveFrameProbeDetails);
}

// One-shot presentation-boundary probe. It copies the completed back buffer
// into a private low-resolution RGBA8 target, runs EASU+RCAS, and presents it.
// It never redirects or edits GTA's scene rendering.
static bool RunLiveFrameProbe(EGLDisplay display, EGLSurface surface)
{
    EGLint width = 0, height = 0;
    while (glGetError() != GL_NO_ERROR) {}
    if (!eglQuerySurface(display, surface, EGL_WIDTH, &width))
    {
        SetLiveProbeFailure("eglQuerySurface(EGL_WIDTH) failed", glGetError(), eglGetError());
        return false;
    }
    if (!eglQuerySurface(display, surface, EGL_HEIGHT, &height))
    {
        SetLiveProbeFailure("eglQuerySurface(EGL_HEIGHT) failed", glGetError(), eglGetError());
        return false;
    }
    g_liveFrameWidth = width;
    g_liveFrameHeight = height;
    if (width <= 0 || height <= 0)
    {
        SetLiveProbeFailure("invalid EGL surface dimensions", glGetError(), eglGetError());
        return false;
    }

    GLint readFbo = -1, drawFbo = -1, viewport[4] = {};
    GLint samples = -1, sampleBuffers = -1, activeTexture = GL_TEXTURE0, textureBinding = 0;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &readFbo);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &drawFbo);
    glGetIntegerv(GL_VIEWPORT, viewport);
    glGetIntegerv(GL_SAMPLES, &samples);
    glGetIntegerv(GL_SAMPLE_BUFFERS, &sampleBuffers);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTexture);
    GLenum stateError = glGetError();
    if (stateError != GL_NO_ERROR)
    {
        SetLiveProbeFailure("presentation state query failed", stateError, eglGetError());
        return false;
    }

    if (readFbo != 0 || drawFbo != 0)
    {
        // GTA's RenderWare path may present through a game-owned offscreen FBO.
        // The standalone probe below is specifically for EGL FBO 0, so this
        // condition is NOT a renderer failure and must not be reported as one.
        g_liveFrameProbeSkipped = true;
        snprintf(g_liveFrameProbeDetails, sizeof(g_liveFrameProbeDetails),
            "SKIPPED: presentation uses game-owned FBO (read=%d draw=%d); scene redirect is validated by its own FSR completion counters",
            readFbo, drawFbo);
        logger->Info("[AML FSR] Live-frame probe: %s", g_liveFrameProbeDetails);
        return false;
    }
    if (samples != 0 || sampleBuffers != 0)
    {
        char msg[160]; snprintf(msg, sizeof(msg), "multisampled EGL back buffer unsupported by probe (samples=%d buffers=%d)", samples, sampleBuffers);
        SetLiveProbeFailure(msg, GL_NO_ERROR, EGL_SUCCESS); return false;
    }
    if (viewport[0] != 0 || viewport[1] != 0 || viewport[2] != width || viewport[3] != height)
    {
        char msg[192]; snprintf(msg, sizeof(msg), "viewport does not match EGL surface (vp=%d,%d %dx%d surface=%dx%d)",
            viewport[0], viewport[1], viewport[2], viewport[3], width, height);
        SetLiveProbeFailure(msg, GL_NO_ERROR, EGL_SUCCESS); return false;
    }

    const float scale = GetFSRScale();
    const int lowWidth = (int)(width * scale + 0.5f);
    const int lowHeight = (int)(height * scale + 0.5f);
    if (lowWidth <= 0 || lowHeight <= 0 || lowWidth >= width || lowHeight >= height)
    {
        SetLiveProbeFailure("invalid low-resolution dimensions from selected preset", GL_NO_ERROR, EGL_SUCCESS);
        return false;
    }

    if (!g_liveFrameTexture || !g_liveFrameFramebuffer ||
        g_liveFrameWidth != width || g_liveFrameHeight != height ||
        g_liveLowWidth != lowWidth || g_liveLowHeight != lowHeight)
    {
        if (g_liveFrameFramebuffer) glDeleteFramebuffers(1, &g_liveFrameFramebuffer);
        if (g_liveFrameTexture) glDeleteTextures(1, &g_liveFrameTexture);
        g_liveFrameTexture = 0;
        g_liveFrameFramebuffer = 0;

        glActiveTexture(GL_TEXTURE0);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &textureBinding);
        glGenTextures(1, &g_liveFrameTexture);
        glBindTexture(GL_TEXTURE_2D, g_liveFrameTexture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, lowWidth, lowHeight, 0,
                     GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        glGenFramebuffers(1, &g_liveFrameFramebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, g_liveFrameFramebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                               GL_TEXTURE_2D, g_liveFrameTexture, 0);
        const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        const GLenum setupError = glGetError();
        glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        glBindTexture(GL_TEXTURE_2D, (GLuint)textureBinding);
        glActiveTexture((GLenum)activeTexture);

        if (!g_liveFrameTexture || !g_liveFrameFramebuffer ||
            status != GL_FRAMEBUFFER_COMPLETE || setupError != GL_NO_ERROR)
        {
            char msg[192]; snprintf(msg, sizeof(msg), "private RGBA8 source target setup failed (FBO=0x%X)",
                (unsigned int)status);
            SetLiveProbeFailure(msg, setupError, eglGetError());
            return false;
        }
        g_liveLowWidth = lowWidth;
        g_liveLowHeight = lowHeight;
    }

    if (!g_liveBlitFramebuffer)
        g_liveBlitFramebuffer = (PFN_DREZZ_EGL_BLIT_FRAMEBUFFER)eglGetProcAddress("glBlitFramebuffer");
    if (!g_liveBlitFramebuffer)
    {
        SetLiveProbeFailure("glBlitFramebuffer entry point unavailable", glGetError(), eglGetError());
        return false;
    }

    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, g_liveFrameFramebuffer);
    g_liveBlitFramebuffer(0, 0, width, height, 0, 0, lowWidth, lowHeight,
                          GL_COLOR_BUFFER_BIT, GL_LINEAR);
    GLenum captureError = glGetError();
    if (captureError != GL_NO_ERROR)
    {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        SetLiveProbeFailure("back-buffer downsample blit failed", captureError, eglGetError());
        return false;
    }

    // The game may switch EGL contexts after the initial FSR self-test.
    // Rebind the FSR pipeline to the context that owns this live presentation
    // frame before using any FSR GL objects.
    const EGLContext frameContext = eglGetCurrentContext();
    if (frameContext == EGL_NO_CONTEXT)
    {
        SetLiveProbeFailure("no current EGL context at live-frame processing", glGetError(), eglGetError());
        return false;
    }
    if (!FSR_Initialize())
    {
        snprintf(g_liveFrameProbeDetails, sizeof(g_liveFrameProbeDetails),
            "FSR initialization for presentation context failed: %s", FSR_GetLastError());
        logger->Error("[AML FSR] Live-frame probe: %s", g_liveFrameProbeDetails);
        return false;
    }
    if (eglGetCurrentContext() != frameContext)
    {
        SetLiveProbeFailure("EGL context changed during FSR initialization", glGetError(), eglGetError());
        return false;
    }
    logger->Info("[AML FSR] Live-frame processing context confirmed: %p", (void*)frameContext);

    const bool processed = FSR_Process(g_liveFrameTexture, lowWidth, lowHeight,
                                       0, width, height);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    if (!processed)
    {
        snprintf(g_liveFrameProbeDetails, sizeof(g_liveFrameProbeDetails),
            "FSR_Process failed: %s", FSR_GetLastError());
        logger->Error("[AML FSR] Live-frame probe: %s", g_liveFrameProbeDetails);
        return false;
    }

    snprintf(g_liveFrameProbeDetails, sizeof(g_liveFrameProbeDetails),
        "PASSED: back buffer %dx%d -> private %dx%d -> EASU+RCAS -> back buffer",
        width, height, lowWidth, lowHeight);
    logger->Info("[AML FSR] Live-frame probe: %s", g_liveFrameProbeDetails);
    return true;
}
static bool AppendPresentationBoundaryDiagnostic()
{
    char path[1200] = {};
    if (!GetRendererFilePath("AmlFsr-Diagnostic.log", path, sizeof(path))) { if (logger) logger->Error("[AML FSR] DIAGNOSTIC_APPEND_PATH_ERROR: presentation boundary"); return false; }
    FILE* file = fopen(path, "a");
    if (!file) { if (logger) logger->Error("[AML FSR] DIAGNOSTIC_APPEND_OPEN_ERROR: %s errno=%d", path, errno); return false; }
    fprintf(file, "\n[Presentation Boundary - before eglSwapBuffers]\n");
    fprintf(file, "EGL surface: %d x %d\n", g_presentSurfaceWidth, g_presentSurfaceHeight);
    fprintf(file, "GL draw FBO: %d | read FBO: %d\n", g_presentDrawFbo, g_presentReadFbo);
    fprintf(file, "Viewport: %d, %d, %d, %d\n", g_presentViewport[0], g_presentViewport[1], g_presentViewport[2], g_presentViewport[3]);
    fprintf(file, "Scissor: %d, %d, %d, %d\n", g_presentScissor[0], g_presentScissor[1], g_presentScissor[2], g_presentScissor[3]);
    fprintf(file, "Samples: buffers=%d samples=%d\n", g_presentSampleBuffers, g_presentSamples);
    fprintf(file, "Color bits RGBA: %d, %d, %d, %d | depth=%d stencil=%d\n",
        g_presentRedBits, g_presentGreenBits, g_presentBlueBits, g_presentAlphaBits,
        g_presentDepthBits, g_presentStencilBits);
    fprintf(file, "GL error after read-only probe: 0x%X\n", (unsigned int)g_presentGlError);
    bool flushOk = fflush(file) == 0; int closeResult = fclose(file);
    if (logger && (!flushOk || closeResult != 0)) logger->Error("[AML FSR] DIAGNOSTIC_APPEND_WRITE_ERROR: presentation flush=%s close=%d errno=%d", flushOk ? "OK" : "FAILED", closeResult, errno);
    return flushOk && closeResult == 0;
}

static void InstallGameGLTrace()
{
    if (g_renderTraceInstalled || !aml) return;
    void* glHandle = aml->GetLibHandle("libGLESv2.so");
    if (!glHandle)
    {
        logger->Error("[AML FSR] libGLESv2.so unavailable; render-target trace not installed");
        return;
    }
    InstallRenderTraceHooks(glHandle);
    void* gameHandle = aml->GetLibHandle("libGTASA.so");
    InstallRenderWareTraceHooks(gameHandle);
    g_renderTraceInstalled = true;
    logger->Info("[AML FSR] Passive GL texture/FBO trace hooks installed");
}

SDECL_HOOK(EGLBoolean, EglDestroyContext,
    EGLDisplay display, EGLContext context)
{
    EGLBoolean result = EglDestroyContext(display, context);
    if (result == EGL_TRUE)
    {
        logger->Info("[AML FSR] eglDestroyContext succeeded for context=%p current=%p",
            (void*)context, (void*)eglGetCurrentContext());
        if (eglGetCurrentContext() == context)
        {
            // EGL defers destruction while a context remains current. Do not
            // discard its live pipeline until a successful make-current leaves it.
            g_pendingDestroyedContext = context;
        }
        else
        {
            FSR_AbandonContext(context);
            AbandonRenderTraceContext(context);
            if (context == g_lastObservedContext)
                g_lastObservedContext = EGL_NO_CONTEXT;
        }
    }
    return result;
}

SDECL_HOOK(EGLBoolean, EglMakeCurrent,
    EGLDisplay display, EGLSurface draw, EGLSurface read, EGLContext context)
{
    const EGLContext previousContext = eglGetCurrentContext();
    const EGLSurface previousDrawSurface = eglGetCurrentSurface(EGL_DRAW);
    const EGLContext pendingContextBeforeMakeCurrent = g_pendingDestroyedContext;

    // The previous context is still current here. If Android is pausing the app,
    // unbinding the context, or switching contexts, restore the native scene FBO
    // before EGL detaches it; doing this after eglMakeCurrent would be too late.
    if (previousContext != EGL_NO_CONTEXT && previousContext != context)
        SceneResolutionRedirectOnEglContextDetaching(previousContext);

    EGLBoolean result = EglMakeCurrent(display, draw, read, context);
    // eglMakeCurrent may be called repeatedly during GTA startup and gameplay.
    // Avoid a syscall + thread-name lookup + disk-backed log write on every call.
    // Successful context changes are logged below; retain explicit failure logs.
    if (result != EGL_TRUE)
        logger->Error("[AML FSR] eglMakeCurrent failed: requestedContext=%p draw=%p read=%p eglError=0x%X",
            (void*)context, (void*)draw, (void*)read, (unsigned int)eglGetError());
    if (result == EGL_TRUE && pendingContextBeforeMakeCurrent != EGL_NO_CONTEXT &&
        context != pendingContextBeforeMakeCurrent)
    {
        FSR_AbandonContext(pendingContextBeforeMakeCurrent);
        AbandonRenderTraceContext(pendingContextBeforeMakeCurrent);
        if (g_lastObservedContext == pendingContextBeforeMakeCurrent)
            g_lastObservedContext = EGL_NO_CONTEXT;
        if (g_pendingDestroyedContext == pendingContextBeforeMakeCurrent)
            g_pendingDestroyedContext = EGL_NO_CONTEXT;
    }
    if (result == EGL_TRUE && previousContext != EGL_NO_CONTEXT &&
        previousContext != context &&
        previousContext != pendingContextBeforeMakeCurrent)
    {
        // FSR_Initialize handles GL program recreation on the next frame in
        // the new context. Drop only the old RenderWare redirect bookkeeping.
        AbandonRenderTraceContext(previousContext);
        char path[1200] = {};
        if (GetRendererFilePath("AmlFsr-Diagnostic.log", path, sizeof(path))) {
            FILE* file = fopen(path, "a");
            if (file) {
                fprintf(file, "\n[EGL Context Switch]\n");
                fprintf(file, "Previous context: %p\nNew context: %p\n",
                    (void*)previousContext, (void*)context);
                fprintf(file, "Previous scene redirect bookkeeping abandoned: YES\n");
                fflush(file);
                fclose(file);
            }
        }
    }
    if (result == EGL_TRUE && context != EGL_NO_CONTEXT && context != g_lastObservedContext)
    {
        logger->Info("[AML FSR] EGL current-context transition: previous=%p current=%p",
            (void*)g_lastObservedContext, (void*)context);
        // eglMakeCurrent can switch from a bootstrap/splash context to the
        // actual GTA render context. Reinitialize FSR for every newly-current
        // context; program/texture names are not portable between contexts.
        g_lastObservedContext = context;
        g_contextProbeDone = false;
        g_fsrSelfTestDone = false;
        g_fsrSelfTestPassed = false;
        snprintf(g_fsrSelfTestDetails, sizeof(g_fsrSelfTestDetails), "NOT RUN");
        // Keep the render-trace present counter and one-shot snapshot state
        // across EGL context switches. GTA may move between a bootstrap context
        // and its game context; resetting here can prevent the bounded
        // diagnostic snapshot from ever being reached.
        g_liveFrameProbeAttempted = false;
        g_liveFrameProbePassed = false;
        snprintf(g_liveFrameProbeDetails, sizeof(g_liveFrameProbeDetails), "NOT RUN");
        // These presentation-probe objects also belong to the previous GL
        // context. Abandon their names instead of deleting in the new context.
        g_liveFrameTexture = 0;
        g_liveFrameFramebuffer = 0;
        g_liveFrameWidth = g_liveFrameHeight = 0;
        g_liveLowWidth = g_liveLowHeight = 0;

        const char* version = (const char*)glGetString(GL_VERSION);
        const char* renderer = (const char*)glGetString(GL_RENDERER);
        const char* vendor = (const char*)glGetString(GL_VENDOR);
        if (version)
        {
            g_contextProbeDone = true;
            logger->Info("[AML FSR] Current game GL context: %s | %s | %s",
                version, renderer ? renderer : "unknown", vendor ? vendor : "unknown");
            bool computeAttempted = false;
            bool computeReady = false;
            const char* computeError = "DEFERRED: initialize only on the context that processes the live game frame";
            if (strstr(version, "OpenGL ES 3.2") != NULL)
            {
                // Do not compile EASU/RCAS on every EGL context transition.
                // GTA may first make a bootstrap context current and later switch
                // to its actual render context. Shader compilation is deferred
                // until the live-frame path, where FSR_Initialize() runs once
                // for the context that owns the presentation work.
                logger->Info("[AML FSR] GLES 3.2 available; FSR shader initialization deferred to live-frame context");
                InstallGameGLTrace();
            }
            else
                logger->Error("[AML FSR] Refusing FSR initialization: runtime is not OpenGL ES 3.2");
            // WriteRendererDiagnostic opens AmlFsr.log with "w", so append
            // all runtime results only after the base diagnostic is created.
            WriteRendererDiagnostic("GL_CONTEXT_READY", version, renderer, vendor, true, false);
            AppendRuntimeCapabilities(computeAttempted, computeReady, computeError);
            if (computeAttempted)
            {
                char path[1200] = {};
                if (GetRendererFilePath("AmlFsr-Diagnostic.log", path, sizeof(path)))
                {
                    FILE* file = fopen(path, "a");
                    if (file)
                    {
                        fprintf(file, "\n[FSR GPU Self-Test]\n");
                        fprintf(file, "Attempted: %s\n", g_fsrSelfTestDone ? "YES" : "NO");
                        fprintf(file, "Result: %s\n", g_fsrSelfTestDone ?
                            (g_fsrSelfTestPassed ? "PASSED" : "FAILED") : "NOT RUN");
                        fprintf(file, "Details: %s\n", g_fsrSelfTestDetails);
                        bool flushOk = fflush(file) == 0; int closeResult = fclose(file);
                        if (logger && (!flushOk || closeResult != 0)) logger->Error("[AML FSR] DIAGNOSTIC_APPEND_WRITE_ERROR: self-test flush=%s close=%d errno=%d", flushOk ? "OK" : "FAILED", closeResult, errno);
                    }
                    else if (logger) logger->Error("[AML FSR] DIAGNOSTIC_APPEND_OPEN_ERROR: self-test %s errno=%d", path, errno);
                }
                else if (logger) logger->Error("[AML FSR] DIAGNOSTIC_APPEND_PATH_ERROR: self-test results");
            }
        }
    }
    if (result == EGL_TRUE && context != EGL_NO_CONTEXT &&
        context == g_lastObservedContext &&
        (previousContext == context || previousContext == EGL_NO_CONTEXT) &&
        previousDrawSurface != draw)
    {
        SceneResolutionRedirectOnEglSurfaceTransition(
            context, previousDrawSurface, draw);
    }
    return result;
}

static bool AppendRenderTraceProgressDiagnostic()
{
    char path[1200] = {};
    if (!GetRendererFilePath("AmlFsr-Diagnostic.log", path, sizeof(path))) return false;
    FILE* file = fopen(path, "a");
    if (!file) return false;
    fprintf(file, "\n[FSR Render Trace Progress]\n");
    fprintf(file, "Successful eglSwapBuffers captured: %u\n", g_presentedFrames);
    fprintf(file, "Render trace hooks installed: %s\n", g_renderTraceInstalled ? "YES" : "NO");
    fprintf(file, "Final snapshot written: %s\n", g_traceSnapshotWritten ? "YES" : "NO");
    fprintf(file, "\n[Successful Present Interval Timing]\n");
    if (g_presentIntervalSamples) {
        const double divisor = (double)g_presentIntervalSamples * 1000000.0;
        fprintf(file, "Samples: %u\n", g_presentIntervalSamples);
        fprintf(file, "Average interval: %.3f ms\n",
            (double)g_presentIntervalTotalNs / divisor);
        fprintf(file, "Minimum interval: %.3f ms\n",
            (double)g_presentIntervalMinNs / 1000000.0);
        fprintf(file, "Maximum interval: %.3f ms\n",
            (double)g_presentIntervalMaxNs / 1000000.0);
        fprintf(file, "Intervals over 33.3/50/100 ms: %u/%u/%u\n",
            g_presentIntervalsOver33Ms, g_presentIntervalsOver50Ms,
            g_presentIntervalsOver100Ms);
    } else {
        fprintf(file, "Samples: 0 (monotonic clock unavailable or fewer than two successful presents)\n");
    }
    fprintf(file, "Note: intervals are measured between successful eglSwapBuffers returns; they include game pacing and presentation waits, not GPU-only execution time.\n");

    bool flushOk = fflush(file) == 0;
    int closeResult = fclose(file);
    if (logger && (!flushOk || closeResult != 0))
        logger->Error("[AML FSR] Render trace progress write failed: flush=%s close=%d errno=%d",
            flushOk ? "OK" : "FAILED", closeResult, errno);
    return flushOk && closeResult == 0;
}

SDECL_HOOK(EGLBoolean, EglSwapBuffers, EGLDisplay display, EGLSurface surface)
{
    // If the game keeps its RenderWare scene target bound through presentation,
    // finish EASU+RCAS before the EGL surface is swapped.
    EndSceneResolutionRedirectAtFrameBoundary();
    const bool captureBoundary = g_renderTraceInstalled && !g_traceSnapshotWritten && g_logSaveState != 3;
    // The final diagnostic needs the newest pre-swap state, not 180 identical
    // per-frame probes. Capture only on the frame expected to finish the window;
    // if eglSwapBuffers fails, the next attempt captures again.
    const bool capturePresentationSnapshot = captureBoundary &&
        (g_presentedFrames + 1 >= kRenderTraceCaptureFrames);
    if (capturePresentationSnapshot)
        CapturePresentationBoundary(display, surface);

    // Do not gate this diagnostic on the standalone self-test flag. That flag
    // is reset whenever EGL switches contexts, while the render-trace frame
    // counter intentionally survives those transitions. The live probe itself
    // validates its current GL programs and reports a precise failure safely.
    if (!g_liveFrameProbeAttempted &&
        g_presentedFrames >= (kRenderTraceCaptureFrames - 1))
    {
        g_liveFrameProbeAttempted = true;
        logger->Info("[AML FSR] Live-frame probe trigger reached: presents=%u selfTestDone=%s selfTestPassed=%s context=%p surface=%p",
            g_presentedFrames, g_fsrSelfTestDone ? "YES" : "NO",
            g_fsrSelfTestPassed ? "YES" : "NO",
            (void*)eglGetCurrentContext(), (void*)surface);
        g_liveFrameProbePassed = RunLiveFrameProbe(display, surface);
        char path[1200] = {};
        if (GetRendererFilePath("AmlFsr-Diagnostic.log", path, sizeof(path)))
        {
            FILE* file = fopen(path, "a");
            if (file)
            {
                fprintf(file, "\n[Live GTA Frame FSR Probe]\n");
                fprintf(file, "Attempted: YES\n");
                fprintf(file, "Present count at trigger: %u\n", g_presentedFrames);
                fprintf(file, "Self-test done: %s\n", g_fsrSelfTestDone ? "YES" : "NO");
                fprintf(file, "Self-test passed: %s\n", g_fsrSelfTestPassed ? "YES" : "NO");
                fprintf(file, "EGL context: %p\n", (void*)eglGetCurrentContext());
                fprintf(file, "Result: %s\n", g_liveFrameProbePassed ? "PASSED" : "FAILED");
                fprintf(file, "Source: %d x %d\n", g_liveFrameWidth, g_liveFrameHeight);
                fprintf(file, "Low resolution: %d x %d\n", g_liveLowWidth, g_liveLowHeight);
                fprintf(file, "Details: %s\n", g_liveFrameProbeDetails);
                bool flushOk = fflush(file) == 0; int closeResult = fclose(file);
                if (logger && (!flushOk || closeResult != 0)) logger->Error("[AML FSR] DIAGNOSTIC_APPEND_WRITE_ERROR: live probe flush=%s close=%d errno=%d", flushOk ? "OK" : "FAILED", closeResult, errno);
            }
            else if (logger) logger->Error("[AML FSR] DIAGNOSTIC_APPEND_OPEN_ERROR: live probe %s errno=%d", path, errno);
        }
        else if (logger) logger->Error("[AML FSR] DIAGNOSTIC_APPEND_PATH_ERROR: live probe results");
    }

    if(captureBoundary)RenderTraceOnSwapBegin(display,surface);
    SceneResolutionRedirectCapturePresentBoundary();
    // Progress text is drawn only during the bounded capture. Once the log
    // completes, show the completion/failure label on one successful present.
    const bool completionOverlayPending =
        !captureBoundary && !g_diagnosticCompletionOverlayPresented &&
        (g_logSaveState == 2 || g_logSaveState == 3);
    if (captureBoundary || completionOverlayPending)
        DrawDiagnosticStatusOverlay(display, surface);
    EGLBoolean result = EglSwapBuffers(display, surface);
    if (result == EGL_TRUE && completionOverlayPending)
        g_diagnosticCompletionOverlayPresented = true;
    if (result == EGL_TRUE) SceneResolutionRedirectOnSuccessfulPresent();
    if (result == EGL_TRUE && captureBoundary) RecordSuccessfulPresentInterval();
    if(captureBoundary)RenderTraceOnSwapEnd(result==EGL_TRUE);
    if (result == EGL_TRUE && captureBoundary)
    {
        ++g_presentedFrames;
        // Capture a longer gameplay window so target-selection changes have time to appear.
        // The top-left overlay uses this same frame limit and therefore stays in sync.
        if (g_presentedFrames >= kRenderTraceCaptureFrames && !g_traceSnapshotWritten)
        {
            g_logSaveState = 1;
            const bool traceOk = AppendRenderTraceDiagnostic();
            const bool boundaryOk = AppendPresentationBoundaryDiagnostic();
            DisableRenderTraceCapture();
            g_traceSnapshotWritten = traceOk && boundaryOk;
            const bool progressOk = AppendRenderTraceProgressDiagnostic();
            bool markerOk = false;
            char diagnosticPath[1200] = {};
            if (traceOk && boundaryOk && progressOk &&
                GetRendererFilePath("AmlFsr-Diagnostic.log", diagnosticPath, sizeof(diagnosticPath))) {
                FILE* marker = fopen(diagnosticPath, "a");
                if (marker) {
                    const int markerWrite = fprintf(marker, "\n[DIAGNOSTIC_COMPLETE_V1]\n");
                    const bool markerFlush = fflush(marker) == 0;
                    const int markerClose = fclose(marker);
                    if (markerWrite > 0 && markerFlush && markerClose == 0) {
                        FILE* verify = fopen(diagnosticPath, "rb");
                        if (verify) {
                            if (fseek(verify, 0, SEEK_END) == 0) {
                                const long end = ftell(verify);
                                char tail[96] = {};
                                const long offset = end > 80 ? end - 80 : 0;
                                if (end >= 0 && fseek(verify, offset, SEEK_SET) == 0) {
                                    const size_t got = fread(tail, 1, sizeof(tail) - 1, verify);
                                    tail[got] = 0;
                                    markerOk = strstr(tail, "[DIAGNOSTIC_COMPLETE_V1]") != NULL;
                                }
                            }
                            fclose(verify);
                        }
                    }
                }
            }
            if (traceOk && boundaryOk && progressOk && markerOk) {
                g_logSaveState = 2;
                g_traceSnapshotWritten = true;
                logger->Info("[AML FSR] DIAGNOSTIC_INTEGRITY_OK: all sections flushed, closed and completion marker verified");
            } else {
                g_logSaveState = 3;
                g_traceSnapshotWritten = false;
                logger->Error("[AML FSR] DIAGNOSTIC_INTEGRITY_FAILED: trace=%s boundary=%s progress=%s marker=%s",
                    traceOk ? "OK" : "FAIL", boundaryOk ? "OK" : "FAIL",
                    progressOk ? "OK" : "FAIL", markerOk ? "OK" : "FAIL");
            }
            logger->Info("[AML FSR] Diagnostic finalization after %u successful presents", g_presentedFrames);
        }
    }
    return result;
}

void InstallEGLCreateContextHook()
{
    void* eglHandle = aml ? aml->GetLibHandle("libEGL.so") : NULL;
    if (!eglHandle)
    {
        logger->Error("[AML FSR] libEGL.so unavailable; runtime GL probe not installed");
        return;
    }
    HOOKSYM(EglMakeCurrent, eglHandle, "eglMakeCurrent");
    HOOKSYM(EglDestroyContext, eglHandle, "eglDestroyContext");
    HOOKSYM(EglSwapBuffers, eglHandle, "eglSwapBuffers");
    logger->Info("[AML FSR] Passive eglMakeCurrent/eglDestroyContext/eglSwapBuffers observers installed");
}
