// Included by cycles_plugin.cpp after cycles_nodes.hpp.
// Evaluate the same normal-derived basis as MakeGlassFrame in world space.
// A UV tangent would rotate with instances and is undefined on many voxel faces.
void glassAxes(ShaderGraph& g,PrincipledBsdfNode* bsdf,const api::Material& m) {
    if (!(m.anisotropy>0 && m.roughness>.001f)) return;
    bsdf->set_anisotropic(m.anisotropy);
    auto* n=bsdf->input("Normal")->link;
    if (!n) n=g.create_node<GeometryNode>()->output("Normal");
    auto* xyz=g.create_node<SeparateXYZNode>();
    g.connect(n,xyz->input("Vector"));
    auto* x=xyz->output("X");
    auto* y=xyz->output("Y");
    auto* z=xyz->output("Z");
    auto* ay=mathSocket(g,NODE_MATH_ABSOLUTE,y,0);
    auto* useY=mathSocket(g,NODE_MATH_LESS_THAN,ay,.9f);
    auto* axis=g.create_node<CombineXYZNode>();
    g.connect(mathSocket(g,NODE_MATH_ADD,mathSocket(g,NODE_MATH_MULTIPLY,useY,-1),1),axis->input("X"));
    g.connect(useY,axis->input("Y"));
    auto* crossNode=g.create_node<VectorMathNode>();
    crossNode->set_math_type(NODE_VECTOR_MATH_CROSS_PRODUCT);
    g.connect(axis->output("Vector"),crossNode->input("Vector1"));
    g.connect(n,crossNode->input("Vector2"));
    auto* unit=g.create_node<VectorMathNode>();
    unit->set_math_type(NODE_VECTOR_MATH_NORMALIZE);
    g.connect(crossNode->output("Vector"),unit->input("Vector1"));
    g.connect(unit->output("Vector"),bsdf->input("Tangent"));
    if (m.rotationDegrees==0 || m.rotationDegrees==180) return;
    // Pick the signed dominant component with ties resolved Z, X, Y.
    const auto dominant=[&](ShaderOutput* a,ShaderOutput* b) {
        auto* absA=mathSocket(g,NODE_MATH_ABSOLUTE,a,0);
        auto* absB=mathSocket(g,NODE_MATH_ABSOLUTE,b,0);
        auto* useB=mathSocket(g,NODE_MATH_LESS_THAN,absA,0,absB);
        auto* diff=mathSocket(g,NODE_MATH_SUBTRACT,b,0,a);
        return mathSocket(g,NODE_MATH_ADD,a,0,mathSocket(g,NODE_MATH_MULTIPLY,diff,0,useB));
    };
    auto* sign=mathSocket(g,NODE_MATH_SIGN,dominant(z,dominant(x,y)),0);
    g.connect(mathSocket(g,NODE_MATH_MULTIPLY,sign,m.rotationDegrees/360.f),
              bsdf->input("Anisotropic Rotation"));
}

ShaderOutput* mixSurface(ShaderGraph& graph,float weight,ShaderOutput* a,ShaderOutput* b) {
    auto* mix=graph.create_node<MixClosureNode>();
    mix->set_fac(weight);
    graph.connect(a,mix->input("Closure1"));
    graph.connect(b,mix->input("Closure2"));
    return mix->output("Closure");
}

Shader* materialShader(Scene& scene,const api::Mesh& source,const api::Material& m,bool aovs) {
    auto graph=make_unique<ShaderGraph>();
    // DVE has a separate dielectric mixture. Keep glass untinted at the
    // boundary and absorb light by distance, independent of coverage.
    const auto lobe=[&](bool glass,bool film) {
        auto* bsdf=graph->create_node<PrincipledBsdfNode>();
        bsdf->set_base_color(glass ? one_float3() : vec(m.color));
        bsdf->set_metallic(glass ? 0.f : m.metallic);
        bsdf->set_roughness(m.roughness);
        bsdf->set_ior(glass ? m.ior : 1.5f);
        bsdf->set_specular_ior_level(glass ? .5f : m.specular);
        bsdf->set_transmission_weight(glass ? 1.f : 0.f);
        bsdf->set_alpha(m.cutoff < -1.f ? 1.f :
                        m.cutoff < 0.f ? m.alpha : float(m.alpha >= m.cutoff));
        bsdf->set_emission_color(vec(m.emission));
        bsdf->set_emission_strength(1.f);
        textureGraph(scene,*graph,bsdf,source,m,glass);
        if (aovs) {
            // One set per surface, even for partial glass or a thin film
            // mixture. Reuse the textured inputs before BRDF evaluation.
            auto* base=graph->create_node<OutputAOVNode>();
            base->set_name(ustring("Base Color"));
            base->set_color(glass ? one_float3() : vec(m.color));
            if (auto* rgb=bsdf->input("Base Color")->link) graph->connect(rgb,base->input("Color"));
            auto* metallic=graph->create_node<OutputAOVNode>();
            metallic->set_name(ustring("Metallic"));
            metallic->set_value(glass ? 0.f : m.metallic);
            if (auto* metal=bsdf->input("Metallic")->link) graph->connect(metal,metallic->input("Value"));
            auto* transmission=graph->create_node<OutputAOVNode>();
            transmission->set_name(ustring("Transmission"));
            transmission->set_value(m.transmission);
            aovs=false;
        }
        if (glass) glassAxes(*graph,bsdf,m);
        else {
            bsdf->set_coat_weight(m.coat);
            bsdf->set_coat_roughness(m.coatRoughness);
            const float sheen=std::max({m.sheen.x,m.sheen.y,m.sheen.z});
            if (sheen>0) {
                bsdf->set_sheen_weight(sheen);
                bsdf->set_sheen_tint(vec(m.sheen)/sheen);
                bsdf->set_sheen_roughness(m.sheenRoughness);
            }
            if (m.scatterMetres>0) {
                bsdf->set_subsurface_weight(1.f);
                bsdf->set_subsurface_scale(m.scatterMetres);
                bsdf->set_subsurface_radius(vec(m.scatterColor));
            }
        }
        if (film) {
            bsdf->set_thin_film_thickness(m.filmNm);
            bsdf->set_thin_film_ior(m.filmIor);
        }
        return bsdf->output("BSDF");
    };
    const auto interfaceLayer=[&](bool glass) {
        if (m.film<=0 || m.filmNm<=0) return lobe(glass,false);
        if (m.film>=1) return lobe(glass,true);
        auto* plain=lobe(glass,false);
        return mixSurface(*graph,m.film,plain,lobe(glass,true));
    };
    auto* result=interfaceLayer(m.transmission>=1);
    if (m.transmission>0 && m.transmission<1)
        result=mixSurface(*graph,m.transmission,result,interfaceLayer(true));
    graph->connect(result,graph->output()->input("Surface"));
    if (m.sigmaA.x>0 || m.sigmaA.y>0 || m.sigmaA.z>0) {
        auto* volume=graph->create_node<VolumeCoefficientsNode>();
        volume->set_scatter_coeffs(zero_float3());
        volume->set_absorption_coeffs(vec(m.sigmaA));
        graph->connect(volume->output("Volume"),graph->output()->input("Volume"));
    }
    auto* shader=scene.create_node<Shader>();
    shader->set_graph(std::move(graph));
    shader->tag_update(&scene);
    return shader;
}
