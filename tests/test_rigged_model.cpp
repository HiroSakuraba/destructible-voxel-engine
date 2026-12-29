// Rigged models: glTF skin/animation import, .dverig files, posing, picking, GameWorld, saves, Lua.
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <functional>
#include <iostream>
#include <memory>
#include <numbers>
#include <string>

#include "dve/animation.hpp"
#include "dve/content_source.hpp"
#include "dve/game_save.hpp"
#include "dve/game_scene_loader.hpp"
#include "dve/game_script.hpp"
#include "dve/game_world.hpp"
#include "dve/rig_cooker.hpp"
#include "dve/rigged_model.hpp"

namespace {
using namespace dve;

int failures = 0;
#define CHECK(...)                                                                        \
    do {                                                                                  \
        if (!(__VA_ARGS__)) {                                                             \
            std::cerr << "FAIL " << __FILE__ << ':' << __LINE__ << "  " #__VA_ARGS__ "\n"; \
            ++failures;                                                                   \
        }                                                                                 \
    } while (false)

bool near(Float3 a, Float3 b, float tolerance = 1.0e-4F) { return length(subtract(a, b)) <= tolerance; }

// A glTF file built from numbers; everything goes in one external .bin.
struct GltfWriter {
    std::string views, accessors;
    std::vector<std::byte> bin;
    int count = 0;
    template <typename T> int add(const std::vector<T>& values, const char* type, int components, int componentType) {
        const std::size_t offset = bin.size(), bytes = values.size() * sizeof(T);
        bin.resize(offset + bytes);
        std::memcpy(bin.data() + offset, values.data(), bytes);
        while (bin.size() % 4U) bin.push_back(std::byte{});
        const std::string comma = count ? "," : "";
        views += comma + "{\"buffer\":0,\"byteOffset\":" + std::to_string(offset) + ",\"byteLength\":" + std::to_string(bytes) + "}";
        accessors += comma + "{\"bufferView\":" + std::to_string(count) + ",\"componentType\":" + std::to_string(componentType) +
                     ",\"count\":" + std::to_string(values.size() / static_cast<std::size_t>(components)) + ",\"type\":\"" + type + "\"}";
        return count++;
    }
};

// Triangle around (x, y, z), facing +z.
void triangle(std::vector<float>& positions, float x, float y, float z, float size) {
    for (const float v : {x - size, y - size, z, x + size, y - size, z, x, y + size, z}) positions.push_back(v);
}

// Armature (scale 0.01, moved +1 in x) > Base > Arm (100 up = 1 m) > Spring (another 100 up).
// One triangle on each bone, one shared half and half by Base and Arm; plus an unskinned "Badge" node.
std::filesystem::path write_arm(const std::filesystem::path& folder) {
    GltfWriter g;
    std::vector<float> positions;
    triangle(positions, 0, 0, 0, 10);
    triangle(positions, 0, 100, 0, 10);
    triangle(positions, 0, 200, 0, 10);
    triangle(positions, 50, 50, 0, 10);
    std::vector<std::uint8_t> joints;
    std::vector<float> weights;
    for (int t = 0; t < 4; ++t)
        for (int v = 0; v < 3; ++v) {
            for (const int j : {t == 3 ? 0 : t, t == 3 ? 1 : 0, 0, 0}) joints.push_back(static_cast<std::uint8_t>(j));
            for (const float w : {t == 3 ? 0.5F : 1.0F, t == 3 ? 0.5F : 0.0F, 0.0F, 0.0F}) weights.push_back(w);
        }
    const int p = g.add(positions, "VEC3", 3, 5126), j = g.add(joints, "VEC4", 4, 5121), w = g.add(weights, "VEC4", 4, 5126);
    std::vector<std::uint16_t> rigid{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
    const int indices = g.add(rigid, "SCALAR", 1, 5123);
    std::vector<float> binds;
    for (const float y : {0.0F, -100.0F, -200.0F})
        for (const float v : {1.0F, 0.0F, 0.0F, 0.0F, 0.0F, 1.0F, 0.0F, 0.0F, 0.0F, 0.0F, 1.0F, 0.0F, 0.0F, y, 0.0F, 1.0F}) binds.push_back(v);
    const int bind = g.add(binds, "MAT4", 16, 5126);
    std::vector<float> badge;
    triangle(badge, 0, 0, 0, 0.1F);
    const int badgeAt = g.add(badge, "VEC3", 3, 5126);
    const float h = std::numbers::sqrt2_v<float> * 0.5F;
    const int times = g.add(std::vector<float>{0.0F, 1.0F}, "SCALAR", 1, 5126);
    const int turn = g.add(std::vector<float>{0, 0, 0, 1, 0, 0, h, h}, "VEC4", 4, 5126);          // 90 degrees about z
    const int squash = g.add(std::vector<float>{1, 1, 1, 1, 0.5F, 1}, "VEC3", 3, 5126);
    const int lift = g.add(std::vector<float>{0, 0, 0, 0, 50, 0}, "VEC3", 3, 5126);
    const auto s = [](int v) { return std::to_string(v); };
    const auto clip = [&](const char* name, int node, const char* path, int output, const char* interpolation) {
        return std::string("{\"name\":\"") + name + "\",\"samplers\":[{\"input\":" + s(times) + ",\"output\":" + s(output) + ",\"interpolation\":\"" +
               interpolation + "\"}],\"channels\":[{\"sampler\":0,\"target\":{\"node\":" + s(node) + ",\"path\":\"" + path + "\"}}]}";
    };
    std::filesystem::create_directories(folder);
    std::ofstream(folder / "arm.bin", std::ios::binary).write(reinterpret_cast<const char*>(g.bin.data()), static_cast<std::streamsize>(g.bin.size()));
    std::ofstream(folder / "arm.gltf") << "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0,5]}],\"nodes\":["
        "{\"name\":\"Armature\",\"translation\":[1,0,0],\"scale\":[0.01,0.01,0.01],\"children\":[1,4]},"
        "{\"name\":\"Base\",\"children\":[2]},{\"name\":\"Arm\",\"translation\":[0,100,0],\"children\":[3]},"
        "{\"name\":\"Spring\",\"translation\":[0,100,0]},{\"name\":\"Mesh\",\"mesh\":0,\"skin\":0},"
        "{\"name\":\"Badge\",\"translation\":[5,0,0],\"mesh\":1}],"
        "\"skins\":[{\"joints\":[1,2,3],\"inverseBindMatrices\":" << bind << "}],"
        "\"materials\":[{\"name\":\"Paint\"},{\"name\":\"Lamp\",\"emissiveFactor\":[1,0.5,0],\"extensions\":{\"KHR_materials_emissive_strength\":{\"emissiveStrength\":3}}}],"
        "\"meshes\":[{\"name\":\"Arm\",\"primitives\":[{\"attributes\":{\"POSITION\":" << p << ",\"JOINTS_0\":" << j << ",\"WEIGHTS_0\":" << w
        << "},\"indices\":" << indices << ",\"material\":0}]},{\"name\":\"Badge\",\"primitives\":[{\"attributes\":{\"POSITION\":" << badgeAt
        << "},\"material\":1}]}],\"animations\":["
        << clip("Bend", 2, "rotation", turn, "LINEAR") << ',' << clip("Squash", 3, "scale", squash, "LINEAR") << ','
        << clip("Lift", 2, "translation", lift, "STEP") << "],\"buffers\":[{\"uri\":\"arm.bin\",\"byteLength\":" << g.bin.size()
        << "}],\"bufferViews\":[" << g.views << "],\"accessors\":[" << g.accessors << "]}";
    return folder / "arm.gltf";
}

const RigDrawItem* item_for(const std::vector<RigDrawItem>& items, const RigInstance& rig, std::string_view part) {
    for (std::size_t i = 0; i < rig.model().parts.size(); ++i) if (rig.model().parts[i].name == part) return &items[i];
    return part == "skin" ? &items.back() : nullptr;
}
Float3 drawn(const RigDrawItem& item, std::size_t vertex) { return transform_point(item.transform, item.mesh->vertices[vertex].position); }

void test_affine() {
    const RigidTransform rigid = make_rigid_transform({1, 2, 3}, quaternion_from_axis_angle({1, 2, -1}, 2.5F));
    const AffineTransform a = make_affine(rigid, {2, 3, 4});
    CHECK(near(affine_point(*inverse_affine(a), affine_point(a, {0.3F, -2, 5})), {0.3F, -2, 5}, 1.0e-3F));
    CHECK(std::abs(affine_determinant(a) - 24.0F) < 1.0e-2F);
    CHECK(affine_is_rigid(make_affine(rigid)) && !affine_is_rigid(a));
    CHECK(near(transform_point(affine_rigid_part(a), {1, 1, 1}), transform_point(rigid, {1, 1, 1})));
    // Every branch of the matrix to quaternion conversion.
    for (const Float3 axis : {Float3{1, 0, 0}, Float3{0, 1, 0}, Float3{0, 0, 1}, Float3{1, 1, 1}})
        for (const float angle : {0.1F, 1.6F, 3.1F, -2.9F}) {
            const RigidTransform r = make_rigid_transform({}, quaternion_from_axis_angle(axis, angle));
            CHECK(near(transform_point(affine_rigid_part(make_affine(r)), {1, 2, 3}), transform_point(r, {1, 2, 3})));
        }
    CHECK(!inverse_affine(make_affine({}, {1, 0, 1})));
}

void test_cook(const RiggedModelAsset& model) {
    CHECK(model.skeleton.bones.size() == 5U);   // Armature, Base, Arm, Spring, Badge; not the skinned mesh node
    CHECK(find_bone(model.skeleton, "Spring") && !find_bone(model.skeleton, "Mesh"));
    CHECK(model.parts.size() == 4U && model.skin && model.skin->mesh.indices.size() == 3U && model.clips.size() == 3U);
    const auto lamp = std::find_if(model.parts.begin(), model.parts.end(), [](const RiggedPart& p) { return p.name == "Lamp"; });
    CHECK(lamp != model.parts.end() && lamp->mesh.materials.size() == 1U);   // emissive: a part of its own, with only its material
    CHECK(lamp != model.parts.end() && near(lamp->mesh.materials.front().emissive, {3, 1.5F, 0}));
    const auto rest = rigged_rest_pose(model);
    CHECK(near(rest[*find_bone(model.skeleton, "Spring")].origin, {1, 2, 0}));
    const CookedPolygonAsset merged = make_rigged_rest_mesh(model);
    CHECK(merged.indices.size() == 15U && validate_polygon_asset(merged));
    CHECK(near(merged.bounds.minimum, {0.9F, -0.1F, 0}) && near(merged.bounds.maximum, {5.1F, 2.1F, 0}));
}

void test_file(const RiggedModelAsset& model) {
    std::string error;
    const auto bytes = encode_dverig(model, &error);
    CHECK(bytes.has_value());
    if (!bytes) return;
    const RiggedModelReadResult back = read_dverig(std::span<const std::byte>(*bytes));
    CHECK(back && encode_dverig(back.asset) == *bytes && back.asset.contentHash != 0U && back.asset.contentHash == model.contentHash);
    // Damaged files are refused, wherever they are cut or changed.
    for (std::size_t cut = 0; cut < bytes->size(); cut += 97U) CHECK(!read_dverig(std::span<const std::byte>(bytes->data(), cut)));
    for (std::size_t at = 0; at < bytes->size(); at += 101U) {
        auto bad = *bytes;
        bad[at] ^= std::byte{0x40};
        CHECK(!read_dverig(std::span<const std::byte>(bad)));
    }
    RiggedModelAsset broken = model;
    broken.parts.front().bone = 99U;
    CHECK(!encode_dverig(broken));
}

void test_pose(const std::shared_ptr<const RiggedModelAsset>& model) {
    RigInstance rig(model);
    std::vector<RigDrawItem> items;
    rig.draw_items(1.0F, items);
    // At rest every rigid part draws its own mesh, even under a 0.01 armature.
    CHECK(items.size() == 5U);
    for (std::size_t i = 0; i < 4U; ++i) CHECK(items[i].mesh == &model->parts[i].mesh);
    CHECK(near(drawn(*item_for(items, rig, "Arm"), 2), {1, 1.1F, 0}));
    CHECK(near(drawn(*item_for(items, rig, "skin"), 0), {1.4F, 0.4F, 0}));

    // Bend: the arm turns 90 degrees about z at (1, 1), so its tip and the spring swing to -x.
    CHECK(rig.play("Bend"));
    rig.tick(0.5F);
    rig.tick(0.6F);
    items.clear();
    rig.draw_items(1.0F, items);
    CHECK(near(drawn(*item_for(items, rig, "Arm"), 2), {0.9F, 1, 0}));
    CHECK(near(drawn(*item_for(items, rig, "Spring"), 2), {-0.1F, 1, 0}));
    CHECK(near(drawn(*item_for(items, rig, "Base"), 2), {1, 0.1F, 0}));
    CHECK(item_for(items, rig, "Arm")->mesh == &model->parts[1].mesh || item_for(items, rig, "Arm")->mesh->vertices.size() == 3U);
    // Half base, half arm: the mean of (1.4, 0.4) and that point turned about (1, 1) = (1.6, 1.4).
    CHECK(near(drawn(*item_for(items, rig, "skin"), 0), {1.5F, 0.9F, 0}));
    CHECK(near(item_for(items, rig, "skin")->mesh->vertices[0].normal, {0, 0, 1}));
    CHECK(item_for(items, rig, "skin")->restMesh == &model->skin->mesh);
    CHECK(item_for(items, rig, "skin")->restMesh->indices == item_for(items, rig, "skin")->mesh->indices);
    // The bent copy keeps the checksum its materials are known by; its shape has a number of its own, one for each pose.
    const CookedPolygonAsset* skin = item_for(items, rig, "skin")->mesh;
    const std::uint64_t firstPose = skin->deformation, firstShape = polygon_geometry_key(*skin);
    CHECK(firstPose != 0U && skin->contentHash == model->skin->mesh.contentHash && validate_polygon_asset(*skin));
    CHECK(firstShape != polygon_geometry_key(model->skin->mesh) && polygon_geometry_key(model->skin->mesh) == model->skin->mesh.contentHash);
    items.clear();
    rig.draw_items(1.0F, items);
    CHECK(item_for(items, rig, "skin")->mesh->deformation == firstPose);   // no new pose, nothing new to send
    CHECK(rig.layer("Bend") && rig.layer("Bend")->time == 1.0F);   // a one-shot holds its end

    // A second clip runs beside it; scale reshapes the part, everything else stays.
    CHECK(rig.play("Squash"));
    rig.tick(2.0F);
    items.clear();
    rig.draw_items(1.0F, items);
    CHECK(near(drawn(*item_for(items, rig, "Spring"), 2), {-0.05F, 1, 0}));   // 0.1 above the spring's origin, halved
    CHECK(item_for(items, rig, "Spring")->mesh != &model->parts[2].mesh);
    CHECK(item_for(items, rig, "Spring")->mesh->contentHash == model->parts[2].mesh.contentHash && item_for(items, rig, "Spring")->mesh->deformation != 0U);
    CHECK(polygon_geometry_key(*item_for(items, rig, "skin")->mesh) != firstShape);
    CHECK(rig.stop("Bend") == 1U && rig.stop("Bend") == 0U);
    items.clear();
    rig.draw_items(1.0F, items);
    CHECK(near(drawn(*item_for(items, rig, "Spring"), 2), {1, 2.05F, 0}));
    CHECK(rig.stop("") == 1U);

    // Offsets add to the pose in the bone's axes.
    BoneOffset offset;
    offset.rotation = quaternion_from_axis_angle({0, 0, 1}, std::numbers::pi_v<float> * 0.5F);
    CHECK(rig.set_bone_offset(*find_bone(model->skeleton, "Arm"), offset));
    CHECK(near(rig.model_pose()[*find_bone(model->skeleton, "Spring")].origin, {0, 1, 0}));
    CHECK(!rig.set_bone_offset(99U, offset));
    CHECK(rig.set_bone_offset(*find_bone(model->skeleton, "Arm"), {}));

    // Stepped keys jump; fades blend.
    CHECK(rig.play("Lift"));
    rig.tick(0.9F);
    CHECK(near(rig.model_pose()[*find_bone(model->skeleton, "Arm")].origin, {1, 1, 0}) ||
          near(rig.model_pose()[*find_bone(model->skeleton, "Arm")].origin, {1, 0, 0}));
    CHECK(rig.stop("") == 1U);
    RigPlayOptions fade;
    fade.fadeSeconds = 1.0F;
    fade.speed = 0.0F;
    fade.time = 1.0F;
    CHECK(rig.play("Bend", fade));
    rig.tick(0.5F);
    const Float3 half = rig.model_pose()[*find_bone(model->skeleton, "Spring")].origin;
    CHECK(near(half, {1 - std::sin(std::numbers::pi_v<float> / 4), 1 + std::cos(std::numbers::pi_v<float> / 4), 0}, 1.0e-3F));
    std::string error;
    CHECK(!rig.play("Nothing", {}, &error) && !error.empty());

    // Loops wrap, also backwards.
    RigPlayOptions loop;
    loop.loop = true;
    loop.speed = -1.0F;
    CHECK(rig.play("Bend", loop));
    rig.tick(1.25F);
    CHECK(std::abs(rig.layer("Bend")->time - 0.75F) < 1.0e-4F);

    // Drawing between ticks.
    (void)rig.stop("");
    rig.remember_pose();
    CHECK(rig.set_bone_offset(*find_bone(model->skeleton, "Base"), {{0, 100, 0}, {}, {1, 1, 1}}));
    items.clear();
    rig.draw_items(0.25F, items);
    CHECK(near(drawn(*item_for(items, rig, "Base"), 2), {1, 0.35F, 0}));
}

void test_pick_and_materials(const std::shared_ptr<const RiggedModelAsset>& model) {
    RigInstance rig(model);
    const auto hit_bone = [&](Float3 from, Float3 direction) -> std::string {
        const auto hit = rig.raycast(from, direction, 50.0F);
        return hit ? model->skeleton.bones[hit->bone].name : "";
    };
    CHECK(hit_bone({1, 2, 3}, {0, 0, -1}) == "Spring" && hit_bone({5, 0, 3}, {0, 0, -5}) == "Badge" && hit_bone({3, 3, 3}, {0, 0, -1}).empty());
    const auto hit = rig.raycast({1, 2, 3}, {0, 0, -2}, 50.0F);
    CHECK(hit && std::abs(hit->distance - 3.0F) < 1.0e-4F && near(hit->position, {1, 2, 0}) && hit->material == "Paint");
    CHECK(!rig.raycast({1, 2, 3}, {0, 0, -1}, 2.0F));
    CHECK(!hit_bone({1.5F, 0.5F, 3}, {0, 0, -1}).empty());   // the smooth part
    CHECK(rig.play("Bend", {.speed = 0.0F, .time = 1.0F}));
    CHECK(hit_bone({1, 2, 3}, {0, 0, -1}).empty() && hit_bone({0, 1, 3}, {0, 0, -1}) == "Spring");
    CHECK(rig.set_bone_offset(*find_bone(model->skeleton, "Spring"), {{}, {}, {1, 3, 1}}));
    CHECK(hit_bone({-0.25F, 1, 3}, {0, 0, -1}) == "Spring");   // reaches 0.3 when stretched
    CHECK(rig.set_part_visible("Spring", false) && hit_bone({0, 1, 3}, {0, 0, -1}).empty() && !rig.set_part_visible("Nope", false));

    std::vector<RigDrawItem> items;
    rig.set_part_visible("Spring", true);
    rig.draw_items(1.0F, items);
    const std::uint64_t before = item_for(items, rig, "Lamp")->mesh->contentHash;
    RigMaterialOverride change;
    change.emissive = Float3{};
    CHECK(rig.set_material("Lamp", change) && !rig.set_material("Nope", change));
    items.clear();
    rig.draw_items(1.0F, items);
    const CookedPolygonAsset* lamp = item_for(items, rig, "Lamp")->mesh;
    CHECK(lamp->contentHash != before && lamp->materials[0].emissive.x == 0.0F && validate_polygon_asset(*lamp));
    RigMaterialOverride text;
    text.text = "-12.5";
    CHECK(rig.set_material("Lamp", text));
    items.clear();
    rig.draw_items(1.0F, items);
    lamp = item_for(items, rig, "Lamp")->mesh;
    CHECK(lamp->images.size() == 2U && lamp->materialBindings[0].emissive.texture && lamp->materialBindings[0].baseColor.texture && validate_polygon_asset(*lamp));
    CHECK(model->parts.front().mesh.images.empty());   // the shared model is untouched
    const auto lit = [](std::string_view s) {
        const auto pixels = draw_segment_text(s, 128, 64);
        std::size_t n = 0;
        for (std::size_t i = 0; i < pixels.size(); i += 4U) n += pixels[i] != 0U;
        return n;
    };
    CHECK(lit("") == 0U && lit("1") > 0U && lit("8") > lit("0") && lit("0") > lit("1"));

    const RigSaveState state = rig.capture_state();
    RigInstance other(model);
    std::string error;
    CHECK(other.restore_state(state, &error) && other.state_hash() == rig.state_hash() && RigInstance(model).state_hash() != rig.state_hash());
}

void test_world(const std::filesystem::path& folder, const RiggedModelAsset& model) {
    std::string error;
    CHECK(write_dverig(folder / "arm.dverig", model, &error));
    std::ofstream(folder / "bench.dvoxscene.json") << R"({"format":"DVOXSCENE","version":1,"name":"Bench","objects":[
        {"index":0,"id":1,"name":"Machine","nodePath":"/Machine","file":"arm.dverig","parent":null,"worldMatrix":[1,0,0,0,0,1,0,0,0,0,1,0,10,0,0,1],
         "anchored":true,"structural":true,"generateCollision":true,"extensions":{"version":1,"geometry":"polygon"}}]})";
    const auto read = [&](std::string_view path, std::uint64_t, std::string*) -> std::optional<std::vector<std::byte>> {
        std::ifstream in(folder / std::filesystem::path(path), std::ios::binary);
        const std::string data((std::istreambuf_iterator<char>(in)), {});
        const auto* b = reinterpret_cast<const std::byte*>(data.data());
        return std::vector<std::byte>(b, b + data.size());
    };
    const std::unique_ptr<LooseContentSource> source = LooseContentSource::open(folder, &error);
    CHECK(source != nullptr);
    if (!source) return;
    const LooseContentSource& content = *source;
    GameWorld world(std::make_unique<ReferenceRigidBodyWorld>());
    const GameSceneLoadResult loaded = load_scene_into_game_world(content, "bench.dvoxscene.json", world);
    if (!loaded) std::cerr << loaded.error.message << '\n';
    CHECK(loaded && loaded.objects.size() == 1U);
    if (!loaded) return;
    const GameObjectId id = loaded.objects[0].gameObjectId;
    CHECK(world.rig(id) && world.animation().has_instance(id) && world.render_objects().size() == 5U);
    for (const GameRenderObject& object : world.render_objects()) CHECK(object.id == id && object.polygon);
    CHECK(world.raycast({11, 2, 3}, {0, 0, -1}, 10.0F).value_or(GameRaycastHit{}).bone == "Spring");

    // Something held by a bone follows clips and offsets.
    GameObjectDesc desc;
    desc.name = "Stone";
    const GameObjectId stone = world.create_object(std::move(desc), &error);
    CHECK(world.attach_object(stone, id, false, "Spring", true, true, &error));
    CHECK(near(*world.position(stone), {11, 2, 0}));
#if defined(DVE_HAVE_LUA)
    GameScriptHost host(world);
    host.set_content_source(&content);
    CHECK(host.run_string(R"(
        local id = world.find_by_name("Machine")
        if type(id) == "table" then id = id[1] end
        local info = world.rig_info(id)
        assert(#info.bones == 5 and info.clips.Bend == 1 and #info.parts == 4)
        assert(world.rig_turn(id, "Arm", 90, "z"))
        local bone = world.rig_bone(id, "Spring")
        assert(math.abs(bone.position.x - 10) < 1e-3 and math.abs(bone.position.y - 1) < 1e-3)
        assert(world.raycast(10, 1, 3, 0, 0, -1, 10).bone == "Spring")
        assert(world.rig_turn(id, "Arm", 0, "z"))
        assert(world.rig_slide(id, "Spring", 50))
        assert(math.abs(world.rig_bone(id, "Spring").position.y - 2.5) < 1e-3)
        assert(world.rig_scale(id, "Spring", 1, 0.5, 1) and world.rig_reset(id, "Spring"))
        assert(world.rig_play(id, "Bend", {speed = 2}))
        assert(not world.rig_clip(id, "Bend").finished and world.rig_clip(id, "Lift") == nil)
        assert(world.rig_material(id, "Lamp", {emissive = {0, 0, 0}, text = "42"}))
        assert(world.rig_show(id, "Lamp", false))
        local ok, why = world.rig_play(id, "Nothing")
        assert(ok == nil and why:find("Nothing"))
        ok, why = world.rig_turn(id, "Nope", 1)
        assert(ok == nil and why:find("Nope"))
        assert(world.rig_info(999999) == nil)
        local copy = assert(world.spawn_asset("arm.dverig", 20, 0, 0, false))
        assert(world.rig_info(copy).clips.Lift == 1)
        assert(world.destroy(copy) ~= false)
    )", "rig", &error));
    if (!error.empty()) std::cerr << error << '\n';
#else
    CHECK(world.rig(id)->play("Bend", {.speed = 2.0F}));
#endif
    for (int i = 0; i < 40; ++i) world.tick(1.0F / 60.0F);
    CHECK(near(*world.position(stone), {10, 1, 0}, 1.0e-3F));

    // A save brings the pose, clips, materials and hidden parts back into a fresh session.
    GameSaveCodec codec(read);
    GameSaveData data;
    data.world = world.capture_save_state();
    data.runtimes = capture_game_runtime_state(world);
    const auto bytes = codec.encode(data, nullptr, &error);
    if (!bytes) std::cerr << error << '\n';
    CHECK(bytes.has_value());
    if (!bytes) return;
    const auto decoded = codec.decode(*bytes, nullptr, &error);
    if (!decoded) std::cerr << error << '\n';
    CHECK(decoded.has_value());
    if (!decoded) return;
    GameWorld fresh(std::make_unique<ReferenceRigidBodyWorld>());
    CHECK(fresh.restore_save_state(decoded->world, nullptr, &error));
    if (!error.empty()) std::cerr << error << '\n';
    CHECK(fresh.rig(id) && fresh.rig(id)->state_hash() == world.rig(id)->state_hash());
    CHECK(near(*fresh.position(stone), *world.position(stone)));
    CHECK(fresh.render_objects().size() == world.render_objects().size());
    CHECK(world.destroy_object(id) && !world.rig(id) && !world.animation().has_instance(id));
}

// Kept whole: the skin holds all four of its triangles, and looks the same at rest and bent.
void test_whole(const std::filesystem::path& source, const RiggedModelAsset& split) {
    RigCookOptions options;
    options.whole = true;
    const RiggedModelAsset whole = cook_rigged_model(source, options);
    CHECK(whole.parts.size() == 1U && whole.parts.front().name == "Lamp" && whole.skin && whole.skin->mesh.indices.size() == 12U);
    CHECK(whole.skin->mesh.materials.size() == 1U && whole.skeleton.bones.size() == split.skeleton.bones.size() && whole.clips.size() == 3U);
    const CookedPolygonAsset a = make_rigged_rest_mesh(split), b = make_rigged_rest_mesh(whole);
    CHECK(a.indices.size() == b.indices.size() && near(a.bounds.minimum, b.bounds.minimum) && near(a.bounds.maximum, b.bounds.maximum));
    options.separate = {"Paint"};
    const RiggedModelAsset asked = cook_rigged_model(source, options);
    CHECK(asked.parts.size() == 4U && asked.skin && asked.skin->mesh.indices.size() == 3U);
    // Skin that glows gets parts of its own, but not in a mesh that is kept whole, unless it is asked for
    std::string text; { std::ifstream in(source); text.assign(std::istreambuf_iterator<char>(in), {}); }
    const std::string paint = "{\"name\":\"Paint\"}", lamp = "\"emissiveStrength\":3";
    CHECK(text.find(paint) != std::string::npos && text.find(lamp) != std::string::npos);
    const auto glowing = source.parent_path() / "arm_glow.gltf";
    { std::string glows = text; glows.replace(glows.find(paint), paint.size(), "{\"name\":\"Paint\",\"emissiveFactor\":[0,1,0]}"); std::ofstream(glowing) << glows; }
    const auto paints = [](const RiggedModelAsset& m) { return std::count_if(m.parts.begin(), m.parts.end(), [](const RiggedPart& p) { return p.name == "Paint"; }); };
    RigCookOptions one; one.whole = true;
    const RiggedModelAsset parts = cook_rigged_model(glowing, {}), kept = cook_rigged_model(glowing, one);
    CHECK(paints(parts) > 0 && paints(kept) == 0 && kept.parts.size() == 1U && kept.skin && kept.skin->mesh.indices.size() == 12U && kept.skin->mesh.materials.front().emissive.y == 1.0F);
    one.separate = {"Paint"};
    CHECK(paints(cook_rigged_model(glowing, one)) == paints(parts));
    // A glow that no number can hold is refused
    { std::string bright = text; bright.replace(bright.find(lamp), lamp.size(), "\"emissiveStrength\":3e38"); bright.replace(bright.find("[1,0.5,0]"), 9U, "[2,0.5,0]"); std::ofstream(glowing) << bright; }
    bool refused = false; try { (void)cook_rigged_model(glowing, {}); } catch (const std::exception&) { refused = true; }
    CHECK(refused);
}

// Spring bones: they lag behind the object, come back to rest, keep their length and can be stilled again.
void test_springs(const std::shared_ptr<RiggedModelAsset>& model) {
    RigInstance rig(model);
    const auto arm = find_bone(model->skeleton, "Arm"), end = find_bone(model->skeleton, "Spring");
    CHECK(arm && end);
    if (!arm || !end) return;
    const Float3 rest = rig.model_pose()[*end].origin;
    const float length01 = length(subtract(rest, rig.model_pose()[*arm].origin));
    RigSpring spring;
    spring.flutter = 0.0F;
    CHECK(rig.set_spring(*arm, spring) && rig.spring_count() == 2U);
    RigidTransform world;
    const auto run = [&](int ticks, float metresPerTick) {
        for (int i = 0; i < ticks; ++i) { world.position.x += metresPerTick; rig.remember_pose(); rig.tick(1.0F / 60.0F, world); }
    };
    run(30, 0.0F);
    CHECK(near(rig.model_pose()[*end].origin, rest, 1.0e-3F));                 // at rest nothing sags: the chain points up
    run(30, 0.2F);
    const Float3 swung = rig.model_pose()[*end].origin;
    CHECK(swung.x < rest.x - 0.05F);                                            // left behind as the object goes +x
    CHECK(std::abs(length(subtract(swung, rig.model_pose()[*arm].origin)) - length01) < 1.0e-3F);
    run(600, 0.0F);
    CHECK(near(rig.model_pose()[*end].origin, rest, 2.0e-2F));
    CHECK(rig.set_spring(*arm, std::nullopt) && rig.spring_count() == 0U);
    CHECK(near(rig.model_pose()[*end].origin, rest));
    CHECK(!rig.set_spring(static_cast<BoneIndex>(999), spring));
}

// A clip that sinks the whole figure half a metre: the ground is that half metre; one that only bends asks for none.
void test_ground(const std::shared_ptr<RiggedModelAsset>& model) {
    const auto base = find_bone(model->skeleton, "Base");
    CHECK(base.has_value());
    if (!base) return;
    auto sinking = std::make_shared<RiggedModelAsset>(*model);
    const Float3 at = make_bind_pose(sinking->skeleton)[*base].position;
    RiggedClip sink;
    sink.clip.name = "Sink";
    sink.clip.durationSeconds = 1.0F;
    BoneAnimationTrack track;
    track.bone = *base;
    track.translations = {{0.0F, at}, {0.5F, {at.x, at.y - 50.0F, at.z}}, {1.0F, at}};
    sink.clip.tracks.push_back(track);
    sinking->clips.push_back(sink);
    RigInstance rig(sinking);
    const auto ground = rig.clip_ground("Sink"), bend = rig.clip_ground("Bend");
    CHECK(ground && std::abs(*ground - 0.5F) < 1.0e-3F);
    CHECK(bend && std::abs(*bend) < 1.0e-3F);
    RiggedClip dip;
    dip.clip.name = "Dip";
    dip.clip.durationSeconds = 1.0F;
    BoneAnimationTrack sharp;
    sharp.bone = *base;
    sharp.translations = {{0.5F, at}, {0.515625F, {at.x, at.y - 50.0F, at.z}}, {0.53125F, at}}; // between the even moments
    dip.clip.tracks.push_back(sharp);
    sinking->clips.push_back(dip);
    RigInstance dipping(sinking);
    const auto dipGround = dipping.clip_ground("Dip");
    CHECK(dipGround && std::abs(*dipGround - 0.5F) < 1.0e-3F);                  // a sharp key is not missed
    CHECK(rig.layer("Sink") == nullptr);                                        // asking does not play anything
    CHECK(!rig.clip_ground("Nothing"));
}

} // namespace

int main() {
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / "dve_rigged_model_tests";
    std::filesystem::remove_all(folder);
    try {
        test_affine();
        std::vector<ImportDiagnostic> diagnostics;
        const std::filesystem::path source = write_arm(folder);
        auto model = std::make_shared<RiggedModelAsset>(cook_rigged_model(source, {}, &diagnostics));
        test_cook(*model);
        test_whole(source, *model);
        test_file(*model);
        test_pose(model);
        test_springs(model);
        test_ground(model);
        test_pick_and_materials(model);
        test_world(folder, *model);
        // Imports that do not ask for skins are what they always were.
        const ImportedModelResult plain = import_model(source);
        CHECK(plain.success && plain.scene.skins.empty() && plain.scene.animations.empty() && plain.scene.meshes[0].skin.empty());
    } catch (const std::exception& e) {
        std::cerr << "exception: " << e.what() << '\n';
        ++failures;
    }
    std::filesystem::remove_all(folder);
    if (failures == 0) std::cout << "rigged model tests passed\n";
    return failures == 0 ? 0 : 1;
}
