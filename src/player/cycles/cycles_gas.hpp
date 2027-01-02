// Included by cycles_plugin.cpp. Standalone Cycles can be built without VDB.
// Store XY slices vertically, using bilinear filtering within a slice and
// interpolating two neighbouring slices in the volume graph.
class GasPixels final : public ImageLoader {
    int w,h,channels;
    std::vector<float> pixels;
public:
    GasPixels(const api::Gas& gas,bool flame)
        : w(gas.x),h(gas.y*gas.z),channels(flame ? 1:4) {
        pixels.reserve(size_t(w)*h*channels);
        for (size_t i=0;i<size_t(w)*h;++i) {
            const auto& c=gas.cells[i];
            if (flame) pixels.push_back(c.flame);
            else {
                pixels.push_back(c.emission.x);
                pixels.push_back(c.emission.y);
                pixels.push_back(c.emission.z);
                pixels.push_back(c.smoke);
            }
        }
    }
    bool load_metadata(ImageMetaData& m,const ImageLoaderParams&,Progress&) override {
        m.width=w; m.height=h; m.channels=channels;
        m.type=channels==4 ? IMAGE_DATA_TYPE_FLOAT4 : IMAGE_DATA_TYPE_FLOAT;
        return true;
    }
    bool load_pixels(const ImageMetaData& m,void* out) override {
        if (m.type!=(channels==4 ? IMAGE_DATA_TYPE_FLOAT4 : IMAGE_DATA_TYPE_FLOAT)) return false;
        std::memcpy(out,pixels.data(),pixels.size()*sizeof(float));
        m.conform_pixels(out);
        return true;
    }
    string name() const override {return channels==4 ? "DVE emission and smoke" : "DVE flame";}
    bool equals(const ImageLoader& other) const override {
        const auto& p=static_cast<const GasPixels&>(other);
        return w==p.w && h==p.h && channels==p.channels && pixels==p.pixels;
    }
};

Shader* makeGas(Scene& scene,const api::Gas& gas) {
    const auto lo=vec(gas.lower),hi=vec(gas.upper),size=hi-lo;
    if (!(size.x>0 && size.y>0 && size.z>0))
        throw std::runtime_error("Invalid Cycles gas bounds");
    auto* shader=scene.create_node<Shader>();
    // Step by half a cell on the finest axis, in metres.
    const float step=.5f*std::min({size.x/gas.x,size.y/gas.y,size.z/gas.z});
    shader->set_volume_step_rate(step/(.1f*(size.x+size.y+size.z)/3.f));
    volumeBox(scene,shader,lo,hi);
    scene.integrator->set_volume_ray_marching(true);
    scene.integrator->set_volume_max_steps(std::max(1024,scene.integrator->get_volume_max_steps()));
    return shader;
}

void syncGas(Scene& scene,Shader& shader,const api::Gas& gas) {
    auto graph=make_unique<ShaderGraph>();
    auto& g=*graph;
    auto* xyz=g.create_node<SeparateXYZNode>();
    g.connect(g.create_node<TextureCoordinateNode>()->output("Object"),xyz->input("Vector"));
    const auto math=[&](NodeMathType op,ShaderOutput* a,float k,ShaderOutput* b=nullptr) {
        return mathSocket(g,op,a,k,b);
    };
    // Clamp at cell centres before stacking so the edge of a slice never
    // filters into the next slice. Object coordinates here are in metres.
    const auto axis=[&](const char* name,float lo,float hi,float count) {
        auto* p=math(NODE_MATH_SUBTRACT,xyz->output(name),lo);
        p=math(NODE_MATH_MULTIPLY,p,1.f/(hi-lo));
        return math(NODE_MATH_MINIMUM,math(NODE_MATH_MAXIMUM,p,.5f/count),1-.5f/count);
    };
    auto* x=axis("X",gas.lower.x,gas.upper.x,float(gas.x));
    auto* y=axis("Y",gas.lower.y,gas.upper.y,float(gas.y));
    auto* z=axis("Z",gas.lower.z,gas.upper.z,float(gas.z));
    z=math(NODE_MATH_SUBTRACT,math(NODE_MATH_MULTIPLY,z,float(gas.z)),.5f);
    auto* lower=math(NODE_MATH_FLOOR,z,0);
    auto* fraction=math(NODE_MATH_SUBTRACT,z,0,lower);
    ImageParams params;
    params.colorspace=u_colorspace_data;
    params.alpha_type=IMAGE_ALPHA_CHANNEL_PACKED;
    params.extension=EXTENSION_EXTEND;
    params.interpolation=INTERPOLATION_LINEAR;
    const auto smoke=scene.image_manager->add_image(make_unique<GasPixels>(gas,false),params);
    const auto flame=scene.image_manager->add_image(make_unique<GasPixels>(gas,true),params);
    ShaderOutput* sum=nullptr;
    auto add=[&](ShaderOutput* closure) {
        if (!sum) {sum=closure; return;}
        auto* node=g.create_node<AddClosureNode>();
        g.connect(sum,node->input("Closure1"));
        g.connect(closure,node->input("Closure2"));
        sum=node->output("Closure");
    };
    ShaderOutput* density[2]{};
    for (int i=0;i<2;++i) {
        auto* row=math(NODE_MATH_ADD,y,0,lower);
        if (i) row=math(NODE_MATH_ADD,row,1);
        auto* uv=g.create_node<CombineXYZNode>();
        g.connect(x,uv->input("X"));
        g.connect(math(NODE_MATH_MULTIPLY,row,1.f/gas.z),uv->input("Y"));
        const auto sample=[&](const ImageHandle& handle) {
            auto* tex=g.create_node<ImageTextureNode>();
            tex->handle=handle;
            tex->set_colorspace(params.colorspace);
            tex->set_alpha_type(params.alpha_type);
            tex->set_extension(params.extension);
            tex->set_interpolation(params.interpolation);
            g.connect(uv->output("Vector"),tex->input("Vector"));
            return tex;
        };
        auto* rgba=sample(smoke);
        auto* weight=i ? fraction : math(NODE_MATH_ADD,math(NODE_MATH_MULTIPLY,fraction,-1),1);
        auto* emit=g.create_node<EmissionNode>();
        g.connect(rgba->output("Color"),emit->input("Color"));
        g.connect(weight,emit->input("Strength"));
        add(emit->output("Emission"));
        ShaderOutput* fields[]={rgba->output("Alpha"),sample(flame)->output("Color")};
        for (int k=0;k<2;++k) {
            auto* v=math(NODE_MATH_MULTIPLY,fields[k],0,weight);
            density[k]=i ? math(NODE_MATH_ADD,density[k],0,v) : v;
        }
    }
    // Combine isotropic contributions in coefficient space. One native
    // volume closure keeps the graph within the Cycles closure budget.
    auto* volume=g.create_node<VolumeCoefficientsNode>();
    const auto scaled=[&](ShaderOutput* amount,float3 color) {
        auto* mul=g.create_node<VectorMathNode>();
        mul->set_math_type(NODE_VECTOR_MATH_MULTIPLY);
        mul->set_vector2(color);
        g.connect(amount,mul->input("Vector1"));
        return mul->output("Vector");
    };
    const auto coefficients=[&](const char* socket,float3 soot,float3 fire) {
        auto* total=g.create_node<VectorMathNode>();
        total->set_math_type(NODE_VECTOR_MATH_ADD);
        g.connect(scaled(density[0],soot),total->input("Vector1"));
        g.connect(scaled(density[1],fire),total->input("Vector2"));
        g.connect(total->output("Vector"),volume->input(socket));
    };
    const auto albedo=vec(gas.albedo);
    coefficients("Scatter Coefficients",albedo,make_float3(.04f,.04f,.04f));
    coefficients("Absorption Coefficients",one_float3()-albedo,make_float3(.96f,.96f,.96f));
    add(volume->output("Volume"));
    g.connect(sum,g.output()->input("Volume"));
    shader.set_graph(std::move(graph));
    shader.tag_update(&scene);
}
