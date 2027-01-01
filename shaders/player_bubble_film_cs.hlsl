// Native Vulkan GPU compute 2D incompressible vorticity-streamfunction soap-film
// fluid simulator on the spherical bubble membrane (inspired by jeantimex/foam flow.ts).
// Simulates baroclinic buoyancy torque, incompressible curl advection (grad^perp psi),
// nonlinear Poiseuille h^3 gravity drainage, and rising marginal-regeneration plumes.
#include "common/live_bindings.hlsli"

DVE_LIVE_BIND(0, 0) cbuffer BubbleFilmSimCB : register(b0) {
    uint4 gDimsPass;      // x = W (128), y = H (64), z = slotCount (<=32), w = passKind (0..3)
    float4 gTimeParams;   // x = dt, y = simTime, z = drainageRate, w = stirStrength
    float4 gSlotSeed[32]; // x = seedId (0 inactive, negative forces re-init), y = thickScale, z = accelX, w = accelZ
};

DVE_LIVE_BIND(1, 0) StructuredBuffer<float4> gFilmIn : register(t0);   // x=thick[0..1], y=vorticity, z=stream, w=seedId
DVE_LIVE_BIND(2, 0) RWStructuredBuffer<float4> gFilmOut : register(u1);
// Pre-advection state, read only by pass 3 (MacCormack correction).
DVE_LIVE_BIND(3, 0) StructuredBuffer<float4> gFilmPrev : register(t2);

static const float kPi = 3.14159265359F;
static const float kTwoPi = 6.28318530718F;

uint FilmIdx(uint slot, int x, int y) {
    int W = int(gDimsPass.x);
    int H = int(gDimsPass.y);
    int wx = ((x % W) + W) % W;
    int wy = clamp(y, 0, H - 1);
    return (slot * gDimsPass.y + uint(wy)) * gDimsPass.x + uint(wx);
}

float4 SampleFilmBilinear(uint slot, float fx, float fy) {
    float W = float(gDimsPass.x);
    float H = float(gDimsPass.y);
    fx = fx - floor(fx / W) * W;
    fy = clamp(fy, 0.0F, H - 1.0001F);
    int x0 = int(floor(fx));
    int y0 = int(floor(fy));
    float tx = fx - float(x0);
    float ty = fy - float(y0);
    float4 c00 = gFilmIn[FilmIdx(slot, x0,     y0)];
    float4 c10 = gFilmIn[FilmIdx(slot, x0 + 1, y0)];
    float4 c01 = gFilmIn[FilmIdx(slot, x0,     y0 + 1)];
    float4 c11 = gFilmIn[FilmIdx(slot, x0 + 1, y0 + 1)];
    return lerp(lerp(c00, c10, tx), lerp(c01, c11, tx), ty);
}

float FilmHash11(float p) {
    p = frac(p * 0.1031F);
    p *= p + 33.33F;
    p *= p + p;
    return frac(p);
}

// Golden-angle harmonic blob pattern (thin at top pole, thicker at bottom, wavy iridescent layers)
float InitialFilmThickness(float3 dir, float seedId, float thickScale) {
    float sum = 0.0F;
    float total = 1.0e-6F;
    const float invBlob2 = 1.0F / (2.0F * 0.23F * 0.23F);
    for (int i = 0; i < 48; ++i) {
        float fi = float(i);
        float h = -0.92F + 1.84F * ((fi + 0.5F) / 48.0F); // -0.92 (bottom) -> +0.92 (top)
        float ring = sqrt(max(1.0F - h * h, 0.0F));
        float turn = fi * 2.3999632F + seedId * 1.73F;
        float3 c = float3(ring * cos(turn), h, ring * sin(turn));
        float3 d = dir - c;
        float w = exp(-dot(d, d) * invBlob2);
        // Bottom starts thick (~0.68..0.98 -> 750..1080 nm), top starts thinner (~0.20..0.58 -> 220..640 nm)
        float h01 = saturate(h * 0.5F + 0.5F);
        float rnd = FilmHash11(fi * 17.31F + seedId * 53.7F);
        float target = lerp(0.86F, 0.30F, pow(h01, 0.78F)) + (rnd - 0.5F) * 0.42F;
        sum += w * saturate(target);
        total += w;
    }
    // Add a sharp banded wave harmonic so delicate interference fringes appear immediately
    float wave = 0.075F * sin(dir.y * 9.0F + seedId * 3.1F + 1.6F * sin(dir.x * 3.5F + dir.z * 3.1F));
    return clamp((sum / total + wave) * thickScale, 0.04F, 0.99F);
}

[numthreads(8, 8, 1)]
void main(uint3 dtid : SV_DispatchThreadID) {
    const uint x = dtid.x;
    const uint y = dtid.y;
    const uint slot = dtid.z;
    if (x >= gDimsPass.x || y >= gDimsPass.y || slot >= gDimsPass.z) return;

    const float4 slotInfo = gSlotSeed[slot];
    if (slotInfo.x == 0.0F) return;
    // Negative seed: the CPU saw a new bubble take this slot and forces re-init,
    // rather than trusting whatever seed a previous occupant left in GPU memory.
    const bool forceInit = slotInfo.x < 0.0F;
    const float seedId = abs(slotInfo.x);

    const uint idx = FilmIdx(slot, int(x), int(y));
    const uint passKind = gDimsPass.w;
    const float dt = max(gTimeParams.x, 1.0e-4F);
    const float simTime = gTimeParams.y;
    const float W = float(gDimsPass.x);
    const float H = float(gDimsPass.y);
    const float dPhi = kTwoPi / W;
    const float dTheta = kPi / H;
    const float phi = (float(x) + 0.5F) * dPhi;
    const float theta = (float(y) + 0.5F) * dTheta;
    const float sinT = max(sin(theta), 0.16F);
    const float cosT = cos(theta);
    const float3 dir = float3(sin(theta) * cos(phi), cosT, sin(theta) * sin(phi));

    float4 cur = gFilmIn[idx];

    // Pass 0: Init or baroclinic vorticity
    if (passKind == 0u) {
        // Initialize newly spawned bubble slot (the negated form also catches NaN)
        if (forceInit || !(abs(cur.w - seedId) <= 1.0e-3F)) {
            float h0 = InitialFilmThickness(dir, seedId, max(slotInfo.y, 0.5F));
            float w0 = 1.6F * sin(dir.x * 3.5F + seedId) * cos(dir.z * 3.1F - seedId * 0.7F)
                     + 1.1F * cos(dir.y * 4.2F + dir.x * 2.1F + seedId * 1.9F);
            w0 *= sin(theta) * sin(theta);
            gFilmOut[idx] = float4(h0, w0, 0.0F, seedId);
            return;
        }

        // Keep poles completely smooth and free of radial pinch artifacts
        if (y == 0u || y + 1u == gDimsPass.y) {
            const int ny = (y == 0u) ? 1 : int(gDimsPass.y) - 2;
            float avgH = 0.0F;
            for (int k = 0; k < 16; ++k) {
                avgH += gFilmIn[FilmIdx(slot, k * int(gDimsPass.x / 16u), ny)].x;
            }
            gFilmOut[idx] = float4(avgH / 16.0F, 0.0F, 0.0F, seedId);
            return;
        }

        // Compute baroclinic buoyancy torque: heavy thick film sinks beside light thin film!
        float4 cL = gFilmIn[FilmIdx(slot, int(x) - 1, int(y))];
        float4 cR = gFilmIn[FilmIdx(slot, int(x) + 1, int(y))];
        float4 cU = gFilmIn[FilmIdx(slot, int(x), int(y) - 1)];
        float4 cD = gFilmIn[FilmIdx(slot, int(x), int(y) + 1)];

        float dhDPhi = (cR.x - cL.x) / (2.0F * dPhi * sinT);
        float dhDTheta = (cD.x - cU.x) / (2.0F * dTheta);

        // Baroclinic torque = -n . (grad(h) x g_eff) / (h + 0.15), damped smoothly at poles
        const float poleFade = smoothstep(0.08F, 0.32F, sin(theta));
        const float kWeight = 6.5F;
        float torque = -(kWeight * sin(theta) * dhDPhi) / (cur.x + 0.15F);
        torque += (slotInfo.z * sin(phi) - slotInfo.w * cos(phi)) * dhDTheta * 2.0F / (cur.x + 0.15F);

        // Gentle multi-frequency air-current stirring around the bubble
        float stir = gTimeParams.w * (
            sin(3.1F * dir.x + 0.95F * simTime + 1.5F * dir.y + seedId) * cos(2.7F * dir.z - 0.75F * simTime) +
            sin(4.3F * dir.y - 1.15F * simTime + 2.2F * dir.z - seedId * 0.6F) * cos(3.7F * dir.x + 0.55F * simTime)
        );

        // Vorticity Laplacian diffusion
        float lapW = (cL.y + cR.y + cU.y + cD.y - 4.0F * cur.y);
        float wNew = (cur.y + dt * ((torque + stir) * poleFade + 1.8F * lapW)) * exp(-0.45F * dt);
        wNew = clamp(wNew, -20.0F, 20.0F) * poleFade;

        gFilmOut[idx] = float4(cur.x, wNew, cur.z, seedId);
        return;
    }

    if (passKind == 1u) {
        // Jacobi solver for spherical streamfunction: laplacian(psi) = vorticity
        if (y == 0u || y + 1u == gDimsPass.y) {
            gFilmOut[idx] = float4(cur.x, cur.y, 0.0F, cur.w);
            return;
        }
        float pL = gFilmIn[FilmIdx(slot, int(x) - 1, int(y))].z;
        float pR = gFilmIn[FilmIdx(slot, int(x) + 1, int(y))].z;
        float pU = gFilmIn[FilmIdx(slot, int(x), int(y) - 1)].z;
        float pD = gFilmIn[FilmIdx(slot, int(x), int(y) + 1)].z;

        float invDPhi2 = 1.0F / (dPhi * dPhi * sinT * sinT);
        float invDTheta2 = 1.0F / (dTheta * dTheta);
        float denom = 2.0F * (invDPhi2 + invDTheta2);
        float psiNew = ((pL + pR) * invDPhi2 + (pU + pD) * invDTheta2 - cur.y) / denom;
        gFilmOut[idx] = float4(cur.x, cur.y, psiNew, cur.w);
        return;
    }

    // Passes 2+3: MacCormack advection along u = grad^perp(psi). Pass 2 writes the
    // forward semi-Lagrangian step phi1(x) = phi^n(x - d) to the intermediate buffer;
    // pass 3 backtraces phi2(x) = phi1(x + d) from that intermediate and corrects with
    // phi1 + 0.5 * (phi^n - phi2), limited to the departure neighbourhood of phi^n.
    // (Sampling phi^n for the forward leg instead would land back on phi^n itself and
    // the correction would vanish, leaving plain semi-Lagrangian diffusion.)
    if (y == 0u || y + 1u == gDimsPass.y) {
        const int ny = (y == 0u) ? 1 : int(gDimsPass.y) - 2;
        float avgH = 0.0F;
        for (int k = 0; k < 16; ++k) {
            avgH += gFilmIn[FilmIdx(slot, k * int(gDimsPass.x / 16u), ny)].x;
        }
        gFilmOut[idx] = float4(clamp(avgH / 16.0F, 0.025F, 1.0F), 0.0F, 0.0F, seedId);
        return;
    }
    float pL = gFilmIn[FilmIdx(slot, int(x) - 1, int(y))].z;
    float pR = gFilmIn[FilmIdx(slot, int(x) + 1, int(y))].z;
    float pU = gFilmIn[FilmIdx(slot, int(x), int(y) - 1)].z;
    float pD = gFilmIn[FilmIdx(slot, int(x), int(y) + 1)].z;

    const float poleAdvFade = smoothstep(0.06F, 0.30F, sin(theta));
    float uPhi = (-(pD - pU) / (2.0F * dTheta)) * poleAdvFade;
    float uTheta = ((pR - pL) / (2.0F * dPhi * sinT)) * poleAdvFade;

    // Convert tangent velocity (rad/s) to grid-cell step, clamp to CFL <= 2.5 cells
    float dxCell = clamp((uPhi / (dPhi * sinT)) * dt, -2.5F, 2.5F);
    float dyCell = clamp((uTheta / dTheta) * dt, -2.5F, 2.5F);

    float hNew;
    float wNew;
    if (passKind == 2u) {
        // Forward leg only; drainage and plumes apply once, after correction in pass 3.
        float4 adv = SampleFilmBilinear(slot, float(x) - dxCell, float(y) - dyCell);
        hNew = clamp(adv.x, 0.025F, 1.0F);
        wNew = clamp(adv.y, -24.0F, 24.0F);
        gFilmOut[idx] = float4(hNew, wNew, cur.z, seedId);
        return;
    }

    // Pass 3: gFilmIn is the forward intermediate phi1 (psi carried through pass 2),
    // gFilmPrev is phi^n. Velocity is recomputed from phi1's psi, which pass 2 copied
    // unchanged, so d matches the forward leg.
    float fx = float(x) - dxCell;
    float fy = float(y) - dyCell;
    float4 phi1 = cur;
    float4 phi2 = SampleFilmBilinear(slot, float(x) + dxCell, float(y) + dyCell);
    float4 phiN = gFilmPrev[idx];
    hNew = phi1.x + 0.5F * (phiN.x - phi2.x);
    wNew = phi1.y + 0.5F * (phiN.y - phi2.y);

    // Limit to the 2x2 departure neighbourhood of phi^n: no new extrema, no ringing.
    int bx0 = int(floor(fx));
    int by0 = int(floor(clamp(fy, 0.0F, H - 1.0001F)));
    float4 n00 = gFilmPrev[FilmIdx(slot, bx0,     by0)];
    float4 n10 = gFilmPrev[FilmIdx(slot, bx0 + 1, by0)];
    float4 n01 = gFilmPrev[FilmIdx(slot, bx0,     by0 + 1)];
    float4 n11 = gFilmPrev[FilmIdx(slot, bx0 + 1, by0 + 1)];
    hNew = clamp(hNew, min(min(n00.x, n10.x), min(n01.x, n11.x)),
                        max(max(n00.x, n10.x), max(n01.x, n11.x)));
    wNew = clamp(wNew, min(min(n00.y, n10.y), min(n01.y, n11.y)),
                        max(max(n00.y, n10.y), max(n01.y, n11.y)));

    // Nonlinear Poiseuille gravity drainage (dh/dt = -D * d/dTheta(h^3 * sin(theta)))
    float hUp = gFilmPrev[FilmIdx(slot, int(x), int(y) - 1)].x;
    float fluxIn = (y > 0u) ? (hUp * hUp * hUp * sin(max(theta - 0.5F * dTheta, 0.0F))) : 0.0F;
    float fluxOut = (y + 1u < gDimsPass.y) ? (hNew * hNew * hNew * sin(min(theta + 0.5F * dTheta, kPi))) : 0.0F;
    hNew += gTimeParams.z * dt * (fluxIn - fluxOut) / max(dTheta * sinT, 0.08F);

    // Marginal regeneration plumes rising from the lower meniscus (damped smoothly at pole)
    float bottomBand = smoothstep(0.74F * kPi, 0.90F * kPi, theta) * smoothstep(0.99F * kPi, 0.91F * kPi, theta);
    if (bottomBand > 0.001F) {
        float plumeWave = sin(phi * 4.0F + 1.15F * simTime + seedId) * cos(phi * 3.0F - 0.85F * simTime)
                        + 0.45F * sin(phi * 6.0F - 1.5F * simTime + seedId * 2.1F);
        float target = plumeWave > 0.35F ? 0.34F : 0.88F;
        hNew += (target - hNew) * (1.0F - exp(-1.7F * bottomBand * dt));
    }

    hNew = clamp(hNew, 0.025F, 1.0F);
    wNew = clamp(wNew, -24.0F, 24.0F);
    gFilmOut[idx] = float4(hNew, wNew, cur.z, seedId);
}
