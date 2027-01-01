// Vulkan GPU compute open-uniform quadratic B-spline cloth surface tessellator
// Matches dve::evaluate_bspline_cloth_surface() (exact Cox-de Boor degree-2 basis & derivatives).
cbuffer BSplineClothEvalCB : register(b0) {
    uint4 gDims; // x = ctrlCols, y = ctrlRows, z = outCols, w = outRows
};

StructuredBuffer<float4> gControlPoints : register(t1); // xyz = control point position, w = unused
RWStructuredBuffer<float4> gOutPositions : register(u2); // xyz = surface position, w = u param
RWStructuredBuffer<float4> gOutNormals : register(u3);   // xyz = unit normal, w = v param

float OpenUniformKnot(uint knotIdx, uint ctrlCount) {
    if (knotIdx <= 2u) return 0.0;
    if (knotIdx >= ctrlCount) return float(ctrlCount - 2u);
    return float(knotIdx - 2u);
}

float SafeRatio(float num, float den) {
    return abs(den) > 1.0e-6 ? (num / den) : 0.0;
}

void EvalQuadraticBasis(uint ctrlCount, float coord, out uint outIdx[3], out float outVal[3], out float outDeriv[3]) {
    float domMax = float(ctrlCount - 2u);
    float clamped = clamp(coord, 0.0, domMax);
    // Clamp slightly inside the last span at the right endpoint (matches CPU nextafter)
    uint span = (clamped >= domMax) ? (ctrlCount - 3u) : min(uint(floor(clamped)), ctrlCount - 3u);
    uint k = span + 2u; // knot index such that knots[k] <= u < knots[k+1]
    float u = clamped;

    // Knots needed: k-2, k-1, k, k+1, k+2, k+3
    float t_km2 = OpenUniformKnot(k - 2u, ctrlCount);
    float t_km1 = OpenUniformKnot(k - 1u, ctrlCount);
    float t_k   = OpenUniformKnot(k,      ctrlCount);
    float t_kp1 = OpenUniformKnot(k + 1u, ctrlCount);
    float t_kp2 = OpenUniformKnot(k + 2u, ctrlCount);
    float t_kp3 = OpenUniformKnot(k + 3u, ctrlCount);

    // Degree 1: only N_{k-1,1} and N_{k,1} are non-zero (from N_{k,0} = 1)
    float n1_km1 = SafeRatio(t_kp1 - u, t_kp1 - t_k);
    float n1_k   = SafeRatio(u - t_k,   t_kp1 - t_k);

    // Degree 2: N_{k-2,2}, N_{k-1,2}, N_{k,2}
    float dL0 = t_k   - t_km2; // unused since N_{k-2,1} = 0
    float dR0 = t_kp1 - t_km1;
    float dL1 = t_kp1 - t_km1;
    float dR1 = t_kp2 - t_k;
    float dL2 = t_kp2 - t_k;
    float dR2 = t_kp3 - t_kp1; // unused since N_{k+1,1} = 0

    outIdx[0] = span;
    outIdx[1] = span + 1u;
    outIdx[2] = span + 2u;

    outVal[0] = SafeRatio(t_kp1 - u, dR0) * n1_km1;
    outVal[1] = SafeRatio(u - t_km1, dL1) * n1_km1 + SafeRatio(t_kp2 - u, dR1) * n1_k;
    outVal[2] = SafeRatio(u - t_k,   dL2) * n1_k;

    outDeriv[0] = -SafeRatio(2.0, dR0) * n1_km1;
    outDeriv[1] =  SafeRatio(2.0, dL1) * n1_km1 - SafeRatio(2.0, dR1) * n1_k;
    outDeriv[2] =  SafeRatio(2.0, dL2) * n1_k;
}

[numthreads(8, 8, 1)]
void main(uint3 dtid : SV_DispatchThreadID) {
    if (dtid.x >= gDims.z || dtid.y >= gDims.w) return;
    const uint ctrlCols = gDims.x;
    const uint ctrlRows = gDims.y;
    const float domU = float(ctrlCols - 2u);
    const float domV = float(ctrlRows - 2u);
    const float u = gDims.z > 1u ? (float(dtid.x) / float(gDims.z - 1u)) * domU : 0.0;
    const float v = gDims.w > 1u ? (float(dtid.y) / float(gDims.w - 1u)) * domV : 0.0;

    uint uIdx[3], vIdx[3];
    float uVal[3], uDer[3], vVal[3], vDer[3];
    EvalQuadraticBasis(ctrlCols, u, uIdx, uVal, uDer);
    EvalQuadraticBasis(ctrlRows, v, vIdx, vVal, vDer);

    float3 pos = float3(0.0, 0.0, 0.0);
    float3 du = float3(0.0, 0.0, 0.0);
    float3 dv = float3(0.0, 0.0, 0.0);

    [unroll] for (uint rv = 0u; rv < 3u; ++rv) {
        [unroll] for (uint cu = 0u; cu < 3u; ++cu) {
            float3 cp = gControlPoints[vIdx[rv] * ctrlCols + uIdx[cu]].xyz;
            pos += cp * (uVal[cu] * vVal[rv]);
            du  += cp * (uDer[cu] * vVal[rv]);
            dv  += cp * (uVal[cu] * vDer[rv]);
        }
    }

    float3 n = cross(du, dv);
    float nLen = length(n);
    n = nLen > 1.0e-6 ? (n / nLen) : float3(0.0, 1.0, 0.0);

    const uint outIdx = dtid.y * gDims.z + dtid.x;
    gOutPositions[outIdx] = float4(pos, u);
    gOutNormals[outIdx] = float4(n, v);
}
