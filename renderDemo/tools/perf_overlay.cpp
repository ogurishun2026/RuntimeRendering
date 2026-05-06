#include "perf_overlay.h"

#include <bgfx/bgfx.h>
#include <bx/timer.h>

namespace tools {

namespace {
int64_t s_lastUpdate = 0;
int     s_frames     = 0;
float   s_fps        = 0.0f;
float   s_ms         = 0.0f;
}

void perfOverlay()
{
    if (s_lastUpdate == 0) s_lastUpdate = bx::getHPCounter();

    ++s_frames;
    int64_t now     = bx::getHPCounter();
    int64_t freq    = bx::getHPFrequency();
    float   elapsed = (float)(now - s_lastUpdate) / (float)freq;
    if (elapsed >= 0.5f)
    {
        s_fps        = (float)s_frames / elapsed;
        s_ms         = elapsed * 1000.0f / (float)s_frames;
        s_frames     = 0;
        s_lastUpdate = now;
    }

    bgfx::dbgTextPrintf(0, 0, 0x0f, "FPS: %5.1f  Frame: %5.2f ms", s_fps, s_ms);
}

}
