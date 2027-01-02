    // In the single-sample opaque DXR pass the coverage lane is otherwise
    // one. Store the reflected share of each linear channel and a roughness
    // class as a finite, exactly representable positive half above one.
    if (frame.finishTone.x>.5 && s.base.a==1 && all(frame.jitter.xy==0) && a.detail.w==0 && !meter) {
        float3 reflected=glossy*frame.reserved[1].x*frame.reserved[1].w;
        if(holds(PART_EFFECTS) && frame.fog.w>0)
            reflected*=exp(-frame.fog.w*(parallel ? max(0.,axialDepth) : length(i.position-frame.eyeTime.xyz)));
        uint3 share=uint3(round(saturate(reflected/max(light,1.e-7))*15));
        uint group=s.rough<.16 ? 0u : s.rough<.42 ? 1u : 2u;
        o.hdr.a=f16tof32(0x4000u+(group<<12)+(share.x<<8)+(share.y<<4)+share.z);
    }
