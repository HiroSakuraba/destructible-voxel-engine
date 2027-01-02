        sLeaving = within[0];
#ifdef DVE_TRANSPORT
        bool firstContact=w.primary!=0;
        bool sameRay=ShareCamera() && firstContact;
        w.primary=0;
        SceneHit hit;
        if (sameRay && secondPath) hit=cameraHit;
        else {
            hit=TraceScene(origin,direction,reach,kNoInstance,false);
            if (sameRay) cameraHit=hit;
        }
#else
        const SceneHit hit = TraceScene(origin, direction, reach, kNoInstance, false);
#endif
        sLeaving = kNoInstance;
        float nearest = hit.t;
        uint met = kNoRow;
#ifdef DVE_TRANSPORT
        IntersectLights(origin,direction,nearest,met);
#else
        [loop] for (uint k = 0u; k < FrameRow(3u).w; ++k) { const float t = MeetLamp(LoadLamp(k), origin, direction); if (t < nearest) { nearest = t; met = k; } }
#endif
        if (met != kNoRow) {
            const Lamp l = LoadLamp(met);
            const float c = -dot(l.normal, direction);
            if (l.both || c > 0.0F) {
                float share = 1.0F;
                if (!delta) {
                    const float3 way = origin + direction * nearest - before;
                    share = depth == 0u && noFirstLamp ? 0.0F : Balanced(density, gBudget.x * l.chance * dot(way, way) / (l.area * max(abs(c), 1.0e-7F)));
                }
                sum += carried * l.light * share;
            }
            break;
        }
        if (hit.instance == kNoInstance) {
#ifdef DVE_TRANSPORT
            // An environment sample has a direction and no surface normal.
            if (depth==1 && !delta) w.endpoint=direction;
#endif
            sum += carried * SkyLight(direction);
            break;
        }
        ScenePoint p = LoadScenePoint(hit, origin, direction);
#ifdef DVE_TRANSPORT
        if (depth == 1 && !Refracts(p.material) && p.material.blend == kBlendOpaque && p.material.roughness >= 0.4F) {
            w.endpoint=p.position;
            w.otherNormal=p.geometric;
            w.secondary=p.surface;
        }
#else
        if (first) {
            if (abs(hit.t - start.distance) <= max(2.0e-3F, start.distance * 2.0e-3F)) {
                p.material.baseColor = start.baseColor; p.material.metallic = start.metallic; p.material.roughness = start.roughness;
                p.normal = start.normal;
            }
            first = false;
        }
#endif
        const SurfacePoint m = p.material;
        if (inside[0] != kNoRow) carried *= Absorbed(LoadSurface(inside[0]), hit.t);
        const float opacity = saturate(m.opacity);
        const float facing = dot(p.geometric, direction);
        if ((m.blend == kBlendMasked && opacity < m.cutoff) || (m.blend == kBlendTranslucent && !Refracts(m) && ((p.rectangle && facing > 0.0F) || rng.Next() >= opacity))) {
            origin = Leave(p.position, p.geometric, direction);
#ifdef DVE_TRANSPORT
            w.live=1;
#endif
            continue;
        }
        const float3 n = dot(p.normal, direction) > 0.0F ? -p.normal : p.normal, view = -direction;
        const bool leaving = Refracts(m) && facing > 0.0F;
        const float before0 = inside[0] != kNoRow ? LoadSurface(inside[0]).layers.baseIor : 1.0F;
        const float ni = leaving ? m.layers.baseIor : before0;
        const float nt = leaving ? (inside[1] != kNoRow ? LoadSurface(inside[1]).layers.baseIor : 1.0F) : m.layers.baseIor;
        if (leaving && inside[0] == kNoRow) carried *= Absorbed(m, hit.t);
        float3 glow = m.model == kModelUnlit ? m.baseColor : Emitted(m);
        if (any(glow > 0.0F) && !delta && m.model != kModelUnlit && m.blend == kBlendOpaque) {
            // The chance that the lamp sampler would have picked this very point
            const uint at = SurfaceRow(p.surface);
            const float3 flat3 = FrameFloat(at + 1u).rgb + (m.model == kModelEmissive ? FrameFloat(at).rgb : 0.0F.xxx);
            const float3 way = p.position - before;
            const float c = abs(facing), chance = Luminance3(flat3) * kPi * (p.rectangle ? 1.0F : 2.0F) / max(FrameFloat(5u).y, 1.0e-20F) * dot(way, way) / max(c, 1.0e-7F);
            glow *= depth == 0u && noFirstLamp ? 0.0F : Balanced(density, gBudget.x * chance);
        }
        sum += carried * glow;
        if (m.model == kModelEmissive || m.model == kModelUnlit) break;
        const bool goesOn = depth < bounces;
        const DirectLobes lamps = LampLight(p.position, n, p.geometric, view, m, rng, goesOn, ni, nt);
        float3 lit = lamps.diffuse + lamps.specular;
#ifdef DVE_TRANSPORT
        float3 directDiffuse=lamps.diffuse;
#endif
        if (gSun.w > 0.5F) {
            const Scattered s = EvaluateSurface(m, n, view, gSun.xyz, ni, nt);
            if (any(s.diffuse + s.specular > 0.0F)) {
                float3 visibility;
#ifdef DVE_TRANSPORT
                if (sameRay && secondPath && m.blend==kBlendOpaque) visibility=cameraSun;
                else
#endif
                {
                    visibility=LightThrough(Leave(p.position,p.geometric,gSun.xyz),gSun.xyz,gIndirect.w);
#ifdef DVE_TRANSPORT
                    if (sameRay) cameraSun=visibility;
#endif
                }
                lit+=(s.diffuse+s.specular)*gSunLight.rgb*kPi*visibility*CloudsLeave(p.position);
#ifdef DVE_TRANSPORT
                if (Filtering() && !depth) directDiffuse+=s.diffuse*gSunLight.rgb*kPi*visibility*CloudsLeave(p.position);
#endif
            }
        }
        sum += carried * lit;
#ifdef DVE_TRANSPORT
        if (Filtering() && firstContact && m.blend==kBlendOpaque && !Refracts(m)) {
            primaryDiffuse=directDiffuse;
            primaryTotal=sum;
            if (!secondPath) {
                receiverPos=p.position; receiverNormal=n; filterInstance=hit.instance;
                filterSurface=p.surface; filterRoughness=saturate(m.roughness);
                uint4 key=uint4(round(saturate(float4(m.baseColor,m.roughness))*255.F));
                filterTint=key.x|(key.y<<8)|(key.z<<16)|(key.w<<24);
            }
        }
        if (depth == 0 && m.blend == kBlendOpaque && !Refracts(m) && m.roughness >= 0.4F && m.metallic < 0.1F) {
            // Only the first unmasked camera hit can use the shared GI.
            if (stopAtDirect && sameRay) { MotionCount(10); break; }
            w.direct=sum; w.receiver=p.position; w.normal=n; w.surface=p.surface;
            w.centerHit=sameRay;
            uint4 tint=uint4(round(saturate(float4(m.baseColor,m.roughness))*255.0F));
            w.tint=tint.x | (tint.y<<8) | (tint.z<<16) | (tint.w<<24);
            if (Enabled(64) && gRun.z==1 && gRun.y>=2 && ((w.id+gRun.y)&3)!=0) {
                uint ref=gData[Slot(p.position,1)].x;
                if (ref<Pixels() && Matches(Record(ref,1),w,0.065F)) {
                    sum+=carried*asfloat(gData[Record(ref,1)+5].xyz);
                    w.cached=1;
                    Count(8);
                    break;
                }
            }
        }
#endif
        if (!goesOn) break;
        const float r0 = rng.Next(), r1 = rng.Next(), r2 = rng.Next(), r3 = rng.Next();
        const Bounce b = SampleSurface(m, n, view, ni, nt, r0, r1, r2, r3);
        if (!b.valid) break;
        const float sides = dot(p.geometric, view) * dot(p.geometric, b.direction);
        if (b.transmitted ? sides >= 0.0F : sides <= 0.0F) break;
#ifdef DVE_TRANSPORT
        if (Filtering() && !depth && !Enabled(8192)) primaryShare=saturate(b.diffuseShare);
#endif
        carried *= b.weight;
        if (b.transmitted) {
            if (leaving) { inside[0] = inside[1]; inside[1] = kNoRow; within[0] = within[1]; within[1] = kNoInstance; }
            else { inside[1] = inside[0]; inside[0] = p.surface; within[1] = within[0]; within[0] = hit.instance; }
            scale *= nt * nt / (ni * ni);
        }
        before = p.position; density = b.density; delta = b.delta; direction = b.direction;
        origin = Leave(p.position, p.geometric, direction);
        reach = gIndirect.y;
        ++depth;
#ifdef DVE_TRANSPORT
        if (Enabled(512) && depth >= 2u) {
#else
        if (gBudget.w > 0.5F && depth >= 3u) {
#endif
            const float stays = clamp(Highest(carried) * scale, 0.05F, 0.95F);
            if (rng.Next() >= stays) {
#ifdef DVE_TRANSPORT
                Count(9);
#endif
                break;
            }
            carried /= stays;
        }
        if (Highest(carried) <= 0.0F) break;
