#ifndef DVE_COMPILER_HLSLI
#define DVE_COMPILER_HLSLI
// Large functions called from several places stay functions in DXC's output, which keeps the shader small and the
// graphics driver's compile short. glslang, which scripts/validate_shaders.sh runs, does not know the attribute.
#ifdef __hlsl_dx_compiler
#define DVE_NOINLINE [noinline]
#else
#define DVE_NOINLINE
#endif
#endif
