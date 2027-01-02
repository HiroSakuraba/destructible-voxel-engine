# Specialize the SDK's photometric raster shader only in DVE's binary tree.
# Keep the host ABI and the external checkout unchanged.
file(READ "${SOURCE}/transport.slang" transport)
file(READ "${SOURCE}/mesh.slang" mesh)
file(READ "${SOURCE}/lobes.slang" lobes)

function(replace_once variable anchor replacement)
    string(FIND "${${variable}}" "${anchor}" first)
    string(FIND "${${variable}}" "${anchor}" last REVERSE)
    if(first LESS 0 OR NOT first EQUAL last)
        message(FATAL_ERROR "Incompatible RaySynapse ${variable} shader. Check the SDK revision in docs/RENDERING_OPTIONS.md.")
    endif()
    string(REPLACE "${anchor}" "${replacement}" text "${${variable}}")
    set(${variable} "${text}" PARENT_SCOPE)
endfunction()

replace_once(lobes [=[float3 behind=max(sceneColour.SampleLevel(wrap,pixel/extent,lod).rgb-front,0.);]=]
    [=[float3 behind=dveTransmittedScene(a.detail.xy,n,position,pixel,extent,levels,lod,front);]=])
replace_once(lobes [=[float3 lobeTransmission(]=]
    [=[#include "raysynapse_transmission.slang"
float3 lobeTransmission(]=])
replace_once(mesh [=[#include "../../materials/surface.slang"]=] [=[#include "engine/materials/surface.slang"]=])
replace_once(mesh [=[#include "lobes.slang"]=] "${lobes}")
# This is also used by the material preview helper. Keep the non-glass brush path intact.
set(brush "lobeBrush(s.rough,s.brush,s.lobe,a.detail);")
string(FIND "${mesh}" "${brush}" first)
string(FIND "${mesh}" "${brush}" last REVERSE)
if(first LESS 0 OR first EQUAL last)
    message(FATAL_ERROR "Incompatible RaySynapse mesh brush. Check the SDK revision in docs/RENDERING_OPTIONS.md.")
endif()
string(REPLACE "${brush}"
    [=[if(s.lobe.transmission>0 && s.lobe.gltfBrush) s.brush=dveGlassBrush(s.n,a.detail.xy);
    else lobeBrush(s.rough,s.brush,s.lobe,a.detail);]=] mesh "${mesh}")
replace_once(transport [=[#include "mesh.slang"]=] "${mesh}")
file(WRITE "${OUTPUT}" "${transport}")
