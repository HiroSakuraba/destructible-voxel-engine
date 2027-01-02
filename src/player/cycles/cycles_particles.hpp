// Included by cycles_plugin.cpp. All particles share a single native point
// cloud and shader, including frames where the count changes.
PointCloud* makeParticles(Scene& scene,const api::Frame& f) {
    auto graph=make_unique<ShaderGraph>();
    auto* bsdf=graph->create_node<PrincipledBsdfNode>();
    const auto bind=[&](const char* name,const char* socket,bool color=false) {
        auto* a=graph->create_node<AttributeNode>();
        a->set_attribute(ustring(name));
        graph->connect(a->output(color ? "Color":"Fac"),bsdf->input(socket));
    };
    bind("dve_particle_color","Base Color",true);
    bind("dve_particle_color","Emission Color",true);
    bind("dve_particle_emission","Emission Strength");
    bind("dve_particle_opacity","Alpha");
    bind("dve_particle_roughness","Roughness");
    auto* shader=scene.create_node<Shader>();
    shader->name=ustring("Foundry particles");
    surface(scene,shader,std::move(graph),bsdf,"BSDF");
    auto* points=scene.create_node<PointCloud>();
    array<Node*> shaders;
    shaders.push_back_slow(shader);
    points->set_used_shaders(shaders);
    auto* obj=scene.create_node<Object>();
    obj->name=ustring("Foundry particles");
    obj->set_geometry(points);
    if (f.film.passes & api::Groups) obj->set_lightgroup(ustring("Emission"));
    return points;
}

void syncParticles(Scene& scene,PointCloud& points,const api::Frame& f) {
    const bool resize=points.num_points()!=size_t(f.particleCount);
    if (resize) points.resize(f.particleCount);
    auto* xyz=points.get_position_for_write();
    auto* radius=points.get_radius_for_write();
    // Writing an existing attribute does not invalidate its device buffer.
    const auto attribute=[&](const char* name,auto type) {
        auto* a=points.attributes.add(ustring(name),type,ATTR_ELEMENT_VERTEX);
        a->modified=true;
        return a;
    };
    auto* colors=attribute("dve_particle_color",TypeColor)->data_for_write<packed_float3>();
    const auto floats=[&](const char* name) {
        return attribute(name,TypeFloat)->data_for_write<float>();
    };
    auto* alpha=floats("dve_particle_opacity");
    auto* emission=floats("dve_particle_emission");
    auto* roughness=floats("dve_particle_roughness");
    for (int i=0;i<f.particleCount;++i) {
        const auto& p=f.particles[i];
        xyz[i]=vec(p.center);
        radius[i]=p.radius;
        colors[i]=vec(p.color);
        alpha[i]=p.opacity;
        emission[i]=p.emission;
        roughness[i]=p.roughness;
    }
    if (resize) std::ranges::fill(points.get_shader(),0);
    points.tag_position_modified();
    points.tag_radius_modified();
    points.tag_update(&scene,resize);
}
