// Cache immutable inputs by value. Never keep host pointers, including
// pointers to animated geometry or RGBA data, beyond the synchronous call.
struct Layout {
    std::vector<std::uint8_t> bytes;

    bool matches(const api::Frame& f,bool write=false) {
        std::size_t pos=0;
        bool equal=true;
        const auto append=[&](const auto* p,std::size_t n=1) {
            const auto size=n*sizeof(*p);
            if (!size) return;
            const auto* s=reinterpret_cast<const std::uint8_t*>(p);
            if (write) bytes.insert(bytes.end(),s,s+size);
            else if (equal && (size>bytes.size()-pos || std::memcmp(bytes.data()+pos,p,size))) equal=false;
            pos+=size;
        };
        append(&f.width); append(&f.height); append(&f.cpu); append(&f.denoise);
        append(&f.film.passes); append(&f.film.transparent);
        append(&f.film.mistStart); append(&f.film.mistDepth);
        const bool crypto=(f.film.passes & api::Mattes)!=0;
        const auto label=[&](const char* s){ append(s,std::strlen(s)+1); };
        label(f.film.catcher ? f.film.catcher : "");
        append(&f.samples); append(&f.bounces); append(&f.sky); append(&f.sunAngle);
        const auto& t=f.transport;
        append(&t.diffuse); append(&t.glossy); append(&t.transmission);
        append(&t.volume); append(&t.transparent); append(&t.seed);
        append(&t.minSamples); append(&t.threshold); append(&t.adaptive);
        append(&t.clampDirect); append(&t.clampIndirect); append(&t.seconds);
        append(&t.reflective); append(&t.refractive); append(&t.lightTree);
        append(&f.sun); append(&f.irradiance);
        append(&f.clouds.base); append(&f.clouds.height); append(&f.clouds.threshold);
        append(&f.clouds.steps); append(&f.clouds.scale); append(&f.clouds.density);
        append(&f.lightCount);
        for (int i=0;i<f.lightCount;++i) append(&f.lights[i].kind);
        append(&f.instanceCount);
        for (int i=0;i<f.instanceCount;++i) {
            append(&f.instances[i].mesh);
            if (crypto || (f.film.passes & api::Data)) append(&f.instances[i].id);
            if (crypto || f.film.catcher) label(f.film.objectNames ? f.film.objectNames[i] : "");
        }
        append(&f.meshCount);
        for (int i=0;i<f.meshCount;++i) {
            const auto& m=f.meshes[i];
            append(&m.vertexCount); append(&m.triangleCount); append(&m.materialCount);
            // Flat versus smooth shading changes the mesh attribute layout.
            const bool smooth=std::all_of(m.vertices,m.vertices+m.vertexCount,[](const api::Vertex& v) {
                return len_squared(vec(v.normal)) > 1.e-10f;
            });
            append(&smooth);
            append(m.materials,m.materialCount);
            if (crypto) for (int j=0;j<m.materialCount;++j) label(m.materialNames ? m.materialNames[j] : "");
            append(m.indices,3*m.triangleCount); append(m.shaders,m.triangleCount);
            append(&m.imageCount);
            const bool hasCorners=m.corners!=nullptr;
            append(&hasCorners);
            if (hasCorners) append(m.corners,3*m.triangleCount);
            for(int j=0;j<m.imageCount;++j) {
                const auto& im=m.images[j];
                append(&im.width); append(&im.height);
                append(im.rgba,std::size_t(im.width)*im.height*4);
            }
        }
        return equal && pos==bytes.size();
    }
};

SessionParams settings(const api::Frame& f) {
    static const bool initialized = [] { path_init(); return true; }();
    (void)initialized;
    SessionParams params;
    params.background = true;
    params.use_auto_tile = false;
    params.samples = f.samples;
    params.time_limit = f.transport.seconds;
    const auto type = f.cpu ? DEVICE_CPU : DEVICE_ONEAPI;
    const auto devices = Device::available_devices(DEVICE_MASK(type));
    auto found = std::find_if(devices.begin(),devices.end(),[](const DeviceInfo& d) {
        return d.description.find("B580") != std::string::npos;
    });
    if (devices.empty()) throw std::runtime_error(f.cpu ? "No Cycles CPU" : "No Cycles oneAPI GPU");
    params.device = found==devices.end() ? devices.front() : *found;
    params.denoise_device = params.device;
    params.headless = true;
    return params;
}

void syncCamera(Scene& scene,const api::Frame& f) {
    auto* camera = scene.camera;
    camera->set_full_width(f.width);
    camera->set_full_height(f.height);
    camera->set_nearclip(f.nearClip);
    camera->set_farclip(f.clouds.density>0 ? std::max(f.farClip,70000.f) : f.farClip);
    const auto forward = normalize(vec(f.target)-vec(f.eye));
    const auto right = normalize(cross(forward,vec(f.up)));
    if (len_squared(right)<.5f) throw std::runtime_error("Degenerate Cycles camera");
    camera->set_matrix(basis(right,cross(right,forward),forward,vec(f.eye)));
    camera->set_fov(f.width >= f.height ? f.fov :
        2.f*std::atan(std::tan(.5f*f.fov)*float(f.width)/f.height));
    // DVE always specifies the vertical field of view, even on portrait frames.
    const auto& lens=f.lens;
    const float sensor=lens.sensorHeightMm*.001f;
    const float focal=sensor/(2.f*std::tan(.5f*f.fov));
    camera->set_sensorheight(sensor);
    camera->set_sensorwidth(sensor*float(f.width)/float(f.height));
    camera->set_aperturesize(lens.fStop>0 ? focal/(2.f*lens.fStop) : 0.f);
    camera->set_focaldistance(lens.focusMetres);
    camera->set_blades(static_cast<unsigned>(lens.blades));
    camera->set_bladesrotation(lens.rotationDegrees*(M_PI_F/180.f));
    camera->set_aperture_ratio(lens.ratio);
    camera->compute_auto_viewplane();
    camera->need_device_update=true;
    camera->need_flags_update=true;
}

struct State {
    Layout layout;
    FilmKey sceneKey;
    uint64_t lastFrameKey=0;
    SessionParams params;
    Session session;
    Output* result;
    std::vector<Mesh*> meshes;
    std::vector<Object*> objects,lamps;
    std::vector<std::vector<api::Vertex>> vertices;
    std::vector<api::Light> previousLights;
    Object* clouds=nullptr;

    explicit State(const api::Frame& f) : params(settings(f)),session(params,SceneParams{}) {
        layout.matches(f,true);
        if (f.film.path || f.film.prepareOnly || f.film.frameNumber==0) {
            sceneKey.add(layout.bytes.data(),layout.bytes.size());
            const auto* tracking=std::getenv("DVE_CYCLES_VOLUME_TRACKING");
            const bool track=tracking && !std::strcmp(tracking,"1");
            sceneKey.add(&track);
        }
        auto output=make_unique<Output>();
        result=output.get();
        session.set_output_driver(std::move(output));
        Scene& scene=*session.scene;
        const auto& t=f.transport;
        auto& integrator=*scene.integrator;
        integrator.set_max_bounce(f.bounces);
        integrator.set_max_diffuse_bounce(t.diffuse);
        integrator.set_max_glossy_bounce(t.glossy);
        integrator.set_max_transmission_bounce(t.transmission);
        integrator.set_max_volume_bounce(t.volume);
        integrator.set_transparent_max_bounce(t.transparent);
        integrator.set_use_adaptive_sampling(t.adaptive);
        integrator.set_adaptive_min_samples(t.minSamples);
        integrator.set_adaptive_threshold(t.threshold);
        integrator.set_seed(t.seed);
        integrator.set_sample_clamp_direct(t.clampDirect);
        integrator.set_sample_clamp_indirect(t.clampIndirect);
        integrator.set_caustics_reflective(t.reflective);
        integrator.set_caustics_refractive(t.refractive);
        integrator.set_use_light_tree(t.lightTree);
        scene.integrator->set_use_denoise(f.denoise);
        scene.integrator->set_denoiser_type(DENOISER_OPENIMAGEDENOISE);
        scene.integrator->set_denoise_use_gpu(!f.cpu);
        auto world = make_unique<ShaderGraph>();
        auto* bg = world->create_node<BackgroundNode>();
        bg->set_color(vec(f.sky));
        bg->set_strength(1.f);
        surface(scene,scene.default_background,std::move(world),bg,"Background");
        if (len_squared(vec(f.irradiance))>0.f || f.lightCount) {
            auto graph=make_unique<ShaderGraph>();
            auto* emit=graph->create_node<EmissionNode>();
            emit->set_color(one_float3());
            emit->set_strength(1.f);
            auto* shader=scene.create_node<Shader>();
            surface(scene,shader,std::move(graph),emit,"Emission");
            if (len_squared(vec(f.irradiance))>0.f) {
                auto* light=scene.create_node<SunLight>();
                light->set_strength(vec(f.irradiance));
                light->set_angle(f.sunAngle);
                auto* sun=attachLight(scene,light,shader);
                sun->set_tfm(aimed(vec(f.sun),zero_float3()));
                if (f.film.passes & api::Groups) sun->set_lightgroup(ustring("Sun"));
            }
            for(int i=0;i<f.lightCount;++i) {
                Light* light=nullptr;
                switch (f.lights[i].kind) {
                    case api::Kind::Spot: light=scene.create_node<SpotLight>(); break;
                    case api::Kind::Point: light=scene.create_node<PointLight>(); break;
                    default: light=scene.create_node<AreaLight>(); break;
                }
                lamps.push_back(attachLight(scene,light,shader));
                if (f.film.passes & api::Groups) lamps.back()->set_lightgroup(ustring("Local"));
            }
        }
        for(int i=0;i<f.meshCount;++i) {
            const auto& m=f.meshes[i];
            meshes.push_back(geometry(scene,m,i,(f.film.passes & api::Mattes) ? &result->materials : nullptr,
                                      (f.film.passes & api::MaterialAOVs)!=0));
            vertices.emplace_back(m.vertices,m.vertices+m.vertexCount);
        }
        bool foundCatcher=false;
        for(int i=0;i<f.instanceCount;++i) {
            auto* object=scene.create_node<Object>();
            object->set_geometry(meshes.at(f.instances[i].mesh));
            if (f.film.passes & api::Mattes) {
                std::string name=f.film.objectNames ? f.film.objectNames[i] : "";
                if (name.empty()) name="Object";
                const auto id=f.instances[i].id;
                name+="."+std::to_string(id ? id : i+1);
                if (!result->objects.names.insert(name).second) {
                    name+="."+std::to_string(i);
                    result->objects.names.insert(name);
                }
                object->name=ustring(name);
            }
            if (f.film.passes & api::Data) object->set_pass_id(i+1);
            if (f.film.passes & api::Groups) object->set_lightgroup(ustring("Emission"));
            if (f.film.catcher && f.film.objectNames && !std::strcmp(f.film.objectNames[i],f.film.catcher)) {
                object->set_is_shadow_catcher(true);
                foundCatcher=true;
            }
            objects.push_back(object);
        }
        if (f.film.catcher && !foundCatcher)
            throw std::runtime_error(std::string("No Cycles shadow catcher named ")+f.film.catcher);
        clouds=makeClouds(scene,f.clouds);
        result->configure(scene,f);
    }

    bool haveFrame=false;
    void sync(const api::Frame& f,api::Stats& stats) {
        auto& scene=*session.scene;
        const auto previous=scene.camera->get_matrix();
        const float previousFov=scene.camera->get_fov();
        syncCamera(scene,f);
        const bool motion=(f.film.passes & api::Data)!=0;
        result->previousSpace.clear();
        // Cycles compares the neighbouring focal angles even with identical
        // transforms. Its defaults would create a spurious zoom on frame one.
        scene.camera->set_fov_pre(haveFrame ? previousFov : scene.camera->get_fov());
        scene.camera->set_fov_post(scene.camera->get_fov());
        if (motion && haveFrame) {
            array<Transform> steps(3);
            steps[0]=previous;
            steps[1]=steps[2]=scene.camera->get_matrix();
            scene.camera->set_motion(steps);
        }
        for(int i=0;i<f.meshCount;++i) {
            const auto& m=f.meshes[i];
            if (!std::memcmp(vertices[i].data(),m.vertices,sizeof(api::Vertex)*m.vertexCount)) continue;
            auto* mesh=meshes[i];
            auto* position=mesh->get_position_for_write();
            auto* normals=mesh->attributes.find(ATTR_STD_VERTEX_NORMAL);
            if (normals) {
                mesh->attributes.remove(ATTR_STD_VERTEX_NORMAL);
                normals=mesh->attributes.add(ATTR_STD_VERTEX_NORMAL);
            }
            auto* normal=normals ? normals->data_for_write<packed_normal>() : nullptr;
            for (int j=0;j<m.vertexCount;++j) {
                position[j]=vec(m.vertices[j].position);
                if (normal) normal[j]=packed_normal(safe_normalize(vec(m.vertices[j].normal)));
            }
            mesh->tag_position_modified();
            mesh->tag_update(&scene,false);
            std::copy_n(m.vertices,m.vertexCount,vertices[i].begin());
            ++stats.deformed;
        }
        for (int i=0;i<f.instanceCount;++i) {
            const auto& p=f.instances[i];
            // Compare the actual transform. Instance has ABI padding before its
            // 64-bit ID that can differ across calls even for stationary objects.
            const auto current=basis(vec(p.right),vec(p.up),vec(p.forward),vec(p.position));
            const auto old=objects[i]->get_tfm();
            if (haveFrame && old==current) continue;
            if (motion && haveFrame) result->previousSpace[i+1]=old*transform_inverse(current);
            objects[i]->set_tfm(current);
            objects[i]->tag_update(&scene);
            ++stats.moved;
        }
        haveFrame=true;
        for (int i=0;i<f.lightCount;++i) {
            const auto& l=f.lights[i];
            if (previousLights.empty() || std::memcmp(&previousLights[i],&l,sizeof(l)))
                syncLight(scene,lamps[i],l);
        }
        if (f.lightCount) previousLights.assign(f.lights,f.lights+f.lightCount);
        if (clouds) {
            const auto& c=f.clouds;
            clouds->set_tfm(transform_translate(c.offset,c.base+c.height*.5f,0));
            clouds->tag_update(&scene);
        }
    }

    void render(const api::Frame& f,float* rgba,api::Stats& stats) {
        // Calls are serialized per renderer. wait() finishes the previous
        // frame before we change any scene nodes or redirect readback.
        sync(f,stats);
        if (f.film.path || f.film.prepareOnly) {
            auto key=sceneKey;
            key.frame(f);
            const auto current=key.bits;
            if (f.film.passes & api::Data) key.add(&lastFrameKey);
            lastFrameKey=current;
            result->key="cycles-5.3-film-v6-"+std::to_string(key.bits);
            if (f.film.prepareOnly) return;
            if (result->restore(f,rgba)) {
                stats.restored=1;
                return;
            }
        }
        result->data=rgba;
        result->ready=false;
        result->error=nullptr;
        result->exporting=f.film.path!=nullptr;
        result->fullFloat=f.film.fullFloat;
        BufferParams buffer;
        buffer.width=buffer.full_width=f.width;
        buffer.height=buffer.full_height=f.height;
        session.reset(params,buffer);
        session.start();
        session.wait();
        result->data=nullptr;
        if (session.progress.get_error()) throw std::runtime_error(session.progress.get_error_message());
        if (result->error) std::rethrow_exception(result->error);
        if (!result->ready) throw std::runtime_error("Cycles returned no Combined pass");
        if (result->exporting) {
            result->addRigidMotion(*session.scene->camera);
            result->save(f);
        }
    }
};
