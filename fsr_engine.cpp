#include "fsr_engine.h"
#include "fsr_shaders_embedded.h"
#include "renderer_config.h"
#include <mod/logger.h>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <math.h>
#include <stdlib.h>
#include <EGL/egl.h>
#include <time.h>

#define A_CPU 1
#include "third_party/amd_fsr/ffx_a.h"
#include "third_party/amd_fsr/ffx_fsr1.h"

static void SetError(const char* message);

/*
 * Resolve GLES entry points dynamically. Android's GLESv2 link library does
 * not export every GLES 3.1/3.2 symbol for ARM32, even when the runtime
 * context supports those APIs.
 */
typedef void (GL_APIENTRYP PFN_DREZZ_TEXSTORAGE2D)(GLenum, GLsizei, GLenum, GLsizei, GLsizei);
typedef void (GL_APIENTRYP PFN_DREZZ_GETINTEGERI_V)(GLenum, GLuint, GLint*);
typedef void (GL_APIENTRYP PFN_DREZZ_BINDSAMPLER)(GLuint, GLuint);
typedef void (GL_APIENTRYP PFN_DREZZ_BINDBUFFERBASE)(GLenum, GLuint, GLuint);
typedef void (GL_APIENTRYP PFN_DREZZ_BINDIMAGETEXTURE)(GLuint, GLuint, GLint, GLboolean, GLint, GLenum, GLenum);
typedef void (GL_APIENTRYP PFN_DREZZ_DISPATCHCOMPUTE)(GLuint, GLuint, GLuint);
typedef void (GL_APIENTRYP PFN_DREZZ_MEMORYBARRIER)(GLbitfield);
typedef void (GL_APIENTRYP PFN_DREZZ_BLITFRAMEBUFFER)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum);
typedef GLsync (GL_APIENTRYP PFN_DREZZ_FENCESYNC)(GLenum, GLbitfield);
typedef GLenum (GL_APIENTRYP PFN_DREZZ_CLIENTWAITSYNC)(GLsync, GLbitfield, GLuint64);
typedef void (GL_APIENTRYP PFN_DREZZ_DELETESYNC)(GLsync);

static PFN_DREZZ_TEXSTORAGE2D p_glTexStorage2D = NULL;
static PFN_DREZZ_GETINTEGERI_V p_glGetIntegeri_v = NULL;
static PFN_DREZZ_BINDSAMPLER p_glBindSampler = NULL;
static PFN_DREZZ_BINDBUFFERBASE p_glBindBufferBase = NULL;
static PFN_DREZZ_BINDIMAGETEXTURE p_glBindImageTexture = NULL;
static PFN_DREZZ_DISPATCHCOMPUTE p_glDispatchCompute = NULL;
static PFN_DREZZ_MEMORYBARRIER p_glMemoryBarrier = NULL;
static PFN_DREZZ_BLITFRAMEBUFFER p_glBlitFramebuffer = NULL;
static PFN_DREZZ_FENCESYNC p_glFenceSync = NULL;
static PFN_DREZZ_CLIENTWAITSYNC p_glClientWaitSync = NULL;
static PFN_DREZZ_DELETESYNC p_glDeleteSync = NULL;

#define glTexStorage2D p_glTexStorage2D
#define glGetIntegeri_v p_glGetIntegeri_v
#define glBindSampler p_glBindSampler
#define glBindBufferBase p_glBindBufferBase
#define glBindImageTexture p_glBindImageTexture
#define glDispatchCompute p_glDispatchCompute
#define glMemoryBarrier p_glMemoryBarrier
#define glBlitFramebuffer p_glBlitFramebuffer

static bool LoadFsrGlesEntryPoints()
{
    if (p_glTexStorage2D && p_glGetIntegeri_v && p_glBindSampler &&
        p_glBindBufferBase && p_glBindImageTexture && p_glDispatchCompute &&
        p_glMemoryBarrier && p_glBlitFramebuffer && p_glFenceSync &&
        p_glClientWaitSync && p_glDeleteSync) return true;

    p_glTexStorage2D = (PFN_DREZZ_TEXSTORAGE2D)eglGetProcAddress("glTexStorage2D");
    p_glGetIntegeri_v = (PFN_DREZZ_GETINTEGERI_V)eglGetProcAddress("glGetIntegeri_v");
    p_glBindSampler = (PFN_DREZZ_BINDSAMPLER)eglGetProcAddress("glBindSampler");
    p_glBindBufferBase = (PFN_DREZZ_BINDBUFFERBASE)eglGetProcAddress("glBindBufferBase");
    p_glBindImageTexture = (PFN_DREZZ_BINDIMAGETEXTURE)eglGetProcAddress("glBindImageTexture");
    p_glDispatchCompute = (PFN_DREZZ_DISPATCHCOMPUTE)eglGetProcAddress("glDispatchCompute");
    p_glMemoryBarrier = (PFN_DREZZ_MEMORYBARRIER)eglGetProcAddress("glMemoryBarrier");
    p_glBlitFramebuffer = (PFN_DREZZ_BLITFRAMEBUFFER)eglGetProcAddress("glBlitFramebuffer");
    p_glFenceSync = (PFN_DREZZ_FENCESYNC)eglGetProcAddress("glFenceSync");
    p_glClientWaitSync = (PFN_DREZZ_CLIENTWAITSYNC)eglGetProcAddress("glClientWaitSync");
    p_glDeleteSync = (PFN_DREZZ_DELETESYNC)eglGetProcAddress("glDeleteSync");

    if (!p_glTexStorage2D || !p_glGetIntegeri_v || !p_glBindSampler ||
        !p_glBindBufferBase || !p_glBindImageTexture || !p_glDispatchCompute ||
        !p_glMemoryBarrier || !p_glBlitFramebuffer || !p_glFenceSync ||
        !p_glClientWaitSync || !p_glDeleteSync)
    {
        SetError("Required GLES 3.2 compute or sync entry point unavailable through eglGetProcAddress");
        return false;
    }
    return true;
}

struct FSRConstants
{
    uint32_t const0[4];
    uint32_t const1[4];
    uint32_t const2[4];
    uint32_t const3[4];
    uint32_t const0RCAS[4];
    struct { uint32_t width, height; } input;
    struct { uint32_t width, height; } output;
    uint32_t Sample[4];
};

static GLuint g_easuProgram = 0;
static GLuint g_rcasProgram = 0;
static const unsigned int kConstantsBufferRingSize = 4;
static GLuint g_constantsBuffers[kConstantsBufferRingSize] = {};
static GLsync g_constantsBufferFences[kConstantsBufferRingSize] = {};
static bool g_constantsBufferSlotPoisoned[kConstantsBufferRingSize] = {};
static unsigned int g_constantsBufferNextSlot = 0;
static volatile unsigned int g_constantsBufferBusySkips = 0;
static volatile unsigned int g_constantsBufferWaitFailures = 0;
static volatile unsigned int g_constantsBufferFenceFailures = 0;
static volatile unsigned int g_constantsBufferLastSlot = 0;
static GLuint g_intermediateTexture = 0;
static GLuint g_outputTexture = 0;
static GLuint g_outputFramebuffer = 0;
static int g_outputWidth = 0;
static int g_outputHeight = 0;
static GLint g_maxTextureSize = 0;
static unsigned int g_programValidationCountdown = 0;
static const unsigned int kProgramValidationInterval = 240;
static bool g_initialized = false;
static EGLContext g_initializedContext = EGL_NO_CONTEXT;
static char g_lastError[256] = "FSR compute pipeline not initialized";

static void AbandonConstantsBufferRingNames()
{
    memset(g_constantsBuffers, 0, sizeof(g_constantsBuffers));
    memset(g_constantsBufferFences, 0, sizeof(g_constantsBufferFences));
    memset(g_constantsBufferSlotPoisoned, 0, sizeof(g_constantsBufferSlotPoisoned));
    g_constantsBufferNextSlot = 0;
}

static bool AcquireConstantsBufferSlot(unsigned int* slot)
{
    if (!slot || !p_glClientWaitSync || !p_glDeleteSync)
        return false;

    for (unsigned int offset = 0; offset < kConstantsBufferRingSize; ++offset)
    {
        const unsigned int index = (g_constantsBufferNextSlot + offset) % kConstantsBufferRingSize;
        if (g_constantsBufferSlotPoisoned[index])
            continue;

        GLsync fence = g_constantsBufferFences[index];
        if (fence)
        {
            const GLenum waitResult = p_glClientWaitSync(fence, GL_SYNC_FLUSH_COMMANDS_BIT, 0);
            if (waitResult == GL_ALREADY_SIGNALED || waitResult == GL_CONDITION_SATISFIED)
            {
                p_glDeleteSync(fence);
                g_constantsBufferFences[index] = NULL;
            }
            else if (waitResult == GL_TIMEOUT_EXPIRED)
                continue;
            else
            {
                p_glDeleteSync(fence);
                g_constantsBufferFences[index] = NULL;
                g_constantsBufferSlotPoisoned[index] = true;
                __sync_fetch_and_add(&g_constantsBufferWaitFailures, 1u);
                logger->Error("[FSR] UBO ring slot %u quarantined: glClientWaitSync failed (0x%X)",
                    index, (unsigned int)waitResult);
                continue;
            }
        }
        *slot = index;
        g_constantsBufferNextSlot = (index + 1u) % kConstantsBufferRingSize;
        __atomic_store_n(&g_constantsBufferLastSlot, index, __ATOMIC_RELAXED);
        return true;
    }

    __sync_fetch_and_add(&g_constantsBufferBusySkips, 1u);
    SetError("All FSR uniform-buffer ring slots are busy or quarantined; frame skipped safely");
    return false;
}

static void SetError(const char* message)
{
    snprintf(g_lastError, sizeof(g_lastError), "%s", message ? message : "unknown error");
    logger->Error("[FSR] %s", g_lastError);
}

const char* FSR_GetLastError() { return g_lastError; }

static uint64_t FSR_MonotonicNs()
{
    struct timespec ts = {};
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static EGLContext g_initFailureContext = EGL_NO_CONTEXT;
static unsigned int g_initFailureCount = 0;
static uint64_t g_initRetryAfterNs = 0;

static bool RecordInitializationFailure(EGLContext context)
{
    if (g_initFailureContext != context) {
        g_initFailureContext = context;
        g_initFailureCount = 0;
    }
    ++g_initFailureCount;
    // Permit one controlled retry after three seconds. A second failure
    // disables further compile/retry loops for this EGL context; a new context
    // gets a clean attempt automatically.
    g_initRetryAfterNs = g_initFailureCount >= 2
        ? UINT64_MAX : FSR_MonotonicNs() + 3000000000ULL;
    return false;
}

static bool InitializationRetrySuppressed(EGLContext context)
{
    if (g_initFailureContext != context) {
        g_initFailureContext = context;
        g_initFailureCount = 0;
        g_initRetryAfterNs = 0;
    }
    if (g_initFailureCount >= 2 || FSR_MonotonicNs() < g_initRetryAfterNs) {
        // Avoid logger/disk I/O on every frame while the retry is suppressed.
        snprintf(g_lastError, sizeof(g_lastError),
            "FSR initialization retry deferred after failure in this EGL context");
        return true;
    }
    return false;
}

static unsigned int DrainGlErrorsBounded()
{
    unsigned int drained = 0;
    for (; drained < 32; ++drained) {
        if (glGetError() == GL_NO_ERROR) break;
    }
    return drained;
}

static void AppendFsrInitializationTiming(EGLContext context,
    uint64_t totalNs, uint64_t easuNs, uint64_t rcasNs,
    bool success, const char* error)
{
    char path[1200] = {};
    if (!GetRendererFilePath("AmlFsr-Diagnostic.log", path, sizeof(path))) return;
    FILE* file = fopen(path, "a");
    if (!file) return;
    fprintf(file, "\n[FSR Initialization Timing]\n");
    fprintf(file, "EGL context: %p\n", (void*)context);
    fprintf(file, "Result: %s\n", success ? "SUCCESS" : "FAILED");
    fprintf(file, "EASU compile/link: %.3f ms\n", (double)easuNs / 1000000.0);
    fprintf(file, "RCAS compile/link: %.3f ms\n", (double)rcasNs / 1000000.0);
    fprintf(file, "Total FSR_Initialize: %.3f ms\n", (double)totalNs / 1000000.0);
    if (!success) fprintf(file, "Error: %s\n", (error && error[0]) ? error : "unknown");
    fflush(file);
    fclose(file);
}

static void AppendFsrCpuSubmissionTiming(uint64_t frames,
    uint64_t totalNs, uint64_t stateNs, uint64_t easuNs,
    uint64_t rcasNs, uint64_t presentNs, uint64_t restoreNs,
    uint64_t captureNs, uint64_t textureSetupNs, uint64_t uniformSetupNs,
    uint64_t uniformBindNs, uint64_t uniformDataNs,
    uint64_t uniformBaseNs, uint64_t uniformCheckNs)
{
    if (!frames) return;
    char path[1200] = {};
    if (!GetRendererFilePath("AmlFsr-Diagnostic.log", path, sizeof(path))) return;
    FILE* file = fopen(path, "a");
    if (!file) return;
    const double divisor = (double)frames * 1000000.0;
    fprintf(file, "\n[FSR CPU Submission Timing]\n");
    fprintf(file, "Successful FSR samples: %llu\n",
        (unsigned long long)frames);
    fprintf(file, "Average CPU submit ms/frame: total=%.3f state-query/setup=%.3f EASU-submit=%.3f RCAS-submit=%.3f present-submit=%.3f restore=%.3f\n",
        (double)totalNs / divisor, (double)stateNs / divisor,
        (double)easuNs / divisor, (double)rcasNs / divisor,
        (double)presentNs / divisor, (double)restoreNs / divisor);
    fprintf(file, "State setup breakdown ms/frame: capture=%.3f texture-setup=%.3f uniform-buffer=%.3f\n",
        (double)captureNs / divisor, (double)textureSetupNs / divisor,
        (double)uniformSetupNs / divisor);
    fprintf(file, "Uniform buffer operations ms/frame: bind=%.3f data-upload=%.3f bind-base=%.3f error-check=%.3f\n",
        (double)uniformBindNs / divisor, (double)uniformDataNs / divisor,
        (double)uniformBaseNs / divisor, (double)uniformCheckNs / divisor);
    fprintf(file, "Uniform buffer ring: slots=%u last-slot=%u busy-skips=%u wait-failures=%u fence-failures=%u\n",
        kConstantsBufferRingSize,
        __atomic_load_n(&g_constantsBufferLastSlot, __ATOMIC_RELAXED),
        __atomic_load_n(&g_constantsBufferBusySkips, __ATOMIC_RELAXED),
        __atomic_load_n(&g_constantsBufferWaitFailures, __ATOMIC_RELAXED),
        __atomic_load_n(&g_constantsBufferFenceFailures, __ATOMIC_RELAXED));
    fprintf(file, "Note: CPU-side submission time only; this is not GPU execution time.\n");
    fflush(file);
    fclose(file);
}

static GLuint CompileComputeProgram(const char* source, const char* label)
{
    GLuint shader = glCreateShader(GL_COMPUTE_SHADER);
    if (!shader) { SetError("glCreateShader(COMPUTE) failed"); return 0; }

    glShaderSource(shader, 1, &source, NULL);
    glCompileShader(shader);

    GLint compiled = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (compiled != GL_TRUE)
    {
        char log[2048] = {};
        GLsizei length = 0;
        glGetShaderInfoLog(shader, sizeof(log) - 1, &length, log);
        char message[2400] = {};
        snprintf(message, sizeof(message), "%s shader compile failed: %s", label, log);
        SetError(message);
        glDeleteShader(shader);
        return 0;
    }

    GLuint program = glCreateProgram();
    if (!program)
    {
        glDeleteShader(shader);
        SetError("glCreateProgram failed");
        return 0;
    }

    glAttachShader(program, shader);
    glLinkProgram(program);
    glDeleteShader(shader);

    GLint linked = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (linked != GL_TRUE)
    {
        char log[2048] = {};
        GLsizei length = 0;
        glGetProgramInfoLog(program, sizeof(log) - 1, &length, log);
        char message[2400] = {};
        snprintf(message, sizeof(message), "%s program link failed: %s", label, log);
        SetError(message);
        glDeleteProgram(program);
        return 0;
    }
    return program;
}

static GLuint CreateStorageTexture(int width, int height)
{
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA16F, width, height);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return texture;
}

static bool EnsureOutputTargets(int width, int height)
{
    if (g_outputWidth == width && g_outputHeight == height &&
        g_intermediateTexture && g_outputTexture && g_outputFramebuffer &&
        glIsTexture(g_intermediateTexture) == GL_TRUE &&
        glIsTexture(g_outputTexture) == GL_TRUE &&
        glIsFramebuffer(g_outputFramebuffer) == GL_TRUE)
    {
        GLint oldRead = 0, oldDraw = 0;
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &oldRead);
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &oldDraw);
        glBindFramebuffer(GL_FRAMEBUFFER, g_outputFramebuffer);
        const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        GLint attachmentType = GL_NONE, attachmentName = 0;
        if (status == GL_FRAMEBUFFER_COMPLETE) {
            glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER,
                GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE,
                &attachmentType);
            glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER,
                GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME,
                &attachmentName);
        }
        glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)oldRead);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)oldDraw);
        if (status == GL_FRAMEBUFFER_COMPLETE &&
            attachmentType == GL_TEXTURE &&
            attachmentName == (GLint)g_outputTexture)
            return true;
    }

    GLint oldActive = 0, oldTexture = 0, oldRead = 0, oldDraw = 0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &oldActive);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &oldTexture);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &oldRead);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &oldDraw);

    if (g_intermediateTexture) glDeleteTextures(1, &g_intermediateTexture);
    if (g_outputTexture) glDeleteTextures(1, &g_outputTexture);
    if (g_outputFramebuffer) glDeleteFramebuffers(1, &g_outputFramebuffer);

    g_intermediateTexture = CreateStorageTexture(width, height);
    g_outputTexture = CreateStorageTexture(width, height);
    glGenFramebuffers(1, &g_outputFramebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, g_outputFramebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                           g_outputTexture, 0);
    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)oldRead);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)oldDraw);
    glBindTexture(GL_TEXTURE_2D, (GLuint)oldTexture);
    glActiveTexture((GLenum)oldActive);

    if (!g_intermediateTexture || !g_outputTexture ||
        !g_outputFramebuffer || status != GL_FRAMEBUFFER_COMPLETE)
    {
        SetError("Could not create complete RGBA16F FSR output targets");
        return false;
    }

    g_outputWidth = width;
    g_outputHeight = height;
    logger->Info("[FSR] Allocated two %dx%d RGBA16F compute targets", width, height);
    return true;
}

bool FSR_Initialize()
{
    const EGLContext initContext = eglGetCurrentContext();
    if (initContext == EGL_NO_CONTEXT) { SetError("FSR_Initialize called without a current EGL context"); return false; }
    if (g_initialized && g_initializedContext == initContext) return true;
    if (InitializationRetrySuppressed(initContext)) return false;
    if (g_initialized && g_initializedContext != initContext)
    {
        // GL object names belong to their creating context. Do not delete them
        // after switching contexts: the same numeric names may refer to
        // unrelated objects in the new context. Abandon the old names and
        // rebuild the pipeline in the context that will process the frame.
        logger->Info("[FSR] EGL context changed (%p -> %p); abandoning old context objects",
            (void*)g_initializedContext, (void*)initContext);
        g_easuProgram = g_rcasProgram = 0;
        AbandonConstantsBufferRingNames();
        g_intermediateTexture = g_outputTexture = g_outputFramebuffer = 0;
        g_outputWidth = g_outputHeight = 0;
        g_maxTextureSize = 0;
        g_programValidationCountdown = 0;
        g_initialized = false;
        g_initializedContext = EGL_NO_CONTEXT;
    }
    if (!LoadFsrGlesEntryPoints()) return RecordInitializationFailure(initContext);

    GLint major = 0, minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (major < 3 || (major == 3 && minor < 2))
    {
        SetError("OpenGL ES 3.2 is required; compute pipeline was not initialized");
        return RecordInitializationFailure(initContext);
    }

    GLint maxTextureSize = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTextureSize);
    if (maxTextureSize <= 0)
    {
        SetError("Could not query GL_MAX_TEXTURE_SIZE during initialization");
        return RecordInitializationFailure(initContext);
    }
    g_maxTextureSize = maxTextureSize;
    g_programValidationCountdown = 0;

    const uint64_t initStartNs = FSR_MonotonicNs();
    uint64_t easuCompileNs = 0, rcasCompileNs = 0;
    uint64_t stageStartNs = FSR_MonotonicNs();
    g_easuProgram = CompileComputeProgram(kFsrEasuComputeShader, "EASU");
    easuCompileNs = FSR_MonotonicNs() - stageStartNs;
    if (!g_easuProgram) {
        AppendFsrInitializationTiming(initContext, FSR_MonotonicNs() - initStartNs,
            easuCompileNs, 0, false, FSR_GetLastError());
        return RecordInitializationFailure(initContext);
    }

    stageStartNs = FSR_MonotonicNs();
    g_rcasProgram = CompileComputeProgram(kFsrRcasComputeShader, "RCAS");
    rcasCompileNs = FSR_MonotonicNs() - stageStartNs;
    if (!g_rcasProgram)
    {
        glDeleteProgram(g_easuProgram);
        g_easuProgram = 0;
        AppendFsrInitializationTiming(initContext, FSR_MonotonicNs() - initStartNs,
            easuCompileNs, rcasCompileNs, false, FSR_GetLastError());
        return RecordInitializationFailure(initContext);
    }

    GLint previousUniformBuffer = 0;
    glGetIntegerv(GL_UNIFORM_BUFFER_BINDING, &previousUniformBuffer);
    glGenBuffers(kConstantsBufferRingSize, g_constantsBuffers);
    bool ringAllocated = true;
    for (unsigned int i = 0; i < kConstantsBufferRingSize; ++i)
    {
        if (!g_constantsBuffers[i]) { ringAllocated = false; break; }
        glBindBuffer(GL_UNIFORM_BUFFER, g_constantsBuffers[i]);
        glBufferData(GL_UNIFORM_BUFFER, sizeof(FSRConstants), NULL, GL_STREAM_DRAW);
        GLint allocatedSize = 0;
        glGetBufferParameteriv(GL_UNIFORM_BUFFER, GL_BUFFER_SIZE, &allocatedSize);
        if (allocatedSize != (GLint)sizeof(FSRConstants)) { ringAllocated = false; break; }
    }
    glBindBuffer(GL_UNIFORM_BUFFER, (GLuint)previousUniformBuffer);
    if (!ringAllocated)
    {
        SetError("Could not allocate all fixed-size FSR uniform-buffer ring slots");
        FSR_Shutdown();
        return RecordInitializationFailure(initContext);
    }
    memset(g_constantsBufferFences, 0, sizeof(g_constantsBufferFences));
    memset(g_constantsBufferSlotPoisoned, 0, sizeof(g_constantsBufferSlotPoisoned));
    g_constantsBufferNextSlot = 0;

    g_initFailureContext = EGL_NO_CONTEXT;
    g_initFailureCount = 0;
    g_initRetryAfterNs = 0;
    g_initializedContext = initContext;
    g_initialized = true;
    logger->Info("[FSR] Program objects created in EGL context %p (EASU=%u RCAS=%u)",
        (void*)g_initializedContext, (unsigned int)g_easuProgram, (unsigned int)g_rcasProgram);
    snprintf(g_lastError, sizeof(g_lastError), "Ready; awaiting the game's low-resolution scene texture");
    logger->Info("[FSR] EASU and RCAS compute programs compiled for OpenGL ES %d.%d", major, minor);
    AppendFsrInitializationTiming(initContext, FSR_MonotonicNs() - initStartNs,
        easuCompileNs, rcasCompileNs, true, NULL);
    return true;
}

// A small, deterministic GPU test. It never touches the game's render targets.
// Reports the exact stage and readback statistics instead of collapsing every
// failure into a generic FBO/GL error message.
bool FSR_RunSelfTest()
{
    // Revalidate the active EGL context even when a previous context left the
    // global initialized flag set. GL program names are context-local.
    if (!FSR_Initialize()) return false;

    const int inW = 32, inH = 32, outW = 64, outH = 64;
    GLubyte pixels[inW * inH * 4];
    for (int y = 0; y < inH; ++y) {
        for (int x = 0; x < inW; ++x) {
            const int i = (y * inW + x) * 4;
            pixels[i + 0] = (GLubyte)(x * 255 / (inW - 1));
            pixels[i + 1] = (GLubyte)(y * 255 / (inH - 1));
            pixels[i + 2] = (GLubyte)(((x ^ y) & 4) ? 220 : 32);
            pixels[i + 3] = 255;
        }
    }

    GLint oldActive = 0, oldTexture0 = 0, oldRead = 0, oldDraw = 0;
    GLint oldPack = 4, oldPackBuffer = 0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &oldActive);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &oldRead);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &oldDraw);
    glGetIntegerv(GL_PACK_ALIGNMENT, &oldPack);
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &oldPackBuffer);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &oldTexture0);

    GLuint source = 0, destination = 0, framebuffer = 0;
    GLenum fboStatus = 0;
    GLenum setupError = GL_NO_ERROR, readError = GL_NO_ERROR;
    GLenum finalError = GL_NO_ERROR;
    bool processOk = false, readOk = false, finite = false;
    float minR = 1.0f, maxR = 0.0f, minG = 1.0f, maxG = 0.0f;
    float minA = 1.0f, maxA = 0.0f;
    const char* failStage = "texture/FBO setup";
    char processDetail[256] = {};

    glGenTextures(1, &source);
    glBindTexture(GL_TEXTURE_2D, source);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, inW, inH, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, pixels);

    glGenTextures(1, &destination);
    glBindTexture(GL_TEXTURE_2D, destination);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA16F, outW, outH);
    glGenFramebuffers(1, &framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                           GL_TEXTURE_2D, destination, 0);
    fboStatus = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    setupError = glGetError();

    if (source && destination && framebuffer &&
        fboStatus == GL_FRAMEBUFFER_COMPLETE && setupError == GL_NO_ERROR)
    {
        failStage = "FSR_Process";
        (void)DrainGlErrorsBounded();
        processOk = FSR_Process(source, inW, inH, framebuffer, outW, outH);
        snprintf(processDetail, sizeof(processDetail), "%s", FSR_GetLastError());

        if (processOk)
        {
            failStage = "glReadPixels";
            float* result = (float*)malloc(outW * outH * 4 * sizeof(float));
            if (result)
            {
                glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
                glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
                glPixelStorei(GL_PACK_ALIGNMENT, 1);
                glReadPixels(0, 0, outW, outH, GL_RGBA, GL_FLOAT, result);
                readError = glGetError();
                if (readError == GL_NO_ERROR)
                {
                    finite = true;
                    for (int i = 0; i < outW * outH; ++i) {
                        const float r = result[i * 4 + 0];
                        const float g = result[i * 4 + 1];
                        const float a = result[i * 4 + 3];
                        if (!(r == r) || !(g == g) || !(a == a) ||
                            r < -0.01f || r > 1.01f || g < -0.01f || g > 1.01f ||
                            a < 0.90f || a > 1.10f) finite = false;
                        if (r < minR) minR = r;
                        if (r > maxR) maxR = r;
                        if (g < minG) minG = g;
                        if (g > maxG) maxG = g;
                        if (a < minA) minA = a;
                        if (a > maxA) maxA = a;
                    }
                    readOk = true;
                }
                free(result);
            }
            else {
                failStage = "readback allocation";
            }
        }
    }
    else {
        failStage = "texture/FBO setup";
    }

    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)oldRead);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)oldDraw);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, (GLuint)oldPackBuffer);
    glPixelStorei(GL_PACK_ALIGNMENT, oldPack);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, (GLuint)oldTexture0);
    glActiveTexture((GLenum)oldActive);
    if (framebuffer) glDeleteFramebuffers(1, &framebuffer);
    if (source) glDeleteTextures(1, &source);
    if (destination) glDeleteTextures(1, &destination);
    finalError = glGetError();

    const bool passed = processOk && readOk && finite &&
                        (maxR - minR > 0.50f) && (maxG - minG > 0.50f) &&
                        finalError == GL_NO_ERROR;
    if (!passed)
    {
        char message[512] = {};
        snprintf(message, sizeof(message),
            "GPU self-test FAILED stage=%s FBO=0x%X setupGL=0x%X readGL=0x%X finalGL=0x%X process=%s finite=%s R=[%.3f,%.3f] G=[%.3f,%.3f] A=[%.3f,%.3f] detail=%s",
            failStage, (unsigned int)fboStatus, (unsigned int)setupError,
            (unsigned int)readError, (unsigned int)finalError,
            processOk ? "OK" : "FAIL", finite ? "YES" : "NO",
            minR, maxR, minG, maxG, minA, maxA,
            processDetail[0] ? processDetail : "n/a");
        SetError(message);
        return false;
    }

    logger->Info("[FSR] GPU self-test PASSED: synthetic %dx%d -> %dx%d through EASU + RCAS; R=[%.3f,%.3f] G=[%.3f,%.3f]",
                 inW, inH, outW, outH, minR, maxR, minG, maxG);
    snprintf(g_lastError, sizeof(g_lastError), "GPU self-test passed: EASU + RCAS executed and readback verified");
    return true;
}

bool FSR_ResumeAfterEglSurfaceChange(EGLContext context)
{
    if (context == EGL_NO_CONTEXT || eglGetCurrentContext() != context) {
        SetError("FSR resume refresh requires its owning EGL context to be current");
        return false;
    }

    // FSR may not have been initialized yet during the first EGL binding.
    // The first eligible scene will initialize it through the normal path.
    if (!g_initialized)
        return true;

    // A genuinely new EGL context is handled by the existing context-aware
    // initializer. Never delete names owned by the previous context here.
    if (g_initializedContext != context)
        return FSR_Initialize();

    if (!LoadFsrGlesEntryPoints())
        return false;

    const bool programsValid =
        g_easuProgram && g_rcasProgram &&
        glIsProgram(g_easuProgram) == GL_TRUE &&
        glIsProgram(g_rcasProgram) == GL_TRUE;
    bool buffersValid = true;
    for (unsigned int i = 0; i < kConstantsBufferRingSize; ++i) {
        if (!g_constantsBuffers[i] ||
            glIsBuffer(g_constantsBuffers[i]) != GL_TRUE) {
            buffersValid = false;
            break;
        }
    }

    if (!programsValid || !buffersValid) {
        logger->Error("[FSR] Resume validation failed (programs=%s UBO ring=%s); rebuilding the current-context pipeline",
            programsValid ? "VALID" : "INVALID",
            buffersValid ? "VALID" : "INVALID");
        FSR_Shutdown();
        return FSR_Initialize();
    }

    // The native warm-up presents have already let the resumed context settle.
    // Finish pre-pause submissions before resetting the asynchronous UBO ring.
    (void)DrainGlErrorsBounded();
    glFinish();
    const GLenum finishError = glGetError();
    if (finishError != GL_NO_ERROR) {
        char message[160] = {};
        snprintf(message, sizeof(message),
            "Resume glFinish failed with GL error 0x%X; keeping native rendering",
            (unsigned int)finishError);
        SetError(message);
        return false;
    }

    for (unsigned int i = 0; i < kConstantsBufferRingSize; ++i) {
        if (g_constantsBufferFences[i] && p_glDeleteSync)
            p_glDeleteSync(g_constantsBufferFences[i]);
        g_constantsBufferFences[i] = NULL;
        g_constantsBufferSlotPoisoned[i] = false;
    }
    g_constantsBufferNextSlot = 0;

    // The output FBO is pipeline-owned and is recreated lazily on the next
    // FSR_Process call. This avoids carrying stale attachment state across resume.
    if (g_outputFramebuffer && glIsFramebuffer(g_outputFramebuffer) == GL_TRUE)
        glDeleteFramebuffers(1, &g_outputFramebuffer);
    if (g_intermediateTexture && glIsTexture(g_intermediateTexture) == GL_TRUE)
        glDeleteTextures(1, &g_intermediateTexture);
    if (g_outputTexture && glIsTexture(g_outputTexture) == GL_TRUE)
        glDeleteTextures(1, &g_outputTexture);
    g_intermediateTexture = g_outputTexture = g_outputFramebuffer = 0;
    g_outputWidth = g_outputHeight = 0;
    g_programValidationCountdown = 0;

    logger->Info("[FSR] EGL resume refresh complete: compute programs retained, UBO fences reset, output targets scheduled for recreation");
    return true;
}

void FSR_Shutdown()
{
    if (g_intermediateTexture) glDeleteTextures(1, &g_intermediateTexture);
    if (g_outputTexture) glDeleteTextures(1, &g_outputTexture);
    if (g_outputFramebuffer) glDeleteFramebuffers(1, &g_outputFramebuffer);
    for (unsigned int i = 0; i < kConstantsBufferRingSize; ++i) {
        if (g_constantsBufferFences[i] && p_glDeleteSync)
            p_glDeleteSync(g_constantsBufferFences[i]);
        g_constantsBufferFences[i] = NULL;
        if (g_constantsBuffers[i]) glDeleteBuffers(1, &g_constantsBuffers[i]);
        g_constantsBuffers[i] = 0;
        g_constantsBufferSlotPoisoned[i] = false;
    }
    g_constantsBufferNextSlot = 0;
    if (g_easuProgram) glDeleteProgram(g_easuProgram);
    if (g_rcasProgram) glDeleteProgram(g_rcasProgram);

    g_intermediateTexture = g_outputTexture = g_outputFramebuffer = 0;
    g_easuProgram = g_rcasProgram = 0;
    AbandonConstantsBufferRingNames();
    g_outputWidth = g_outputHeight = 0;
    g_maxTextureSize = 0;
    g_programValidationCountdown = 0;
    g_initialized = false;
    g_initializedContext = EGL_NO_CONTEXT;
}

void FSR_AbandonContext(EGLContext context)
{
    if (context == EGL_NO_CONTEXT) return;
    if (g_initFailureContext == context) {
        g_initFailureContext = EGL_NO_CONTEXT;
        g_initFailureCount = 0;
        g_initRetryAfterNs = 0;
    }
    if (context != g_initializedContext) return;
    logger->Info("[FSR] Abandoning GL objects for destroyed EGL context %p", (void*)context);
    g_intermediateTexture = g_outputTexture = g_outputFramebuffer = 0;
    g_easuProgram = g_rcasProgram = 0;
    AbandonConstantsBufferRingNames();
    g_outputWidth = g_outputHeight = 0;
    g_initialized = false;
    g_initializedContext = EGL_NO_CONTEXT;
    snprintf(g_lastError, sizeof(g_lastError), "Previous EGL context destroyed; pipeline will reinitialize");
}

bool FSR_Process(GLuint sourceTexture, int sourceWidth, int sourceHeight,
                 GLuint destinationFramebuffer, int outputWidth, int outputHeight)
{
    const uint64_t processStartNs = FSR_MonotonicNs();
    // FSR_Initialize is cheap for the owning context and rebuilds safely when
    // a new EGL context becomes current; never carry stale GL names forward.
    if (!FSR_Initialize()) return false;
    const EGLContext processContext = eglGetCurrentContext();
    if (processContext == EGL_NO_CONTEXT || processContext != g_initializedContext) {
        char contextMessage[192] = {};
        snprintf(contextMessage, sizeof(contextMessage),
            "EGL context mismatch before FSR_Process (initialized=%p current=%p)",
            (void*)g_initializedContext, (void*)processContext);
        SetError(contextMessage);
        return false;
    }
    if (!sourceTexture || sourceWidth <= 0 || sourceHeight <= 0 ||
        outputWidth <= sourceWidth || outputHeight <= sourceHeight)
    {
        SetError("Invalid FSR source or output dimensions; output must be larger than input");
        return false;
    }

    const GLint maxTextureSize = g_maxTextureSize;
    if (maxTextureSize <= 0 || sourceWidth > maxTextureSize ||
        sourceHeight > maxTextureSize || outputWidth > maxTextureSize ||
        outputHeight > maxTextureSize)
    {
        SetError("FSR dimensions exceed GL_MAX_TEXTURE_SIZE");
        return false;
    }

    // Allocate output targets before checking aliases. The default EGL
    // framebuffer is name 0 and is a valid destination for presentation.
    if (!EnsureOutputTargets(outputWidth, outputHeight)) return false;

    // Reject retired/incomplete destinations before submitting EASU or RCAS.
    // A RenderWare FBO can be deleted between scene capture and present. In
    // that case, do not spend a compute pass on an image that cannot be blitted.
    // Keep the later pre-blit validation too: the destination can still change
    // after this early check, so the final boundary remains authoritative.
    if (destinationFramebuffer != 0 &&
        glIsFramebuffer(destinationFramebuffer) != GL_TRUE) {
        char message[192] = {};
        snprintf(message, sizeof(message),
            "Destination preflight rejected before EASU/RCAS: FBO=%u is no longer a live framebuffer; compute skipped",
            destinationFramebuffer);
        SetError(message);
        return false;
    }

    GLint preflightPreviousDrawFbo = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &preflightPreviousDrawFbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, destinationFramebuffer);
    const GLenum destinationPreflightStatus =
        glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)preflightPreviousDrawFbo);

    GLint preflightRestoredDrawFbo = -1;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &preflightRestoredDrawFbo);
    if (preflightRestoredDrawFbo != preflightPreviousDrawFbo) {
        char message[192] = {};
        snprintf(message, sizeof(message),
            "Destination preflight could not restore draw FBO binding: expected=%d actual=%d",
            preflightPreviousDrawFbo, preflightRestoredDrawFbo);
        SetError(message);
        return false;
    }
    if (destinationPreflightStatus != GL_FRAMEBUFFER_COMPLETE) {
        char message[224] = {};
        snprintf(message, sizeof(message),
            "Destination preflight rejected before EASU/RCAS: FBO=%u status=0x%X; compute skipped",
            destinationFramebuffer, (unsigned int)destinationPreflightStatus);
        SetError(message);
        return false;
    }

    // Program link status is verified during initialization. Recheck periodically
    // to detect rare EGL context/name reuse without stalling every rendered frame.
    ++g_programValidationCountdown;
    if (g_programValidationCountdown >= kProgramValidationInterval) {
        g_programValidationCountdown = 0;
    // Validate both compute programs before touching caller GL state. A rare
    // context transition/context-name reuse can leave the cached C++ context
    // pointer unchanged while the underlying GL program objects are no longer
    // valid. If that happens, abandon the stale names and rebuild once.
    auto ValidatePrograms = [&](char* message, size_t messageSize) -> bool {
        GLint easuLinkStatus = GL_FALSE, rcasLinkStatus = GL_FALSE;
        const GLboolean easuValid = g_easuProgram ? glIsProgram(g_easuProgram) : GL_FALSE;
        const GLenum easuCheckError = glGetError();
        if (easuValid && easuCheckError == GL_NO_ERROR)
            glGetProgramiv(g_easuProgram, GL_LINK_STATUS, &easuLinkStatus);
        const GLenum easuLinkError = glGetError();

        const GLboolean rcasValid = g_rcasProgram ? glIsProgram(g_rcasProgram) : GL_FALSE;
        const GLenum rcasCheckError = glGetError();
        if (rcasValid && rcasCheckError == GL_NO_ERROR)
            glGetProgramiv(g_rcasProgram, GL_LINK_STATUS, &rcasLinkStatus);
        const GLenum rcasLinkError = glGetError();

        const bool valid = easuValid && easuLinkStatus == GL_TRUE &&
            easuCheckError == GL_NO_ERROR && easuLinkError == GL_NO_ERROR &&
            rcasValid && rcasLinkStatus == GL_TRUE &&
            rcasCheckError == GL_NO_ERROR && rcasLinkError == GL_NO_ERROR;
        if (!valid && message && messageSize) {
            snprintf(message, messageSize,
                "EASU=%u valid=%s linked=%s GL=0x%X/0x%X RCAS=%u valid=%s linked=%s GL=0x%X/0x%X context=%p",
                (unsigned int)g_easuProgram, easuValid ? "YES" : "NO",
                easuLinkStatus == GL_TRUE ? "YES" : "NO",
                (unsigned int)easuCheckError, (unsigned int)easuLinkError,
                (unsigned int)g_rcasProgram, rcasValid ? "YES" : "NO",
                rcasLinkStatus == GL_TRUE ? "YES" : "NO",
                (unsigned int)rcasCheckError, (unsigned int)rcasLinkError,
                (void*)eglGetCurrentContext());
        }
        return valid;
    };

    char validationError[256] = {};
    if (!ValidatePrograms(validationError, sizeof(validationError))) {
        logger->Error("[FSR] Cached compute program validation failed; rebuilding once: %s",
            validationError);

        // Do not delete names that may belong to a stale/replaced GL context.
        // The driver owns their lifetime; clear only our cached identifiers.
        g_easuProgram = g_rcasProgram = 0;
        AbandonConstantsBufferRingNames();
        g_intermediateTexture = g_outputTexture = g_outputFramebuffer = 0;
        g_outputWidth = g_outputHeight = 0;
        g_initialized = false;
        g_initializedContext = EGL_NO_CONTEXT;

        if (!FSR_Initialize()) return false;
        if (!EnsureOutputTargets(outputWidth, outputHeight)) return false;

        validationError[0] = '\0';
        if (!ValidatePrograms(validationError, sizeof(validationError))) {
            char message[320] = {};
            snprintf(message, sizeof(message),
                "FSR programs remain invalid after one rebuild: %s", validationError);
            SetError(message);
            return false;
        }
        logger->Info("[FSR] Cached EASU/RCAS objects rebuilt successfully in current EGL context");
    }
    }

    if (sourceTexture == g_intermediateTexture || sourceTexture == g_outputTexture) {
        SetError("FSR source texture aliases an internal pipeline texture");
        return false;
    }
    if (destinationFramebuffer == g_outputFramebuffer) {
        SetError("Destination framebuffer aliases the FSR output framebuffer");
        return false;
    }

    unsigned int constantsBufferSlot = 0;
    if (!AcquireConstantsBufferSlot(&constantsBufferSlot)) return false;
    const GLuint constantsBuffer = g_constantsBuffers[constantsBufferSlot];
    if (!constantsBuffer) {
        SetError("Selected FSR uniform-buffer ring slot has no GL buffer object");
        return false;
    }

    FSRConstants constants = {};
    constants.input.width = (uint32_t)sourceWidth;
    constants.input.height = (uint32_t)sourceHeight;
    constants.output.width = (uint32_t)outputWidth;
    constants.output.height = (uint32_t)outputHeight;
    const bool runRcas = GetFSRSharpnessPercent() > 0;
    FsrEasuCon(constants.const0, constants.const1, constants.const2, constants.const3,
               (float)sourceWidth, (float)sourceHeight,
               (float)sourceWidth, (float)sourceHeight,
               (float)outputWidth, (float)outputHeight);
    if (runRcas) {
        memcpy(constants.const0RCAS, constants.const0, sizeof(constants.const0));
        FsrRcasCon(constants.const0RCAS, GetFSRSharpness());
    }

    GLint oldRead = 0, oldDraw = 0, oldProgram = 0, oldActive = 0;
    GLint oldTexture = 0, oldGenericUbo = 0, oldIndexedUbo = 0;
    GLint oldMinFilter = GL_LINEAR, oldMagFilter = GL_LINEAR;
    GLint oldWrapS = GL_CLAMP_TO_EDGE, oldWrapT = GL_CLAMP_TO_EDGE;
    GLint oldViewport[4] = {}, oldScissorBox[4] = {};
    GLint oldImageName = 0, oldImageLevel = 0, oldImageLayered = 0, oldImageLayer = 0;
    GLint oldImageAccess = 0, oldImageFormat = 0;
    GLint oldSamplerUnit1 = 0;
    GLboolean scissorEnabled = glIsEnabled(GL_SCISSOR_TEST);

    const uint64_t stateQueryStartNs = FSR_MonotonicNs();
    uint64_t stateQueryEndNs = 0, easuSubmitNs = 0, rcasSubmitNs = 0;
    uint64_t presentSubmitNs = 0, restoreNs = 0;
    uint64_t stateCaptureNs = 0, textureSetupNs = 0, uniformSetupNs = 0;
    uint64_t uniformBindNs = 0, uniformDataNs = 0;
    uint64_t uniformBaseNs = 0, uniformCheckNs = 0;
    GLenum firstPipelineError = GL_NO_ERROR;
    char firstPipelineStage[80] = {};
    auto CheckPipelineStage = [&](const char* stage) {
        GLenum e = glGetError();
        if (e != GL_NO_ERROR && firstPipelineError == GL_NO_ERROR) {
            firstPipelineError = e;
            snprintf(firstPipelineStage, sizeof(firstPipelineStage), "%s", stage);
        }
        if (DrainGlErrorsBounded() == 32 && firstPipelineError == GL_NO_ERROR) {
            firstPipelineError = GL_INVALID_OPERATION;
            snprintf(firstPipelineStage, sizeof(firstPipelineStage), "GL error drain limit");
        }
    };

    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &oldRead);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &oldDraw);
    glGetIntegerv(GL_CURRENT_PROGRAM, &oldProgram);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &oldActive);
    glGetIntegerv(GL_VIEWPORT, oldViewport);
    glGetIntegerv(GL_SCISSOR_BOX, oldScissorBox);
    glGetIntegerv(GL_UNIFORM_BUFFER_BINDING, &oldGenericUbo);
    glGetIntegeri_v(GL_UNIFORM_BUFFER_BINDING, 0, &oldIndexedUbo);
    glGetIntegeri_v(GL_IMAGE_BINDING_NAME, 2, &oldImageName);
    glGetIntegeri_v(GL_IMAGE_BINDING_LEVEL, 2, &oldImageLevel);
    glGetIntegeri_v(GL_IMAGE_BINDING_LAYERED, 2, &oldImageLayered);
    glGetIntegeri_v(GL_IMAGE_BINDING_LAYER, 2, &oldImageLayer);
    glGetIntegeri_v(GL_IMAGE_BINDING_ACCESS, 2, &oldImageAccess);
    glGetIntegeri_v(GL_IMAGE_BINDING_FORMAT, 2, &oldImageFormat);
    // In OpenGL ES, query the sampler bound to the active texture unit
    // with glGetIntegerv. The indexed glGetIntegeri_v form is rejected by
    // some GLES drivers (including PowerVR) with GL_INVALID_ENUM.
    glActiveTexture(GL_TEXTURE1);
    glGetIntegerv(GL_SAMPLER_BINDING, &oldSamplerUnit1);
    CheckPipelineStage("capture GL state");
    stateCaptureNs = FSR_MonotonicNs() - stateQueryStartNs;
    const uint64_t textureSetupStartNs = FSR_MonotonicNs();
    // The host game may have a sampler object bound to unit 1. Sampler objects
    // override texture parameters, so detach it while FSR samples its inputs.
    glBindSampler(1, 0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &oldTexture);
    glBindTexture(GL_TEXTURE_2D, sourceTexture);
    glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, &oldMinFilter);
    glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, &oldMagFilter);
    glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, &oldWrapS);
    glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, &oldWrapT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    CheckPipelineStage("source texture parameters");
    textureSetupNs = FSR_MonotonicNs() - textureSetupStartNs;
    const uint64_t uniformSetupStartNs = FSR_MonotonicNs();

    uint64_t uniformOperationStartNs = FSR_MonotonicNs();
    glBindBuffer(GL_UNIFORM_BUFFER, constantsBuffer);
    uniformBindNs = FSR_MonotonicNs() - uniformOperationStartNs;

    uniformOperationStartNs = FSR_MonotonicNs();
    glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(constants), &constants);
    uniformDataNs = FSR_MonotonicNs() - uniformOperationStartNs;

    uniformOperationStartNs = FSR_MonotonicNs();
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, constantsBuffer);
    uniformBaseNs = FSR_MonotonicNs() - uniformOperationStartNs;

    uniformOperationStartNs = FSR_MonotonicNs();
    CheckPipelineStage("uniform buffer setup");
    uniformCheckNs = FSR_MonotonicNs() - uniformOperationStartNs;
    uniformSetupNs = FSR_MonotonicNs() - uniformSetupStartNs;

    stateQueryEndNs = FSR_MonotonicNs();
    const GLuint groupsX = (GLuint)((outputWidth + 15) / 16);
    const GLuint groupsY = (GLuint)((outputHeight + 15) / 16);

    // Pass 1: AMD EASU edge-adaptive spatial upsampling.
    const uint64_t easuStartNs = FSR_MonotonicNs();
    glUseProgram(g_easuProgram);
    glBindTexture(GL_TEXTURE_2D, sourceTexture);
    // When sharpening is disabled, write EASU directly to the final texture.
    // This skips the complete RCAS compute pass and the intermediate texture
    // read/write traffic on low-end GPUs.
    const GLuint easuOutputTexture = runRcas ? g_intermediateTexture : g_outputTexture;
    glBindImageTexture(2, easuOutputTexture, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA16F);
    glDispatchCompute(groupsX, groupsY, 1);
    GLbitfield easuBarrier = GL_SHADER_IMAGE_ACCESS_BARRIER_BIT |
                             GL_TEXTURE_FETCH_BARRIER_BIT;
    if (!runRcas) easuBarrier |= GL_FRAMEBUFFER_BARRIER_BIT;
    glMemoryBarrier(easuBarrier);
    CheckPipelineStage("EASU dispatch and barrier");
    easuSubmitNs = FSR_MonotonicNs() - easuStartNs;

    // Pass 2: AMD RCAS contrast-adaptive sharpening, writing to a distinct target.
    if (runRcas) {
        const uint64_t rcasStartNs = FSR_MonotonicNs();
        glUseProgram(g_rcasProgram);
        glBindTexture(GL_TEXTURE_2D, g_intermediateTexture);
        glBindImageTexture(2, g_outputTexture, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA16F);
        glDispatchCompute(groupsX, groupsY, 1);
        glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_FRAMEBUFFER_BARRIER_BIT |
                        GL_TEXTURE_FETCH_BARRIER_BIT);
        CheckPipelineStage("RCAS dispatch and barrier");
        rcasSubmitNs = FSR_MonotonicNs() - rcasStartNs;
    }

    GLsync constantsFence = p_glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    if (constantsFence) g_constantsBufferFences[constantsBufferSlot] = constantsFence;
    else {
        __sync_fetch_and_add(&g_constantsBufferFenceFailures, 1u);
        glFinish();
        logger->Error("[FSR] glFenceSync failed; one-time glFinish safety recovery used");
    }

    // Present the upscaled result into the caller-selected framebuffer.
    // Validate both endpoints immediately before the blit: RenderWare may
    // rotate or retire its destination FBO between scene redirect and present.
    const uint64_t presentStartNs = FSR_MonotonicNs();
    GLint finalReadFbo = 0, finalDrawFbo = 0;
    GLint finalReadBuffer = 0, finalDrawBuffer = 0;
    GLint finalReadAttachmentType = GL_NONE, finalReadAttachmentName = 0;
    GLint finalDrawAttachmentType = GL_NONE, finalDrawAttachmentName = 0;
    GLenum finalReadStatus = GL_FRAMEBUFFER_UNSUPPORTED;
    GLenum finalDrawStatus = GL_FRAMEBUFFER_UNSUPPORTED;
    GLenum finalPreflightError = GL_NO_ERROR;

    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, g_outputFramebuffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, destinationFramebuffer);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &finalReadFbo);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &finalDrawFbo);
    glGetIntegerv(GL_READ_BUFFER, &finalReadBuffer);
    glGetIntegerv(GL_DRAW_BUFFER0, &finalDrawBuffer);
    finalReadStatus = glCheckFramebufferStatus(GL_READ_FRAMEBUFFER);
    finalDrawStatus = glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER);

    if (finalReadFbo != 0) {
        glGetFramebufferAttachmentParameteriv(GL_READ_FRAMEBUFFER,
            GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE,
            &finalReadAttachmentType);
        glGetFramebufferAttachmentParameteriv(GL_READ_FRAMEBUFFER,
            GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME,
            &finalReadAttachmentName);
    }
    if (finalDrawFbo != 0) {
        glGetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER,
            GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE,
            &finalDrawAttachmentType);
        glGetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER,
            GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME,
            &finalDrawAttachmentName);
    }
    finalPreflightError = glGetError();

    if (finalPreflightError == GL_NO_ERROR &&
        finalReadStatus == GL_FRAMEBUFFER_COMPLETE &&
        finalDrawStatus == GL_FRAMEBUFFER_COMPLETE) {
        glBlitFramebuffer(0, 0, outputWidth, outputHeight,
                          0, 0, outputWidth, outputHeight,
                          GL_COLOR_BUFFER_BIT, GL_LINEAR);
        CheckPipelineStage("final framebuffer blit");
    } else if (firstPipelineError == GL_NO_ERROR) {
        firstPipelineError = finalPreflightError != GL_NO_ERROR
            ? finalPreflightError : GL_INVALID_FRAMEBUFFER_OPERATION;
        snprintf(firstPipelineStage, sizeof(firstPipelineStage),
            "final framebuffer preflight");
    }
    presentSubmitNs = FSR_MonotonicNs() - presentStartNs;

    // Restore the GL state touched by the two compute passes and final blit.
    const uint64_t restoreStartNs = FSR_MonotonicNs();
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)oldRead);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)oldDraw);
    glBindImageTexture(2, (GLuint)oldImageName, oldImageLevel,
                       oldImageLayered ? GL_TRUE : GL_FALSE, oldImageLayer,
                       oldImageAccess ? (GLenum)oldImageAccess : GL_READ_ONLY,
                       oldImageFormat ? (GLenum)oldImageFormat : GL_RGBA16F);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, (GLuint)oldIndexedUbo);
    glBindBuffer(GL_UNIFORM_BUFFER, (GLuint)oldGenericUbo);
    glBindTexture(GL_TEXTURE_2D, sourceTexture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, oldMinFilter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, oldMagFilter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, oldWrapS);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, oldWrapT);
    glBindTexture(GL_TEXTURE_2D, (GLuint)oldTexture);
    glBindSampler(1, (GLuint)oldSamplerUnit1);
    glActiveTexture((GLenum)oldActive);
    glUseProgram((GLuint)oldProgram);
    glViewport(oldViewport[0], oldViewport[1], oldViewport[2], oldViewport[3]);
    glScissor(oldScissorBox[0], oldScissorBox[1], oldScissorBox[2], oldScissorBox[3]);
    if (scissorEnabled) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
    CheckPipelineStage("GL state restoration");
    restoreNs = FSR_MonotonicNs() - restoreStartNs;

    GLenum error = firstPipelineError;
    if (error != GL_NO_ERROR)
    {
        char message[512] = {};
        snprintf(message, sizeof(message),
            "OpenGL error at %s: 0x%X (read FBO=%d status=0x%X buffer=0x%X color=%d/%d; draw FBO=%d status=0x%X buffer=0x%X color=%d/%d; preflight=0x%X; EASU=%u context=%p/%p)",
            firstPipelineStage[0] ? firstPipelineStage : "pipeline",
            (unsigned int)error,
            finalReadFbo, (unsigned int)finalReadStatus,
            (unsigned int)finalReadBuffer, finalReadAttachmentType, finalReadAttachmentName,
            finalDrawFbo, (unsigned int)finalDrawStatus,
            (unsigned int)finalDrawBuffer, finalDrawAttachmentType, finalDrawAttachmentName,
            (unsigned int)finalPreflightError, (unsigned int)g_easuProgram,
            (void*)g_initializedContext, (void*)eglGetCurrentContext());
        SetError(message);
        return false;
    }

    snprintf(g_lastError, sizeof(g_lastError),
             runRcas ? "EASU + RCAS completed: %dx%d -> %dx%d"
                     : "EASU completed (RCAS bypassed): %dx%d -> %dx%d",
             sourceWidth, sourceHeight, outputWidth, outputHeight);

    // CPU submission timings only; GPU execution time is not measured here.
    static uint64_t frames = 0, totalNs = 0, stateNs = 0;
    static uint64_t easuNs = 0, rcasNs = 0, presentNs = 0, restoreTotalNs = 0;
    static uint64_t captureTotalNs = 0, textureSetupTotalNs = 0, uniformSetupTotalNs = 0;
    static uint64_t uniformBindTotalNs = 0, uniformDataTotalNs = 0;
    static uint64_t uniformBaseTotalNs = 0, uniformCheckTotalNs = 0;
    const uint64_t processEndNs = FSR_MonotonicNs();
    totalNs += processEndNs >= processStartNs ? processEndNs - processStartNs : 0;
    stateNs += stateQueryEndNs >= stateQueryStartNs ? stateQueryEndNs - stateQueryStartNs : 0;
    captureTotalNs += stateCaptureNs; textureSetupTotalNs += textureSetupNs;
    uniformSetupTotalNs += uniformSetupNs;
    uniformBindTotalNs += uniformBindNs; uniformDataTotalNs += uniformDataNs;
    uniformBaseTotalNs += uniformBaseNs; uniformCheckTotalNs += uniformCheckNs;
    easuNs += easuSubmitNs; rcasNs += rcasSubmitNs;
    presentNs += presentSubmitNs; restoreTotalNs += restoreNs;
    ++frames;
    if (frames >= 30) {
        const double divisor = (double)frames * 1000000.0;
        AppendFsrCpuSubmissionTiming(frames, totalNs, stateNs, easuNs,
            rcasNs, presentNs, restoreTotalNs, captureTotalNs,
            textureSetupTotalNs, uniformSetupTotalNs,
            uniformBindTotalNs, uniformDataTotalNs,
            uniformBaseTotalNs, uniformCheckTotalNs);
        logger->Info("[FSR PERF CPU-SUBMIT avg ms/frame] total=%.3f state-query/setup=%.3f EASU-submit=%.3f RCAS-submit=%.3f present-submit=%.3f restore=%.3f frames=%llu",
            (double)totalNs/divisor, (double)stateNs/divisor,
            (double)easuNs/divisor, (double)rcasNs/divisor,
            (double)presentNs/divisor, (double)restoreTotalNs/divisor,
            (unsigned long long)frames);
        frames = totalNs = stateNs = easuNs = rcasNs = presentNs = restoreTotalNs = 0;
        captureTotalNs = textureSetupTotalNs = uniformSetupTotalNs = 0;
        uniformBindTotalNs = uniformDataTotalNs = 0;
        uniformBaseTotalNs = uniformCheckTotalNs = 0;
    }
    return true;
}
