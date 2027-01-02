// Included by the standalone plugin, inside its private namespace.
// Keep EXR dependencies and all storage owned by the Cycles DLL.
namespace exr = OPENEXR_IMF_NAMESPACE;

// Non-cryptographic cache key for deterministic resume. The scene layout is
// copied by value already. Include animated inputs, but never DLL pointers,
// instance padding, filenames or display-only settings.
struct FilmKey {
    uint64_t bits=14695981039346656037ULL;
    template<class T>
    void add(const T* p,size_t count=1) {
        const auto* bytes=reinterpret_cast<const unsigned char*>(p);
        for (size_t i=0;i<count*sizeof(T);++i)
            bits=(bits^bytes[i])*1099511628211ULL;
    }

    void frame(const api::Frame& f) {
        add(&f.film.fullFloat);
        add(&f.film.frameNumber);
        add(&f.eye); add(&f.target); add(&f.up);
        add(&f.fov); add(&f.nearClip); add(&f.farClip); add(&f.lens);
        add(&f.clouds.offset);
        add(&f.particleCount);
        add(f.particles,f.particleCount);
        if (f.gas.cells) add(f.gas.cells,size_t(f.gas.x)*f.gas.y*f.gas.z);
        add(f.lights,f.lightCount);
        for (int i=0;i<f.meshCount;++i) add(f.meshes[i].vertices,f.meshes[i].vertexCount);
        for (int i=0;i<f.instanceCount;++i) {
            const auto& p=f.instances[i];
            add(&p.right); add(&p.up); add(&p.forward); add(&p.position);
        }
    }
};

struct FilmPass {
    std::string name, channels;
    bool precise;
    std::vector<float> values;
    std::vector<IMATH_NAMESPACE::half> halves;
};

// Cycles uses the same identifier for its kernel and the standard EXR manifest.
struct MatteManifest {
    std::string layer;
    std::set<std::string> names;

    static std::string hash(const std::string& s) {
        char hex[9]{};
        std::snprintf(hex,sizeof(hex),"%08x",util_murmur_hash3(s.c_str(),s.size(),0));
        return hex;
    }

    void insert(exr::Header& header) const {
        const auto key="cryptomatte/"+hash(layer).substr(0,7)+"/";
        std::string json="{";
        for (const auto& name:names) {
            if (json.size()>1) json+=',';
            json+='"';
            for (unsigned char c:name) {
                if (c=='"' || c=='\\') json+='\\';
                if (c<32) {
                    char code[7]{};
                    std::snprintf(code,sizeof(code),"\\u%04x",unsigned(c));
                    json+=code;
                } else json+=char(c);
            }
            json+="\":\""+hash(name)+"\"";
        }
        header.insert(key+"name",exr::StringAttribute(layer));
        header.insert(key+"hash",exr::StringAttribute("MurmurHash3_32"));
        header.insert(key+"conversion",exr::StringAttribute("uint32_to_float32"));
        header.insert(key+"manifest",exr::StringAttribute(json+"}"));
    }
};

struct Output final : OutputDriver {
    float* data=nullptr;
    bool ready=false;
    std::exception_ptr error;
    std::vector<FilmPass> passes;
    MatteManifest objects{"ViewLayer.CryptoObject",{}};
    MatteManifest materials{"ViewLayer.CryptoMaterial",{}};
    bool exporting=false, fullFloat=false;
    std::map<int,Transform> previousSpace;

    void configure(Scene& scene,const api::Frame& f) {
        const auto& film=f.film;
        scene.background->set_transparent(film.transparent);
        scene.film->set_mist_start(film.mistStart);
        scene.film->set_mist_depth(film.mistDepth);
        const auto add=[&](PassType type,const char* name,const char* channels,bool precise=false) {
            auto* pass=scene.create_node<Pass>();
            pass->set_type(type);
            pass->set_name(ustring(name));
            // Keep the linear lighting components unfiltered, even with OIDN.
            if (std::strcmp(name,"Combined")!=0) pass->set_mode(PassMode::NOISY);
            passes.push_back({name,channels,precise,{},{}});
            return pass;
        };
        add(PASS_COMBINED,"Combined","RGBA");
        if (film.passes & api::Data) {
            add(PASS_DEPTH,"Depth","Z",true);
            add(PASS_MIST,"Mist","Z");
            add(PASS_NORMAL,"Normal","XYZ");
            add(PASS_POSITION,"Position","XYZ",true);
            add(PASS_UV,"UV","UVA");
            // Cycles disables motion vectors while integrating a shutter.
            if (f.shutter.angle==0) add(PASS_MOTION,"Vector","XYZW",true);
            add(PASS_OBJECT_ID,"IndexOB","X",true);
            add(PASS_ROUGHNESS,"Roughness","V");
        }
        if (film.passes & api::Lighting) {
            add(PASS_DIFFUSE_DIRECT,"DiffDir","RGB");
            add(PASS_DIFFUSE_INDIRECT,"DiffInd","RGB");
            add(PASS_DIFFUSE_COLOR,"DiffCol","RGB");
            add(PASS_GLOSSY_DIRECT,"GlossDir","RGB");
            add(PASS_GLOSSY_INDIRECT,"GlossInd","RGB");
            add(PASS_GLOSSY_COLOR,"GlossCol","RGB");
            add(PASS_TRANSMISSION_DIRECT,"TransDir","RGB");
            add(PASS_TRANSMISSION_INDIRECT,"TransInd","RGB");
            add(PASS_TRANSMISSION_COLOR,"TransCol","RGB");
            add(PASS_VOLUME_DIRECT,"VolumeDir","RGB");
            add(PASS_VOLUME_INDIRECT,"VolumeInd","RGB");
            add(PASS_EMISSION,"Emit","RGB");
            add(PASS_BACKGROUND,"Env","RGB");
            add(PASS_AO,"AO","RGB");
        }
        if (f.denoise && (film.passes & (api::Denoising|api::Groups)))
            add(PASS_COMBINED,"Noisy Image","RGBA");
        if (film.passes & api::Groups) {
            scene.background->set_lightgroup(ustring("World"));
            for (const char* group:{"Sun","World","Local","Emission"}) {
                auto* pass=add(PASS_COMBINED,(std::string("Combined_")+group).c_str(),"RGB");
                pass->set_lightgroup(ustring(group));
            }
        }
        if (film.passes & api::MaterialAOVs) {
            add(PASS_AOV_COLOR,"Base Color","RGBA");
            add(PASS_AOV_VALUE,"Metallic","V");
            add(PASS_AOV_VALUE,"Transmission","V");
        }
        if (film.catcher) {
            scene.film->set_use_approximate_shadow_catcher(false);
            add(PASS_SHADOW_CATCHER,"Shadow Catcher","RGB");
            add(PASS_SHADOW_CATCHER_MATTE,"Shadow Catcher Matte","RGBA");
        }
        if (film.passes & api::Denoising) {
            add(PASS_DENOISING_ALBEDO,"Denoising Albedo","RGB");
            add(PASS_DENOISING_NORMAL,"Denoising Normal","XYZ");
            add(PASS_DENOISING_DEPTH,"Denoising Depth","Z",true);
        }
        if (film.passes & api::Mattes) {
            scene.film->set_cryptomatte_passes(CryptomatteType(CRYPT_OBJECT|CRYPT_MATERIAL));
            // Three RGBA layers per category, two ID/coverage pairs per layer.
            scene.film->set_cryptomatte_depth(3);
            for (const char* prefix:{"CryptoObject","CryptoMaterial"})
                for (int i=0;i<3;++i)
                    add(PASS_CRYPTOMATTE,(std::string(prefix)+"0"+std::to_string(i)).c_str(),"rgba",true);
        }
    }

    // No exception may escape the Cycles worker thread. The caller checks
    // both the SDK status and the transfer before publishing a frame.
    void write_render_tile(const Tile& tile) override {
        try {
            if (tile.size!=tile.full_size) throw std::runtime_error("Cycles film requires a complete frame");
            const size_t width=tile.size.x, height=tile.size.y;
            std::vector<float> scratch;
            for (auto& p:passes) {
                const bool combined=&p==passes.data();
                if (!combined && !exporting) break;
                const auto n=p.channels.size(), row=width*n;
                // Precision may change while reusing the same camera and scene.
                if (fullFloat || p.precise) decltype(p.halves){}.swap(p.halves);
                else decltype(p.values){}.swap(p.values);
                if (!combined) scratch.resize(height*row);
                float* pixels=combined ? data : scratch.data();
                if (!tile.get_pass_pixels(p.name,int(n),pixels))
                    throw std::runtime_error("Cycles returned no "+p.name+" pass");
                if (!exporting) continue;
                // Cycles films start at the bottom. EXR uses top-left display coordinates.
                if (fullFloat || p.precise) {
                    p.values.resize(height*row);
                    for (size_t y=0;y<height;++y)
                        std::copy_n(pixels+(height-1-y)*row,row,p.values.data()+y*row);
                } else {
                    p.halves.resize(height*row);
                    for (size_t y=0;y<height;++y)
                        std::transform(pixels+(height-1-y)*row,pixels+(height-y)*row,p.halves.data()+y*row,
                            [](float v){return IMATH_NAMESPACE::half(std::clamp(v,-65504.f,65504.f));});
                }
            }
            ready=true;
        } catch (...) {
            error=std::current_exception();
        }
    }

    // Embree CPU and oneAPI sample instance motion at different times
    // when the shutter is disabled. Keep the traced pose unchanged. The
    // unfiltered Position and IndexOB come from the same primary sample.
    // Static pixels retain native Cycles camera motion, moving instances
    // also carry the displacement of the hit in the previous camera.
    void addRigidMotion(const Camera& camera) {
        if (previousSpace.empty()) return;
        const auto pixels=[&](const char* name) -> std::vector<float>& {
            for (auto& p:passes) if (p.name==name) return p.values;
            throw std::runtime_error("Missing film motion input");
        };
        const auto& objects=pixels("IndexOB");
        const auto& positions=pixels("Position");
        auto& velocity=pixels("Vector");
        const auto& previous=camera.kernel_camera.perspective_pre;
        for (size_t i=0;i<objects.size();++i) {
            auto found=previousSpace.find(int(objects[i]));
            if (found==previousSpace.end()) continue;
            const float3 point=make_float3(positions[3*i],positions[3*i+1],positions[3*i+2]);
            const auto old=transform_point(&found->second,point);
            const auto delta=transform_perspective(&previous,old)-transform_perspective(&camera.worldtoraster,point);
            if (std::isfinite(delta.x) && std::isfinite(delta.y)) {
                velocity[4*i]=delta.x;
                velocity[4*i+1]=delta.y;
            }
        }
    }

    std::string key;
    bool restore(const api::Frame& f,float* rgba) const {
        if (!f.film.resume || !f.film.path ||
            !std::filesystem::is_regular_file(std::filesystem::u8path(f.film.path))) return false;
        try {
            exr::InputFile file(f.film.path);
            const auto& header=file.header();
            const auto* attr=header.findTypedAttribute<exr::StringAttribute>("dve:filmKey");
            if (!attr || attr->value()!=key || !file.isComplete()) return false;
            const auto& window=header.dataWindow();
            if (window.min.x!=0 || window.min.y!=0 ||
                window.max.x!=f.width-1 || window.max.y!=f.height-1) return false;
            for (const auto& pass:passes) {
                const auto type=(f.film.fullFloat || pass.precise) ? exr::FLOAT : exr::HALF;
                for (char component:pass.channels) {
                    const auto name="ViewLayer."+pass.name+"."+component;
                    const auto* channel=header.channels().findChannel(name);
                    if (!channel || channel->type!=type || channel->xSampling!=1 || channel->ySampling!=1)
                        return false;
                }
            }
            // Reconstruct the preview too. Reading the scanlines catches
            // incomplete compressed data even with a complete offset table.
            exr::FrameBuffer buffer;
            const size_t stride=4*sizeof(float);
            for (size_t i=0;i<4;++i) {
                const auto name=std::string("ViewLayer.Combined.")+"RGBA"[i];
                buffer.insert(name,exr::Slice(exr::FLOAT,reinterpret_cast<char*>(rgba+i),stride,stride*f.width));
            }
            file.setFrameBuffer(buffer);
            file.readPixels(0,f.height-1);
            const size_t row=4*f.width;
            for (int i=0;i<f.height/2;++i)
                std::swap_ranges(rgba+row*i,rgba+row*(i+1),rgba+row*(f.height-i-1));
            return true;
        } catch (const std::exception&) {
            // Missing, truncated and incompatible files all need a new render.
            return false;
        }
    }

    void save(const api::Frame& f) {
        namespace fs=std::filesystem;
        const auto& film=f.film;
        exr::Header header(f.width,f.height);
        header.compression()=exr::ZIP_COMPRESSION;
        header.insert("dve:filmKey",exr::StringAttribute(key));
        header.insert("dve:frame",exr::IntAttribute(film.frameNumber));
        header.insert("dve:shutterDegrees",exr::FloatAttribute(f.shutter.angle));
        header.insert("dve:rollingFraction",exr::FloatAttribute(f.shutter.rolling));
        header.insert("dve:sampleLimit",exr::IntAttribute(f.samples));
        header.insert("dve:engine",exr::StringAttribute(f.cpu ? "Cycles CPU" : "Cycles oneAPI"));
        header.insert("chromaticities",exr::ChromaticitiesAttribute(exr::Chromaticities()));
        if (film.passes & api::Mattes) {
            objects.insert(header);
            materials.insert(header);
        }
        exr::FrameBuffer buffer;
        for (auto& p:passes) {
            const bool fp32=fullFloat || p.precise;
            const auto type=fp32 ? exr::FLOAT : exr::HALF;
            const size_t bytes=fp32 ? sizeof(float) : sizeof(IMATH_NAMESPACE::half);
            auto* ptr=fp32 ? reinterpret_cast<char*>(p.values.data()) : reinterpret_cast<char*>(p.halves.data());
            const size_t stride=p.channels.size()*bytes;
            for (size_t c=0;c<p.channels.size();++c) {
                const auto channel="ViewLayer."+p.name+"."+p.channels[c];
                header.channels().insert(channel,exr::Channel(type));
                buffer.insert(channel,exr::Slice(type,ptr+c*bytes,stride,stride*f.width));
            }
        }
        const fs::path path=fs::u8path(film.path);
        if (path.has_parent_path()) fs::create_directories(path.parent_path());
        auto temporary=path;
        temporary+="."+std::to_string(std::random_device{}())+".tmp";
        try {
            {
                const auto utf8=temporary.u8string();
                exr::OutputFile file(reinterpret_cast<const char*>(utf8.c_str()),header);
                file.setFrameBuffer(buffer);
                file.writePixels(f.height);
            }
            fs::rename(temporary,path);
        } catch (...) {
            std::error_code ignored;
            fs::remove(temporary,ignored);
            throw;
        }
    }
};
