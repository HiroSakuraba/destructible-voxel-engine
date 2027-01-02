// Cycles-side scene translation. Included only by cycles_plugin.cpp.
// Cycles can request pixels after DVE has released its frame snapshot.
class WorldPixels final : public ImageLoader {
    int width_,height_;
    std::vector<float> data_;
public:
    explicit WorldPixels(const api::Panorama& src) : width_(src.width),height_(src.height),
        data_(std::size_t(width_)*height_*3) {
        const auto* bytes=static_cast<const unsigned char*>(src.rgb);
        const auto row=std::size_t(width_)*3;
        for (int y=0;y<height_;++y)
            std::memcpy(data_.data()+y*row,bytes+(height_-1-y)*row*sizeof(float),row*sizeof(float));
    }
    bool load_metadata(ImageMetaData& m,const ImageLoaderParams&,Progress&) override {
        m.width=width_; m.height=height_; m.channels=4; m.type=IMAGE_DATA_TYPE_FLOAT4;
        return true;
    }
    bool load_pixels(const ImageMetaData& m,void* out) override {
        if (m.type!=IMAGE_DATA_TYPE_FLOAT4) return false;
        auto* pixels=static_cast<float*>(out);
        for (std::size_t i=0;i<data_.size()/3;++i) {
            std::copy_n(data_.data()+3*i,3,pixels+4*i);
            pixels[4*i+3]=1.f;
        }
        m.conform_pixels(out);
        return true;
    }
    string name() const override {return "DVE HDR panorama";}
    bool equals(const ImageLoader& other) const override {
        const auto& im=static_cast<const WorldPixels&>(other);
        return width_==im.width_ && height_==im.height_ && data_==im.data_;
    }
};

class Pixels final : public ImageLoader {
    int w_, h_;
    std::vector<std::uint8_t> data_;
public:
    explicit Pixels(const api::Image& im) : w_(im.width),h_(im.height),
        data_(im.rgba,im.rgba+std::size_t(w_)*h_*4) {}
    bool load_metadata(ImageMetaData& m,const ImageLoaderParams&,Progress&) override {
        m.width=w_; m.height=h_; m.channels=4; m.type=IMAGE_DATA_TYPE_BYTE4;
        return true;
    }
    bool load_pixels(const ImageMetaData& m,void* out) override {
        if (m.type!=IMAGE_DATA_TYPE_BYTE4) return false;
        std::memcpy(out,data_.data(),data_.size());
        m.conform_pixels(out);
        return true;
    }
    string name() const override {return "DVE RGBA";}
    bool equals(const ImageLoader& other) const override {
        const auto& p=static_cast<const Pixels&>(other);
        return w_==p.w_ && h_==p.h_ && data_==p.data_;
    }
};

ShaderOutput* mathSocket(ShaderGraph& g,NodeMathType op,ShaderOutput* in,float factor,
                         ShaderOutput* rhs=nullptr) {
    auto* node=g.create_node<MathNode>();
    node->set_math_type(op);
    node->set_value2(factor);
    g.connect(in,node->input("Value1"));
    if (rhs) g.connect(rhs,node->input("Value2"));
    return node->output("Value");
}

void textureGraph(Scene& scene,ShaderGraph& graph,PrincipledBsdfNode* bsdf,
                  const api::Mesh& source,const api::Material& m,bool glass) {
    auto texture=[&](const api::Map& map) {
        auto* uv=graph.create_node<UVMapNode>();
        if (map.uv) uv->set_attribute(ustring("UV1"));
        auto* node=graph.create_node<ImageTextureNode>();
        ImageParams params;
        // Keep packed bytes in RGBA8. Cycles decodes RGB on sampling.
        // The generic sRGB transform instead requests half-float storage.
        params.colorspace=map.srgb ? u_colorspace_scene_linear_srgb : u_colorspace_data;
        params.alpha_type=IMAGE_ALPHA_CHANNEL_PACKED;
        params.extension=map.wrap==1 ? EXTENSION_EXTEND : map.wrap==2 ? EXTENSION_MIRROR : EXTENSION_REPEAT;
        params.interpolation=map.nearest ? INTERPOLATION_CLOSEST : INTERPOLATION_LINEAR;
        node->set_colorspace(params.colorspace);
        node->set_alpha_type(params.alpha_type);
        node->set_extension(params.extension);
        node->set_interpolation(params.interpolation);
        node->handle=scene.image_manager->add_image(make_unique<Pixels>(source.images[map.image]),params);
        graph.connect(uv->output("UV"),node->input("Vector"));
        return node;
    };
    auto color=[&](ImageTextureNode* tex,api::Vec factor,const char* name) {
        auto* mul=graph.create_node<VectorMathNode>();
        mul->set_math_type(NODE_VECTOR_MATH_MULTIPLY);
        mul->set_vector2(vec(factor));
        graph.connect(tex->output("Color"),mul->input("Vector1"));
        graph.connect(mul->output("Vector"),bsdf->input(name));
    };
    auto separate=[&](const api::Map& map) {
        auto* split=graph.create_node<SeparateColorNode>();
        graph.connect(texture(map)->output("Color"),split->input("Color"));
        return split;
    };
    ShaderOutput* alpha=nullptr;
    if (m.base.image>=0) {
        auto* base=texture(m.base);
        if (!glass) color(base,m.color,"Base Color");
        if (m.cutoff>=-1) alpha=base->output("Alpha");
    }
    if (m.cutoff>=-1 && m.opacity.image>=0) {
        auto* mask=separate(m.opacity)->output("Red");
        alpha=alpha ? mathSocket(graph,NODE_MATH_MULTIPLY,alpha,1,mask) : mask;
    }
    if (alpha) {
        alpha=mathSocket(graph,NODE_MATH_MULTIPLY,alpha,m.alpha);
        if (m.cutoff>=0) alpha=mathSocket(graph,NODE_MATH_GREATER_THAN,alpha,m.cutoff-1.e-6f);
        graph.connect(alpha,bsdf->input("Alpha"));
    }
    if (m.emissionMap.image>=0) color(texture(m.emissionMap),m.emission,"Emission Color");
    if (m.orm.image>=0) {
        auto* channels=separate(m.orm);
        graph.connect(mathSocket(graph,NODE_MATH_MULTIPLY,channels->output("Green"),m.roughness),bsdf->input("Roughness"));
        if (!glass) graph.connect(mathSocket(graph,NODE_MATH_MULTIPLY,channels->output("Blue"),m.metallic),bsdf->input("Metallic"));
    }
    if (m.normal.image>=0) {
        auto* normal=graph.create_node<NormalMapNode>();
        normal->set_space(NODE_NORMAL_MAP_TANGENT);
        normal->set_strength(m.normalScale);
        graph.connect(texture(m.normal)->output("Color"),normal->input("Color"));
        graph.connect(normal->output("Normal"),bsdf->input("Normal"));
    }
}

void textureCoordinates(Mesh& mesh,const api::Mesh& source) {
    if (!source.corners) return;
    auto& a=mesh.attributes;
    auto* uv=a.add(ATTR_STD_UV)->data_for_write<float2>();
    auto* uv1=a.add(ustring("UV1"),TypeFloat2,ATTR_ELEMENT_CORNER)->data_for_write<float2>();
    auto* tangent=a.add(ATTR_STD_UV_TANGENT)->data_for_write<packed_float3>();
    auto* sign=a.add(ATTR_STD_UV_TANGENT_SIGN)->data_for_write<float>();
    for (int i=0;i<source.triangleCount*3;++i) {
        const auto& c=source.corners[i];
        uv[i]=make_float2(c.uv[0].u,c.uv[0].v);
        uv1[i]=make_float2(c.uv[1].u,c.uv[1].v);
        const auto n=vec(source.vertices[source.indices[i]].normal);
        const auto t=vec(c.tangent);
        tangent[i]=len_squared(t)>1.e-10f ? normalize(t) :
            safe_normalize(cross(n,std::abs(n.y)<.95f ? make_float3(0,1,0) : make_float3(1,0,0)));
        sign[i]=c.sign<0 ? -1.f : 1.f;
    }
}

Transform aimed(float3 z,float3 p) {
    z=safe_normalize(z);
    if (len_squared(z)<.5f) z=make_float3(0,1,0);
    const auto x=normalize(cross(z,std::abs(z.y)<.95f ? make_float3(0,1,0) : make_float3(1,0,0)));
    return basis(x,cross(z,x),z,p);
}

Object* attachLight(Scene& scene,Light* light,Shader* shader) {
    array<Node*> shaders;
    shaders.push_back_slow(shader);
    light->set_used_shaders(shaders);
    auto* object=scene.create_node<Object>();
    object->set_geometry(light);
    return object;
}

void syncLight(Scene& scene,Object* object,const api::Light& l) {
    auto* light=static_cast<Light*>(object->get_geometry());
    const auto p=vec(l.position),z=-vec(l.direction);
    light->set_strength(vec(l.power));
    if (l.kind==api::Kind::Quad || l.kind==api::Kind::Disc) {
        auto* area=static_cast<AreaLight*>(light);
        const float scale=l.kind==api::Kind::Disc ? 2.f : 1.f;
        area->set_ellipse(l.kind==api::Kind::Disc);
        area->set_sizeu(scale*len(vec(l.u)));
        area->set_sizev(scale*len(vec(l.v)));
        area->set_normalize(false);
        object->set_tfm(basis(normalize(vec(l.u)),normalize(vec(l.v)),normalize(z),p));
    } else {
        static_cast<PointLight*>(light)->set_radius(l.radius);
        if (l.kind==api::Kind::Spot) {
            auto* spot=static_cast<SpotLight*>(light);
            spot->set_angle(l.angle);
            spot->set_smooth(std::max(1.e-5f,l.smooth));
        }
        object->set_tfm(aimed(z,p));
    }
    light->tag_update(&scene);
    object->tag_update(&scene);
}

Object* volumeBox(Scene& scene,Shader* shader,float3 lo,float3 hi) {
    auto* mesh=scene.create_node<Mesh>();
    array<Node*> shaders;
    shaders.push_back_slow(shader);
    mesh->set_used_shaders(shaders);
    mesh->resize_mesh(8,12);
    auto* pos=mesh->get_position_for_write();
    for(int i=0;i<8;++i) pos[i]=make_float3(i&1 ? hi.x:lo.x,i&2 ? hi.y:lo.y,i&4 ? hi.z:lo.z);
    constexpr int faces[]={0,2,1,1,2,3,4,5,6,5,7,6,0,1,4,1,5,4,2,6,3,3,6,7,0,4,2,2,4,6,1,3,5,3,7,5};
    std::copy_n(faces,36,mesh->get_triangles().data());
    std::ranges::fill(mesh->get_shader(),0);
    std::ranges::fill(mesh->get_smooth(),false);
    mesh->tag_triangles_modified();
    mesh->tag_shader_modified();
    mesh->tag_smooth_modified();
    auto* obj=scene.create_node<Object>();
    obj->set_geometry(mesh);
    return obj;
}

// Closed volume boundary, with no surface shader. Object coordinates keep
// the noise in metres and allow the deck to drift by moving just one instance.
Object* makeClouds(Scene& scene,const api::Clouds& c) {
    if (!(c.density>0.f)) return nullptr;
    const char* track=std::getenv("DVE_CYCLES_VOLUME_TRACKING");
    scene.integrator->set_volume_ray_marching(!track || std::strcmp(track,"1")!=0);
    scene.integrator->set_volume_max_steps(int(4*c.steps));
    auto graph=make_unique<ShaderGraph>();
    auto* coord=graph->create_node<TextureCoordinateNode>()->output("Object");
    auto* noise=graph->create_node<NoiseTextureNode>();
    noise->set_dimensions(3);
    noise->set_type(NODE_NOISE_FBM);
    noise->set_use_normalize(true);
    noise->set_scale(c.scale);
    noise->set_detail(4.f);
    noise->set_roughness(.56f);
    graph->connect(coord,noise->input("Vector"));
    auto* split=graph->create_node<SeparateXYZNode>();
    graph->connect(coord,split->input("Vector"));
    const auto op=[&](NodeMathType type,ShaderOutput* a,float k) {
        return mathSocket(*graph,type,a,k);
    };
    auto* y=op(NODE_MATH_MULTIPLY,split->output("Y"),2.f/c.height);
    auto* taper=op(NODE_MATH_MULTIPLY,mathSocket(*graph,NODE_MATH_MULTIPLY,y,1,y),.36f);
    auto* field=op(NODE_MATH_SUBTRACT,noise->output("Fac"),c.threshold);
    field=mathSocket(*graph,NODE_MATH_SUBTRACT,field,0,taper);
    auto* density=op(NODE_MATH_MULTIPLY,op(NODE_MATH_MAXIMUM,field,0),c.density);
    auto* scatter=graph->create_node<ScatterVolumeNode>();
    scatter->set_color(make_float3(.995f,.995f,.995f));
    scatter->set_anisotropy(.55f);
    graph->connect(density,scatter->input("Density"));
    graph->connect(scatter->output("Volume"),graph->output()->input("Volume"));
    auto* shader=scene.create_node<Shader>();
    shader->set_graph(std::move(graph));
    const float half=c.height*.5f, span=32000.f;
    // Cycles defaults to a tenth of the mean bounding-box dimension for
    // procedural volumes. Convert the requested vertical step count to that scale.
    shader->set_volume_step_rate(c.height/c.steps/(.1f*(4*span+c.height)/3.f));
    shader->tag_update(&scene);
    auto* obj=volumeBox(scene,shader,make_float3(-span,-half,-span),make_float3(span,half,span));
#ifdef DVE_CYCLES_DIRECT_CLOUD
    // Reserved pass ID and unused object inputs for cloud_volume.h.in.
    // Keep the full graph for other devices and unmodified Cycles kernels.
    const char* genericCloud=std::getenv("DVE_CYCLES_GENERIC_CLOUD");
    if (!(genericCloud && std::strcmp(genericCloud,"1")==0)) {
        obj->set_pass_id(-0x445645);
        obj->set_color(make_float3(c.scale,c.threshold,c.density));
        obj->set_alpha(2.f/c.height);
    }
#endif
    return obj;
}
