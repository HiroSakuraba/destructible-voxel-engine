#pragma once

// Optional Tracy real-time profiler instrumentation (enable with -DDVE_ENABLE_TRACY=ON).
// Compiles to zero-overhead no-ops when DVE_ENABLE_TRACY is OFF.
#if defined(DVE_HAVE_TRACY) && DVE_HAVE_TRACY
#include <tracy/Tracy.hpp>
#define DVE_PROFILE_FRAME() FrameMark
#define DVE_PROFILE_ZONE() ZoneScoped
#define DVE_PROFILE_ZONE_N(name) ZoneScopedN(name)
#define DVE_PROFILE_PLOT(name, value) TracyPlot(name, value)
#else
#define DVE_PROFILE_FRAME() ((void)0)
#define DVE_PROFILE_ZONE() ((void)0)
#define DVE_PROFILE_ZONE_N(name) ((void)0)
#define DVE_PROFILE_PLOT(name, value) ((void)0)
#endif
