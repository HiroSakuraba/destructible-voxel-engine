# Only the stock opaque photometric DXR entry has both the glossy term
# and final lighting in scope. Keep the selected SDK source untouched.
file(READ "${SOURCE}" shader)
set(anchor "o.hdr=float4(min(light,65000),s.base.a);")
string(FIND "${shader}" "${anchor}" first)
string(FIND "${shader}" "${anchor}" last REVERSE)
if(first LESS 0 OR NOT first EQUAL last)
    message(FATAL_ERROR "Incompatible RaySynapse transport.slang. Check the photometric HDR output in the SDK version listed in docs/RENDERING_OPTIONS.md.")
endif()
string(REPLACE "${anchor}" "${anchor}\n#include \"raysynapse_reflection.slang\"\n" shader "${shader}")
file(WRITE "${OUTPUT}" "${shader}")
