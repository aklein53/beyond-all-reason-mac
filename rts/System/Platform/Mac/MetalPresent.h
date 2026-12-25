/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef MAC_METAL_PRESENT_H
#define MAC_METAL_PRESENT_H

// macOS manual Metal present path.
//
// Mesa's EGL on macOS is built with the "surfaceless" platform, so
// eglCreateWindowSurface() fails and the engine renders into an off-screen
// pbuffer that eglSwapBuffers() can never present. These helpers take the
// pixels the engine rendered (read back via glReadPixels) and blit them onto
// the window's CAMetalLayer drawable via Metal, so something actually appears.

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Declare the byte order the engine will write into the IOSurface buffer
// (true = RGBA, false = BGRA, the default). Must be called before the first
// MacMetalPresent_AcquireIOSurfaceBuffer; a later change recreates the
// backing. Lets the engine read back in the framebuffer's NATIVE component
// order so Mesa's GPU-pack PBO path engages (a swizzling read falls off the
// fast path).
void MacMetalPresent_SetSourceRGBA(int rgba);

// caMetalLayer: the CAMetalLayer* already attached to the SDL window's NSView
// (the same pointer GetNSViewFromSDLWindow returns). Returns true on success.
bool MacMetalPresent_Init(void* caMetalLayer);

// Present a CPU pixel buffer (BGRA8, w*h*4 bytes, top-down) to the layer.
// flipY: if true, the source is treated as OpenGL bottom-up and flipped.
// Used for early splash / solid colors before the main render path is up.
void MacMetalPresent_PresentBGRA(int w, int h, const void* pixels, bool flipY);

// IOSurface zero-copy path.
//
// Acquire returns a CPU-writable pointer backed by an IOSurface that is also
// bound as an MTLTexture. The caller should glReadPixels (or otherwise fill)
// the buffer with BGRA8 pixel data (`*outRowBytes` may exceed `w*4` due to
// alignment, so honor it via glPixelStorei(GL_PACK_ROW_LENGTH, ...)). Then
// call Present to issue the Y-flipped blit to the drawable. Returns NULL on
// failure (caller should fall back to MacMetalPresent_PresentBGRA).
void* MacMetalPresent_AcquireIOSurfaceBuffer(int w, int h, size_t* outRowBytes);
void  MacMetalPresent_PresentIOSurface(bool flipY);

// Direct pixel-buffer present path (zero CPU copies).
//
// `base` is a PAGE-ALIGNED, persistently-mapped GL PIXEL_PACK buffer holding
// the frame as tightly-packed w*h*4 bytes (bottom-up when flipY). The pointer
// is wrapped once in an MTLBuffer via newBufferWithBytesNoCopy (cached by
// address); the present shader reads the pixels straight from unified memory,
// so the per-frame CPU map+memcpy into the IOSurface disappears. The caller
// guarantees `base` stays mapped and its GPU pack is complete until the
// present completes (ring depth >= present pipelining, enforced engine-side).
// srcRGBA: byte order of the packed pixels. Returns false if the wrap or
// pipeline setup failed (caller should fall back to the IOSurface path).
bool MacMetalPresent_PresentPixelBuffer(void* base, size_t len, int w, int h,
                                        bool srcRGBA, bool flipY);

// Drop all cached MTLBuffer wraps after draining in-flight presents. MUST be
// called before the caller unmaps/deletes the underlying PBOs (resize).
void MacMetalPresent_InvalidatePixelBuffers(void);

// Display pacing (VSync != 0 on macOS).
//
// SetPacing: enabled = block the main thread in PaceWait while presents in
// flight >= maxInFlight (clamped to 1..2). Ignored (never paced) under
// SPRING_MAC_PERF_PIN. Safe to call before MacMetalPresent_Init.
void MacMetalPresent_SetPacing(int enabled, int maxInFlight);
// Called on the main thread at the end of PresentFrame, after the present was
// queued. Waits at most 100 ms, then suspends pacing until a presented
// handler fires. No-op when pacing is off.
void MacMetalPresent_PaceWait(void);
// Called as the last action of PresentFrame. Returns the CACurrentMediaTime
// stamp of the input sample that drives the NEXT frame (the engine polls
// input right after SwapBuffers returns).
double MacMetalPresent_FrameStart(void);
// Input sample time of the frame about to be presented; read at dispatch and
// carried with the present for the input-to-glass statistic. Call before each
// present; 0 = unknown (sample skipped).
void MacMetalPresent_SetPresentInputTime(double t);

// Presentation statistics (SPRING_MAC_PRESENT_STATS=1). Samples are collected
// only when that env var is set; MacMetalPresent_DrainStats returns the
// window since the previous drain and clears it. Times in milliseconds.
typedef struct MacMetalPresentStats {
	uint64_t shown;             // presents with presentedTime != 0
	uint64_t dropped;           // budget drops, nil drawables, presentedTime == 0
	uint64_t intervalCount;     // consecutive shown-present gaps
	double   intervalMeanMs;
	double   intervalP50Ms;
	double   intervalP95Ms;
	double   intervalMaxMs;
	uint64_t latencyCount;      // shown presents with a known input time
	double   latencyMeanMs;     // input sample -> presentedTime
	double   latencyP95Ms;
} MacMetalPresentStats;

void MacMetalPresent_DrainStats(MacMetalPresentStats* out);

#ifdef __cplusplus
}
#endif

#endif
