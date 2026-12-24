// Boulders, pebbles and formations. The shape is a cube of six grids, projected onto the stone field. Ported
// from rocks/geometry.js and rocks/material.js.
#include <functional>
#include <map>

#include "bands.hpp"
#include "plant.hpp"
#include "rocks/field.hpp"

namespace treegen {

using std::abs, std::max, std::min, std::sin, std::cos;

namespace {

// --- Shape ------------------------------------------------------------------

// Puts the middle over the origin and the foot on the ground, at the size that the recipe asks for.
void settle(Mesh& mesh, const Recipe& p) {
  const Mesh::Box box = mesh.bounds();
  const V3 size = box.size(), middle = box.middle();
  mesh.translate({-middle.x, -box.min.y, -middle.z});
  mesh.scale({p.height * p.width / size.x, p.height / size.y, p.height * p.depth / size.z});
}

// One closed stone. `deform` bends it before its normals are worked out.
Mesh fragment(const Recipe& p, int n, const std::function<V3(const V3&)>& deform = {}) {
  const StoneField field(p);
  Mesh mesh;
  // Corners along the edges of the cube exist two or three times, once for each chart.
  std::map<std::array<double, 3>, std::vector<uint32_t>> edges;
  uint32_t id = 0;
  for (int face = 0; face < 6; face++)
    for (int row = 0; row <= n; row++)
      for (int col = 0; col <= n; col++, id++) {
        const double u = double(2 * col - n) / n, v = double(2 * row - n) / n;
        const V3 direction = project(face, u, v);
        const auto s = field.sample(direction);
        if (!col || !row || col == n || row == n) {
          const auto place = [](double value) { return rounded(value * 1e6) + 0.0; };
          edges[{place(direction.x), place(direction.y), place(direction.z)}].push_back(id);
        }
        const V3 point = direction * s.radius;
        const double shade = 1 - 0.18 * s.cut - 0.08 * s.lip - 0.21 * s.pit - 0.28 * clamp(-point.y * 1.42 - 0.43);
        mesh.positions.insert(mesh.positions.end(), {float(point.x), float(point.y), float(point.z)});
        mesh.colours.insert(mesh.colours.end(), 3, float(shade));
        mesh.uvs.push_back(float((face % 3 + 0.5 + u * (0.5 - inset)) / 3));
        mesh.uvs.push_back(float((face / 3 + 0.5 + v * (0.5 - inset)) / 2));
        if (!row || !col) continue;
        const uint32_t a = id - uint32_t(n) - 2;
        mesh.index.insert(mesh.index.end(), {a, a + 1, id, a, id, id - 1});
      }
  settle(mesh, p);
  if (deform)
    for (size_t i = 0; i < mesh.corners(); i++) mesh.setPosition(i, deform(mesh.position(i)));
  mesh.computeNormals();
  // Only the places in the picture are split there. The normal is the mean of all faces that meet.
  for (const auto& [place, ids] : edges) {
    V3 total;
    for (const uint32_t corner : ids) total += mesh.normal(corner);
    total = total.normalized();
    for (const uint32_t corner : ids) mesh.setNormal(corner, total);
  }
  return mesh;
}

enum class Formation { none, cliff, arch, stalagmites, stalactites, scree };

Formation formationOf(const std::string& species) {
  if (species == "Sandstone Cliff Face") return Formation::cliff;
  if (species == "Desert Rock Arch") return Formation::arch;
  if (species == "Calcite Stalagmites") return Formation::stalagmites;
  if (species == "Limestone Stalactites") return Formation::stalactites;
  if (species == "Alpine Scree") return Formation::scree;
  return Formation::none;
}

// Many stones that make up something larger.
Mesh formation(const Recipe& p, Formation kind) {
  Random random(p.seed + 211);
  const bool is_arch = kind == Formation::arch, is_cliff = kind == Formation::cliff, is_scree = kind == Formation::scree;
  const bool hangs = kind == Formation::stalactites;
  const int count = is_arch ? 1 : is_cliff ? 12 : is_scree ? 55 : 9;
  Recipe unit = p;
  unit.height = unit.width = unit.depth = 1;
  Mesh all;
  for (int i = 0; i < count; i++) {
    const double amp = 0.59 + 0.43 * random();
    const int n = (is_arch ? 36 : is_scree ? 6 : is_cliff ? 11 : 13) * (p.isCloseup() ? 2 : 1);
    const double phase = random() * PI * 2, angle = i * 2.399963, dist = std::sqrt(double(i) / count);
    Mesh part = fragment(unit, n, [&](const V3& v) -> V3 {
      const auto [x, y, z] = v;
      if (is_arch) {
        const double t = x * PI * 1.19, radius = 0.715 + y * 0.495 + 0.047 * cos(11 * t);
        return {sin(t) * radius, max(0.015, cos(t) * radius), z * (1 + 0.71 * abs(x))};
      }
      if (is_cliff) {
        const double ledge = 0.055 * sin(29 * y + 0.43 * x + phase) * p.layers;
        return {i % 6 + (1.47 + 0.32 * sin(phase)) * x + 0.14 * sin(9 * y + phase), y * amp * (i >= 6 ? 0.61 : 1),
                z + ledge + i / 6 * 0.55 - 0.31 * y + 0.21 * sin(phase)};
      }
      if (is_scree) {
        const double scale = (1.31 - dist) * amp;
        return {cos(angle) * dist + (x * cos(phase) - z * sin(phase)) * 0.58 * scale,
                (0.043 * y + 0.021 * x) * scale + 0.16 * (1 - dist),
                sin(angle) * dist + (x * sin(phase) + z * cos(phase)) * 0.43 * scale};
      }
      const double radius = (0.021 + std::pow(1 - y, hangs ? 1.34 : 0.73)) * (1 + 0.067 * sin(63 * y + phase)) * 0.265;
      return {cos(angle) * dist * 0.41 + x * radius + 0.023 * sin(5 * y + phase),
              max(0.0, y - 0.11) * (i ? amp * 0.76 : 1) * (hangs ? -1 : 1), sin(angle) * dist * 0.39 + z * radius};
    });
    for (float& value : part.colours) value = float(value * amp);
    all.append(part);
  }
  settle(all, p);
  return all;
}

// --- Surface ----------------------------------------------------------------

double edge(double x, double k) { return square(clamp(1 - abs(x) * k)); }

// Inclusions of uneven size. A middle moves at most .29 from its place, so eight corners cover every sphere.
double pebbles(const StoneField& field, double x, double y, double z, double f) {
  x *= f;
  y *= f;
  z *= f;
  double best = 0;
  for (int i = 0; i < 8; i++) {
    const int a = int(std::floor(x)) + (i & 1), b = int(std::floor(y)) + (i >> 1 & 1), c = int(std::floor(z)) + (i >> 2);
    const double dx = x - a - 0.29 * field.lattice(a, b, c);
    const double dy = y - b - 0.29 * field.lattice(a + 31, b, c);
    const double dz = z - c - 0.29 * field.lattice(a, b - 11, c);
    const double r = 0.35 + 0.15 * field.lattice(a, b, c + 71);
    best = max(best, 1 - (dx * dx + dy * dy + dz * dz) / (r * r));
  }
  return best;
}

// What a mineral does to a spot.
struct Look {
  double inclusion = 0, shade = 1, cavity = 0, texture = 0, gloss = 0;
};

// The noises that all patterns are mixed from.
struct Grains {
  double grain, chips, wash, fine, vein, dust;
};

void addPattern(Look& look, const Recipe& p, const StoneField& field, const StoneField::Sample& s, const Grains& g) {
  const auto& [grain, chips, wash, fine, vein, dust] = g;
  const auto &x = s.x, &y = s.y, &z = s.z, &warp = s.warp, &macro = s.macro;
  const std::string& pattern = p.pattern;
  if (pattern == "granite" || pattern == "diorite") {
    const double fleck = 0.27 * chips + 0.88 * grain + 0.56 * fine;
    const double feldspar = clamp((fleck - 0.13 + 0.24 * wash) * 3.1);
    const double mica = clamp((-fleck - 0.41 - 0.16 * macro) * 4.8);
    look.inclusion = 0.49 * feldspar + 0.19 * clamp(dust + 0.1);
    look.shade *= 1 - mica * (pattern == "diorite" ? 0.48 : 0.4);
    look.gloss = 0.18 * feldspar + 0.23 * mica;
    look.texture = 0.019 * feldspar - 0.021 * mica;
  } else if (pattern == "column") {
    look.inclusion = edge(vein, 43) * 0.55 + 0.18 * clamp(dust);
    look.texture = 0.026 * field.noise(x, y * 0.12, z, 27);
  } else if (pattern == "strata" || pattern == "iron" || pattern == "slate" || pattern == "chert" ||
             pattern == "folds" || pattern == "schist") {
    const bool is_slate = pattern == "slate", is_folded = pattern == "folds", is_schist = pattern == "schist";
    const double line = s.bed + 0.011 * wash + 0.004 * chips + 0.002 * grain;
    const double lamina = field.noise(0.73, line, 2.72, is_slate ? 68 : is_folded ? 17 : 32);
    const double thin = field.noise(0.4, line, 3.57, 92);
    const double ribbon = 0.6 * s.band + 0.39 * lamina + 0.21 * thin;
    look.inclusion = p.layers * clamp(0.23 + ribbon + 0.11 * dust) * (is_slate ? 0.36 : is_folded ? 0.9 : 0.56);
    if (is_schist) look.inclusion = max(look.inclusion, clamp(1.37 - abs(vein) * 19));
    look.shade += p.layers * (0.11 * ribbon + 0.085 * thin - 0.09 * s.lip);
    look.texture = p.layers * (0.045 * ribbon + 0.027 * thin - 0.083 * s.lip);
    look.gloss = is_schist ? clamp(grain * 2) * 0.32 : 0.075 * look.inclusion;
  } else if (pattern == "lava" || pattern == "pumice") {
    const double hole = pebbles(field, x + warp * 0.17, y, z, pattern == "lava" ? 8.1 : 14);
    const double rim = clamp(1 - abs(hole - 0.2) * 5);
    look.cavity = p.pores * (hole * 0.92 + clamp((grain - 0.29) * 3.7) * 0.56 + 0.36 * s.pit + 0.32 * look.cavity);
    look.texture = 0.058 * rim - 0.12 * hole;
    look.shade += 0.095 * rim;
    look.inclusion = clamp((wash + 0.6 * macro) * 0.52);
  } else if (pattern == "karst") {
    look.inclusion = clamp(macro + wash * 0.66 + 0.14) * 0.58;
    look.shade -= 0.18 * edge(vein + wash * 0.16, 13);
    look.texture = -0.054 * edge(dust, 4);
  } else if (pattern == "clasts") {
    const double large = pebbles(field, x + warp * 0.53, y * 1.51 + chips * 0.006, z + wash * 0.017, 3.9);
    const double small = pebbles(field, x + warp, y * 1.19, z, 11.6);
    const double clast = large > 0.04 ? large : small * 0.76;
    const double pebble = clamp((clast + chips * 0.115 - 0.1) * 8);
    const double type = field.noise(x + 1.32, y, z, 4.78) + 0.22 * wash;
    look.inclusion = pebble * clamp(0.22 + type * 1.26);
    look.shade *= 1 - pebble * clamp(0.27 - type * 1.6) * 0.53;
    look.texture = clast * 0.22;
    look.cavity += clamp(1 - abs(clast - 0.08) * 14) * 0.27;
  } else if (pattern == "marble" || pattern == "serpentine") {
    const double seams = field.noise(x + warp, y, z, 2.06) + warp * 0.89 + wash * 0.17 + chips * 0.047;
    look.inclusion = 0.33 * edge(seams, 3) + 0.49 * edge(seams, 22) + 0.4 * edge(seams + wash * 0.29, 34);
    look.shade = 0.95 + 0.073 * wash + 0.035 * chips + 0.038 * grain + 0.065 * macro;
    look.texture = -0.047 * look.inclusion;
  } else if (pattern == "river") {
    look.inclusion =
        clamp(1.5 - abs(s.bed + 0.23 * x - 0.07 + wash * 0.019 + chips * 0.005) * 63) * (0.6 + 0.27 * macro);
  } else if (pattern == "glass") {
    look.inclusion = 0.22 * clamp(s.band + 0.4) + 0.29 * edge(vein + 0.27 * wash, 26);
    look.shade = 1 + 0.09 * wash + 0.07 * macro;
  } else if (pattern == "quartz") {
    look.inclusion = clamp(0.23 + wash * 0.39 + grain * 0.18) + 0.42 * edge(vein, 6);
  } else if (pattern == "flint") {
    look.inclusion = clamp((macro + wash * 0.28 - 0.16) * 8);
    look.gloss = -0.28 * look.inclusion;
  }
}

Canvas paintStone(const Recipe& p, int n) {
  Canvas canvas(n);
  const StoneField field(p);
  const Colour matrix = Colour(p.matrix).toSrgb(), mineral = Colour(p.mineral).toSrgb();
  const bool is_polished = p.variant == "polished";
  const double freq = min(158.0, n * 0.103) * p.grain;
  const double smoothness = p.roundness * p.roundness * p.roundness;
  const double wear = p.variant == "worn" ? 0.64 : is_polished ? 0.19 : 1;
  constexpr double lichen[] = {0.53, 0.55, 0.35};
  inBands(0, n, [&](int from, int to) {
    for (int j = from, i = from * n; j < to; j++)
      for (int k = 0; k < n; k++, i++) {
        const double u = 3 * (k + 0.5) / n, v = 2 * (j + 0.5) / n;
        const double column = std::floor(u), row = std::floor(v);
        const V3 d = project(int(column + 3 * row), (u - column - 0.5) / (0.5 - inset), (v - row - 0.5) / (0.5 - inset));
        const auto s = field.sample(d);
        const auto &x = s.x, &y = s.y, &z = s.z, &warp = s.warp, &macro = s.macro;
        Grains g;
        g.grain = field.noise(x, y, z, freq);
        g.chips = field.noise(x, y, z, 32 * p.grain);
        g.wash = field.noise(x + warp, y, z, 7);
        g.fine = field.noise(x, y, z, freq * 2.16);
        g.vein = x * 0.87 - y * 0.49 + z * 0.38 + warp * 1.46 + g.wash * 0.046 + g.chips * 0.014;
        g.dust = field.noise(x + 5.6, y + warp, z, 2.98) + 0.44 * g.wash + 0.21 * g.chips + 0.14 * g.grain;
        Look look;
        look.shade = 0.96 + 0.115 * macro + 0.11 * g.wash + 0.078 * g.chips + 0.1 * g.grain + 0.075 * g.fine;
        look.cavity = s.pit * 0.47 + p.pores * clamp((-g.chips - 0.36) * 3.2);
        addPattern(look, p, field, s, g);

        const double colony = field.noise(x + 4, y, z, 4.9) + 0.29 * g.chips + 0.24 * g.grain + 0.16 * g.fine + 0.23 * d.y;
        const double bloom = clamp((colony - 0.28) * 7) * p.lichen;
        const double rim = clamp(1 - abs(colony - 0.38) * 11) * bloom;
        const double stain = clamp(g.dust + 0.05 + 0.39 * s.cut - 0.19 * y);
        const double occlusion = clamp(wear * (0.29 * s.cut + 0.63 * s.crack + 0.19 * s.lip + 0.52 * look.cavity));
        const double rough = (1 - 0.72 * smoothness) * (p.pattern == "glass" ? 0.14 : 1);
        const double height =
            clamp(0.55 + wear * p.relief * rough *
                             (look.texture + g.grain * 0.031 + g.fine * 0.017 + g.chips * 0.042 + g.wash * 0.044 -
                              0.14 * s.cut - 0.16 * s.crack - 0.23 * look.cavity + 0.075 * bloom + 0.04 * rim));
        canvas.height[size_t(i)] = float(height);
        const auto at = size_t(i) * 4;
        for (int c = 0; c < 3; c++) {
          const double stone = mix(matrix[c], mineral[c], clamp(look.inclusion));
          const double oxide = stone * (1 - stain * (0.057 + 0.056 * c));
          const double colour = mix(oxide, lichen[c] * (0.99 + 0.38 * g.chips + 0.21 * g.fine + 0.5 * rim), bloom);
          canvas.albedo[at + size_t(c)] = toByte(255 * colour * look.shade * (1 - occlusion * 0.73));
        }
        canvas.albedo[at + 3] = 255;
        canvas.orm[at] = toByte(255 * (1 - occlusion));
        canvas.orm[at + 1] = toByte(255 * clamp((is_polished ? 0.42 : 1) * max(0.12, p.roughness - look.gloss + g.grain * 0.095 +
                                                                                        0.18 * bloom + 0.22 * look.cavity)));
        canvas.orm[at + 3] = toByte(255 * height);
      }
  });
  return canvas;
}

}  // namespace

Plant growRock(const Recipe& recipe) {
  const Formation kind = formationOf(recipe.species);
  Part stone;
  stone.mesh = kind == Formation::none ? fragment(recipe, recipe.isCloseup() ? 96 : 44) : formation(recipe, kind);
  stone.maps = finishMaps(paintStone(recipe, int(recipe.resolution)), Surface::stone, false);
  Plant plant;
  plant.push_back(std::move(stone));
  return plant;
}

}  // namespace treegen
