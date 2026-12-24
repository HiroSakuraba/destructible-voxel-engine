// How bark splits, peels and flakes, for every type of bark and for species that have a pattern of their own. The
// same broad field of heights shapes the trunk and its pictures. Whole periods and a bend that comes back to where it
// began keep both axes without seams. Ported from bark-patterns.js.
#include "bark_patterns.hpp"

#include "../table.hpp"

namespace treegen {

using std::abs, std::cos, std::floor, std::max, std::min, std::sin;

namespace {

// Species with a pattern of their own, and the type of bark that has it. Whoever picks another type gets what is
// usual for that one.
struct NativeBark {
  std::string_view species, type;
};
constexpr NativeBark native_barks[] = {
    {"European Beech", "smooth"}, {"American Beech", "smooth"}, {"European Hornbeam", "smooth"},
    {"African Baobab", "smooth"}, {"Grandidier’s Baobab", "smooth"}, {"Indian Banyan", "smooth"},
    {"Moreton Bay Fig", "smooth"}, {"Sacred Fig", "smooth"}, {"Silk Floss Tree", "smooth"},
    {"Blue Palo Verde", "smooth"}, {"Fever Tree", "smooth"}, {"Common Box", "smooth"}, {"Sugar Maple", "shaggy"},
    {"Silver Maple", "shaggy"}, {"Red Maple", "lenticel"}, {"Japanese Maple", "lenticel"},
    {"Tibetan Cherry", "satin"}, {"Striped Maple", "satin"}, {"Red Snakebark Maple", "fibrous"},
    {"Paperbark Maple", "scroll"}, {"Andean Polylepis", "scroll"}, {"Sweet Chestnut", "reticulate"},
    {"American Elm", "reticulate"}, {"Black Walnut", "reticulate"}, {"Northern Red Oak", "reticulate"},
    {"Weeping Willow", "reticulate"}, {"Eastern Cottonwood", "diamond"}, {"Small-leaved Lime", "diamond"},
    {"Golden Ash", "diamond"}, {"Loop-root Mangrove", "box"}, {"Sycamore Maple", "lace"}, {"Oriental Plane", "lace"},
    {"American Sycamore", "lace"}, {"Fiddle-leaf Fig", "fine"}, {"Lancewood", "fine"},
    {"Lilly Pilly", "fine"}, {"Sweet Orange", "fine"}, {"Tawa", "fine"}, {"Chilean Firebush", "fine"},
    {"Golden Wattle", "fine"}, {"Golden Chain Tree", "fine"}, {"Persian Silk Tree", "fine"}, {"Tualang", "fine"},
    {"Silver Birch", "paper"}, {"Paper Birch", "paper"}, {"River Birch", "paper"}, {"Mountain Birch", "paper"},
    {"Himalayan Birch", "scroll"}, {"Quaking Aspen", "lenticel"}, {"Ginkgo", "reticulate"},
    {"Norway Spruce", "scaly"}, {"Black Spruce", "scaly"}, {"Norfolk Island Pine", "scaly"}, {"Paraná Pine", "scaly"},
    {"Sitka Spruce", "scaly"}, {"West Himalayan Spruce", "scaly"}, {"Wollemi Pine", "scaly"}, {"Bunya Pine", "scaly"},
    {"Mountain Pine", "scaly"}, {"White Spruce", "scaly"}, {"Red Spruce", "scaly"}, {"Engelmann Spruce", "scaly"},
    {"Serbian Spruce", "scaly"}, {"Oriental Spruce", "scaly"}, {"Blue Spruce", "scaly"}, {"European Larch", "scaly"},
    {"Japanese Larch", "scaly"}, {"Tamarack", "scaly"}, {"Bald Cypress", "fibrous"}, {"Dawn Redwood", "fibrous"},
    {"Coast Redwood", "fibrous"}, {"Giant Sequoia", "fibrous"},
};

// Across, along and forks are how often the splits repeat. Width is a fraction of the distance between them, and
// checks is how strong the cracks across are.
struct Fractures {
  std::string_view type;
  int across, along, forks;
  double width, checks, rough;
};
constexpr Fractures fractures[] = {
    {"furrowed", 18, 5, 32, 0.235, 0.24, 0.83},
    {"reticulate", 16, 6, 23, 0.245, 0.28, 0.93},
    {"diamond", 13, 5, 16, 0.29, 0.24, 0.83},
    {"plate", 14, 7, 32, 0.235, 0.88, 1.22},
    {"block", 10, 7, 23, 0.235, 0.91, 1.22},
    {"cork", 13, 5, 32, 0.29, 0.64, 1.8},
    {"shaggy", 17, 3, 34, 0.19, 0.24, 0.83},
};

// Zero at every whole number and one between them.
double ridge(double t) { return abs(t - rounded(t)) * 2; }

// What most have in common: how deep it is in the end.
template <typename Look>
BarkPattern carved(const BarkKind& kind, Look look) {
  return [look, depth = kind.groove_depth](BarkSample& s, double u, double v) {
    const BarkCut cut = look(s, u, v);
    s.groove = clamp(cut.groove);
    s.relief = s.scar + depth * (cut.lift - 0.56 * cut.groove + 0.1 * (s.face - 0.5));
    s.stain = cut.stain;
    s.fleck = cut.fleck;
  };
}

// Stress along the trunk opens long splits. Their width and depth vary independently, so that a split can taper out
// while the next one opens.
BarkPattern splitBark(const Fractures& usual, std::string_view pattern, const BarkKind& kind, const Noise& noise) {
  const bool is_block = kind.type == "block", is_cork = kind.type == "cork", is_shaggy = kind.type == "shaggy";
  const bool is_diamond = kind.type == "diamond", is_net = is_diamond || kind.type == "reticulate";
  const bool is_ginkgo = pattern == "Ginkgo", is_red_oak = pattern == "Northern Red Oak";
  const int columns = kind.period(usual.across), forks = kind.period(usual.forks);
  const int rows = kind.period(is_ginkgo ? 9 : usual.along);
  return [=, &noise, usual_width = usual.width, checks = usual.checks, rough = usual.rough,
          depth = kind.groove_depth](BarkSample& s, double, double) {
    const double splinter = noise.noise(s.x, s.y, 83, 14) - 0.5;
    const double ragged = rough * (0.15 * s.chip + 0.078 * s.grit + 0.16 * splinter);
    const double bend = noise.noise(s.x, s.y, columns, rows) - 0.5;
    const double lean = is_diamond ? 3 * s.y : is_net ? 2 * s.y : 0;
    const double axis = s.x * columns + 0.94 * bend + ragged + lean + 0.33 * s.grain;
    const double gap = abs(axis - rounded(axis));
    const double width = usual_width * (1.13 + 0.78 * s.grain + 0.52 * s.chip + 0.6 * splinter);
    const double open = clamp(0.78 + 1.55 * (s.face - 0.5) + 0.75 * s.chip);
    const double seam = fade(gap, width) * open, lip = fade(gap - width, width) * open;

    // Younger fractures cross the older ones on ash and elm. On plates, short cracks across stop the split at
    // uneven heights.
    const double fork = s.x * forks - lean + 1.54 * s.grain - 0.83 * bend + ragged;
    const double branch = fade(ridge(fork), is_diamond ? 0.53 : 0.41) *
                          clamp((is_net ? 0.8 : 0.54) - 1.23 * (s.face - 0.5) + 0.62 * s.chip);
    const double cross =
        noise.noise(s.x, s.y + 0.016 * bend, columns, is_block ? 19 : 32) + 0.097 * s.grit + 0.09 * splinter;
    const double check = fade(cross - 0.48, is_block ? 0.15 : 0.105) *
                         clamp((is_block ? 0.82 : 0.64) + 1.08 * s.chip - 0.63 * s.grain);
    const double split = max({seam, (is_net ? 0.97 : 0.63) * branch, checks * check});
    const double splinters = fade(splinter + 0.19 * s.grit, 0.127) * clamp(0.5 + s.grain + s.chip);
    const double lift = (is_shaggy ? 0.43 : 0.18) * lip + 0.23 * splinter + 0.19 * bend + 0.17 * rough * s.chip;
    s.edge = gap;
    s.groove = clamp(split + (is_cork ? 0.42 : 0.2) * splinters);
    s.relief = s.scar + depth * (lift + 0.18 * (s.face - 0.5) - 0.64 * s.groove);
    s.stain = 0.17 * s.grain + 0.12 * s.drift + (is_red_oak ? 0.34 * lip : is_ginkgo ? 0.21 * bend : 0.12 * splinter) +
              (is_block ? 0.23 * (cross - 0.5) : 0);
    s.fleck = is_shaggy ? lip : check * checks;
  };
}

// Stacks of cork with gaps between them stick out of the smoother grey trunk of a hackberry.
BarkPattern corkStacks(const BarkKind& kind, const Noise& noise) {
  const int columns = kind.period(18), rows = kind.period(12), layers = kind.period(74);
  return [=, &noise, depth = kind.groove_depth](BarkSample& s, double, double) {
    const double cork = noise.noise(s.x, s.y, columns, rows) + 0.14 * s.chip + 0.09 * s.grit;
    const double knob = clamp(6 * (cork - 0.52));
    const double folds = ridge(layers * s.y + 0.62 * knob + 2.35 * s.grain + 0.38 * s.chip + 0.14 * s.grit);
    const double crack = knob * fade(folds, 0.46);
    s.groove = clamp(0.67 * crack + 0.53 * fade(cork - 0.525, 0.048));
    s.relief = s.scar + depth * (0.61 * knob + 0.14 * s.chip - 0.43 * s.groove);
    s.stain = 0.18 * (s.face - 0.5) - 0.13 * knob + 0.11 * s.grain;
    s.fleck = 0.29 * knob * folds;
  };
}

// Shallow vertical folds under a smooth outer skin.
BarkPattern fluted(const BarkKind& kind, const Noise& noise) {
  const bool is_hornbeam = kind.species == "European Hornbeam";
  const bool is_green = kind.species == "Fever Tree" || kind.species == "Blue Palo Verde";
  const int flute_columns = kind.period(is_hornbeam ? 13 : 8), flute_rows = kind.period(is_hornbeam ? 2 : 3);
  const int columns = kind.period(13), wrinkle_rows = kind.period(85), patch_rows = kind.period(16);
  return carved(kind, [=, &noise](const BarkSample& s, double u, double v) {
    const double flutes = noise.noise(s.x, s.y, flute_columns, flute_rows);
    const double wrinkle = noise.noise(u, v + 0.012 * s.drift + 0.004 * s.grain, columns, wrinkle_rows);
    const double fold = fade(flutes - 0.23, 0.22), line = clamp((wrinkle + 0.065 * s.grit - 0.76) * 7);
    const double mottling = noise.noise(s.x, s.y, columns, patch_rows);
    BarkCut cut{.groove = 0.18 * line + (is_hornbeam ? 0.28 : 0.104) * fold,
                .lift = (is_hornbeam ? 0.39 : 0.14) * (flutes - 0.5) + 0.039 * wrinkle,
                .stain = 0.24 * (flutes - 0.5) + 0.153 * (mottling - 0.5) - 0.117 * line};
    if (is_green) cut.stain += 0.12 * fade(mottling - 0.68, 0.19);
    return cut;
  });
}

// Narrow pale streaks run in pieces along the trunk and bend around scars.
BarkPattern striped(const BarkKind& kind, const Noise& noise) {
  const int columns = kind.period(kind.species == "Striped Maple" ? 19 : 24), rows = kind.period(2);
  return carved(kind, [=, &noise](const BarkSample& s, double u, double) {
    const double column = u + 0.021 * s.drift + 0.006 * s.grain + 0.002 * s.chip;
    const double stripe = fade(noise.cells(column, s.y, columns, rows), 0.19);
    const double streak = stripe * clamp(0.7 + 1.6 * s.grain + 0.4 * s.chip);
    return BarkCut{.lift = 0.055 * streak + 0.04 * s.grain,
                   .stain = 0.89 * streak + 0.23 * (s.face - 0.5),
                   .fleck = streak};
  });
}

// Rows of pores around the trunk.
BarkPattern banded(const BarkKind& kind, const Noise& noise) {
  const bool is_cherry = kind.species == "Tibetan Cherry";
  const bool is_japanese = kind.species == "Japanese Maple", is_red = kind.species == "Red Maple";
  const int mark_columns = kind.period(is_cherry ? 8 : 21), mark_rows = kind.period(is_cherry ? 73 : 109);
  const int stripe_columns = kind.period(3), stripe_rows = kind.period(31), seam_columns = kind.period(19);
  return carved(kind, [=, &noise](const BarkSample& s, double u, double v) {
    const double yy = v + 0.016 * s.drift + 0.006 * s.grain + 0.002 * s.grit;
    const double mark = noise.noise(u, yy, mark_columns, mark_rows);
    const double dash = clamp((mark + 0.039 * s.grit - 0.703) * 9), lip = fade(mark - 0.694, 0.091);
    if (is_red) {
      // Older trunks break into long grey plates with scattered pores.
      const double seam = ridge(s.x * seam_columns + 0.82 * s.grain + 0.27 * s.chip + 0.09 * s.grit);
      const double crack = fade(seam, 0.22) * clamp(0.57 - 0.91 * s.drift + 0.59 * s.grain + 0.46 * s.chip);
      return BarkCut{.groove = 0.094 * dash + crack,
                     .lift = 0.12 * fade(seam - 0.24, 0.24) + 0.17 * s.grain,
                     .stain = 0.22 * (s.face - 0.5) + 0.16 * s.chip - 0.09 * dash - 0.12 * crack,
                     .fleck = lip * 0.23};
    }
    const double stripe = noise.noise(u, yy, stripe_columns, stripe_rows);
    BarkCut cut{.groove = 0.38 * dash,
                .lift = 0.13 * lip + 0.12 * (stripe - 0.5) + 0.06 * s.grain,
                .stain = (is_cherry ? 0.55 : 0.136) * (stripe - 0.5) + lip * (is_cherry ? 0.4 : 0.17) - 0.26 * dash,
                .fleck = lip};
    if (is_japanese) {
      cut.groove *= 0.32;
      cut.lift *= 0.45;
      cut.stain = 0.26 * cut.stain + 0.15 * s.grain;
      cut.fleck *= 0.19;
    }
    return cut;
  });
}

// Sheets that roll up at their edges.
BarkPattern curled(const BarkKind& kind, const Noise& noise) {
  const bool is_maple = kind.species == "Paperbark Maple";
  const int columns = kind.period(is_maple ? 11 : 18), rows = kind.period(is_maple ? 9 : 13);
  return carved(kind, [=, &noise](const BarkSample& s, double, double) {
    const double layer = noise.noise(s.x, s.y, columns, rows) + 0.17 * s.chip + 0.074 * s.grit, phase = layer * 2.92;
    const double seam = fade(ridge(phase), 0.26), flap = fade(ridge(phase - 0.105), 0.21);
    return BarkCut{.groove = 0.61 * seam,
                   .lift = 0.24 * (phase - floor(phase)) + 0.122 * flap,
                   .stain = 0.63 * (layer - 0.5) + 0.21 * flap - 0.19 * seam,
                   .fleck = clamp(1.6 * layer - 0.32)};
  });
}

// Islands of shed bark on top of each other. The broad noise gives the age of the skin below, so that the spots have
// several tones.
BarkPattern patchy(const BarkKind& kind, const Noise& noise) {
  const bool is_maple = kind.species == "Sycamore Maple";
  const int columns = kind.period(is_maple ? 17 : 8), rows = kind.period(is_maple ? 15 : 11);
  return carved(kind, [=, &noise](const BarkSample& s, double, double) {
    const double patch = noise.noise(s.x, s.y, columns, rows) + 0.119 * s.chip + 0.042 * s.grit;
    const double stage = clamp(patch) * 3.99, lip = fade(ridge(stage), 0.22), tone = floor(stage) / 3;
    return BarkCut{.groove = 0.133 * lip,
                   .lift = 0.129 * tone + 0.065 * lip,
                   .stain = (tone - 0.5) * (is_maple ? 0.57 : 0.64) + 0.12 * s.drift,
                   .fleck = is_maple ? tone * tone * tone : tone};
  });
}

BarkPattern fineGrained(const BarkKind& kind, const Noise& noise) {
  const int columns = kind.period(28), crack_rows = kind.period(9), slit_rows = kind.period(118);
  return carved(kind, [=, &noise](const BarkSample& s, double u, double v) {
    const double crack = noise.cells(s.x, s.y, columns, crack_rows);
    const double slit = noise.noise(u, v + 0.01 * s.grain, columns, slit_rows), dash = clamp((slit - 0.78) * 8);
    return BarkCut{.groove = 0.39 * fade(crack, 0.16) * clamp(0.58 + 0.93 * s.drift) + 0.19 * dash,
                   .lift = 0.09 * s.grain + 0.051 * s.chip,
                   .stain = -0.2 * dash + 0.12 * s.grain + 0.19 * (s.face - 0.5)};
  });
}

// Fine pores follow the girth, even where a knot bends the grain.
BarkPattern aspenBark(const BarkKind& kind, const Noise& noise) {
  const int columns = kind.period(28), rows = kind.period(134);
  return carved(kind, [=, &noise](const BarkSample& s, double u, double v) {
    const double yy = v + 0.016 * s.drift + 0.006 * s.grain + 0.0018 * s.grit;
    const double pores = noise.noise(u, yy, columns, rows), dash = clamp((pores + 0.078 * s.chip - 0.77) * 9);
    const double eye = clamp(s.wound + s.core);
    return BarkCut{.groove = 0.26 * dash + 0.39 * eye,
                   .lift = 0.047 * fade(pores - 0.71, 0.09) + 0.025 * s.chip,
                   .stain = -0.29 * dash - 0.54 * eye - 0.21 * s.collar};
  });
}

// The same pores on overlapping sheets. They lay bare cinnamon bark on River Birch, and darker patches that stay on
// Silver and Mountain Birch.
BarkPattern birchBark(const BarkKind& kind, const Noise& noise) {
  const bool is_river = kind.species == "River Birch", is_smooth = kind.species == "Himalayan Birch";
  const bool is_silver = kind.species == "Silver Birch", is_mountain = kind.species == "Mountain Birch";
  const int pore_columns = kind.period(is_smooth ? 11 : 17), pore_rows = kind.period(134);
  const int columns = kind.period(is_river ? 11 : 6), rows = kind.period(is_smooth ? 9 : 15);
  const double tear = is_river ? 0.55 : is_mountain ? 0.64 : is_silver ? 0.73 : 0.775;
  const double dark = is_smooth ? 0.12 : is_mountain ? 0.55 : is_silver ? 0.51 : 0.19;
  return carved(kind, [=, &noise](const BarkSample& s, double u, double v) {
    const double yy = v + 0.016 * s.drift + 0.006 * s.grain + 0.0018 * s.grit;
    const double pores = noise.noise(u, yy, pore_columns, pore_rows);
    const double dash = clamp((pores + 0.078 * s.chip - 0.735) * 9);
    const double sheet = noise.noise(s.x, yy + (is_river ? 0.039 : 0.013) * s.chip, columns, rows) +
                         (is_river ? 0.33 : 0.122) * s.chip + 0.096 * s.grit;
    const double peeled = clamp((sheet - tear) * 18);
    const double edge = fade(sheet - tear, 0.053), lip = fade(sheet - tear + 0.07, 0.086);
    return BarkCut{.groove = 0.39 * dash + (is_river ? 0.62 : 0.3) * edge + dark * 0.53 * peeled,
                   .lift = 0.047 * fade(pores - 0.71, 0.09) + 0.025 * s.chip +
                           ((is_river ? 0.22 : is_smooth ? 0.036 : 0.11) * lip - 0.067 * peeled),
                   .stain = -dark * peeled - 0.3 * dash + 0.1 * lip - 0.047 + 0.12 * (sheet - 0.5),
                   .fleck = peeled};
  });
}

// Deep, long furrows that divide into narrow stringy splinters.
BarkPattern redwoodBark(const BarkKind& kind, const Noise& noise) {
  const bool is_giant = kind.species == "Giant Sequoia", is_dawn = kind.species == "Dawn Redwood";
  const bool is_bald = kind.species == "Bald Cypress";
  const int columns = kind.period(is_giant ? 10 : is_dawn ? 19 : is_bald ? 22 : 14);
  const int rows = kind.period(is_bald ? 4 : 2);
  const int rib_columns = kind.period(is_giant ? 77 : 96), rib_rows = kind.period(is_dawn ? 13 : 7);
  return carved(kind, [=, &noise](const BarkSample& s, double, double) {
    const double bend = noise.noise(s.x, s.y, columns, rows) - 0.5;
    const double ribs = noise.noise(s.x + 0.006 * s.chip, s.y, rib_columns, rib_rows);
    const double grooves = ridge(columns * s.x + 0.78 * bend + 0.29 * (ribs - 0.5) + 0.14 * s.chip);
    const double seam = fade(grooves, is_giant ? 0.57 : is_bald ? 0.29 : 0.43) * clamp(0.79 + s.grain + 0.54 * s.chip);
    return BarkCut{.groove = clamp(0.91 * seam + 0.33 * fade(ribs - 0.78, 0.17)),
                   .lift = 0.14 * fade(grooves - 0.31, 0.3) + 0.34 * (ribs - 0.5),
                   .stain = 0.18 * s.grain + 0.26 * (ribs - 0.5) - 0.08 * seam};
  });
}

// An old Wollemi Pine carries soft round knobs of uneven size.
BarkPattern knobbed(const BarkKind& kind, const Noise& noise) {
  const int columns = kind.period(53), rows = kind.period(46);
  return carved(kind, [=, &noise](const BarkSample& s, double, double) {
    const double bumps = noise.noise(s.x + 0.004 * s.chip, s.y, columns, rows);
    const double dome = eased((bumps - 0.37 + 0.13 * s.grain) * 2.2);
    return BarkCut{.groove = 0.39 * (1 - dome) * clamp(1 - 1.42 * bumps),
                   .lift = 0.41 * dome + 0.095 * s.chip,
                   .stain = 0.19 * s.grain + 0.23 * (dome - 0.5) + 0.22 * s.chip};
  });
}

// Overlapping scales show a broken lip on just one side of a flake.
BarkPattern spruceBark(const BarkKind& kind, const Noise& noise) {
  const bool is_flat = kind.species == "Paraná Pine";
  const int columns = kind.period(is_flat ? 12 : 24), rows = kind.period(is_flat ? 31 : 22);
  const int scale_columns = kind.period(39), scale_rows = kind.period(51);
  return carved(kind, [=, &noise](const BarkSample& s, double, double) {
    const double layer = noise.noise(s.x, s.y, columns, rows);
    const double scale = noise.noise(s.x, s.y, scale_columns, scale_rows) - 0.5;
    const double margin = layer + 0.32 * scale + 0.16 * s.chip + 0.06 * s.grit - 0.49;
    const double worn = clamp(0.47 + 1.46 * s.grain + 1.27 * scale + 0.84 * s.chip);
    return BarkCut{.groove = 0.73 * fade(margin, 0.11) * worn + 0.21 * fade(scale, 0.1),
                   .lift = 0.23 * fade(margin - 0.14, 0.16) * worn + 0.34 * scale,
                   .stain = 0.17 * s.grain + 0.24 * s.chip + 0.23 * scale + 0.16 * (s.face - 0.5)};
  });
}

BarkPattern larchBark(const BarkKind& kind, const Noise& noise) {
  const bool is_fine = kind.species == "Tamarack", is_flaky = kind.species == "Japanese Larch";
  const int columns = kind.period(is_fine ? 34 : is_flaky ? 26 : 20);
  const int rows = kind.period(is_fine ? 19 : is_flaky ? 11 : 6);
  const int flake_columns = kind.period(14), flake_rows = kind.period(21);
  return carved(kind, [=, &noise](const BarkSample& s, double, double) {
    const double edge = noise.noise(s.x, s.y, columns, rows) + 0.25 * s.chip + 0.09 * s.grit - 0.51;
    const double rim = fade(edge, is_flaky ? 0.09 : 0.12) * clamp(0.71 + s.grain + 0.58 * s.chip);
    const double flake = clamp((noise.noise(s.x, s.y, flake_columns, flake_rows) + 0.1 * s.grit - 0.61) * 7);
    return BarkCut{.groove = clamp(rim * 0.91 + 0.27 * flake),
                   .lift = 0.16 * s.face + 0.11 * s.chip + (is_flaky ? 0.21 : 0.09) * fade(edge - 0.12, 0.13),
                   .stain = 0.24 * s.grain + 0.16 * s.chip - 0.17 * flake,
                   .fleck = flake};
  });
}

// The bark of bloodwoods, a mosaic that stays on the tree.
BarkPattern mosaic(const BarkKind& kind, const Noise& noise) {
  const int columns = kind.period(13), rows = kind.period(9);
  return carved(kind, [=, &noise](const BarkSample& s, double, double) {
    const double column = s.x * columns + 0.21 * s.grain + 0.06 * s.chip;
    const double row = s.y * rows + 0.54 * noise.noise(floor(column) / columns, s.y, columns, 3) + 0.075 * s.chip;
    return BarkCut{.groove = max(fade(ridge(column), 0.25), fade(ridge(row), 0.21)),
                   .lift = 0.18 * min(ridge(column), ridge(row))};
  });
}

// The nearly black outer bark of a mangrove splits across between smooth patches.
BarkPattern crossSplit(const BarkKind& kind, const Noise& noise) {
  const int columns = kind.period(9), rows = kind.period(57);
  return carved(kind, [=, &noise](const BarkSample& s, double, double) {
    const double line = noise.noise(s.x, s.y + 0.012 * s.drift, columns, rows) + 0.09 * s.grit;
    const double groove = 0.74 * fade(line - 0.52, 0.16) * clamp(0.52 + 1.68 * s.grain + s.chip);
    return BarkCut{.groove = groove, .lift = 0.085 * s.grain + 0.14 * s.chip, .stain = 0.21 * s.drift - 0.13 * groove};
  });
}

// Long fibres: ironbark, box, stringybark and other fibrous bark.
BarkPattern fibrous(const BarkKind& kind, const Noise& noise) {
  const bool is_iron = kind.type == "ironbark", is_stringy = kind.type == "stringybark", is_box = kind.type == "box";
  const int seam_columns = kind.period(is_iron ? 17 : is_box ? 23 : 31);
  const int seam_rows = kind.period(is_box ? 8 : is_iron ? 4 : 3);
  const int columns = kind.period(is_stringy ? 118 : 64), rows = kind.period(is_stringy ? 4 : 9);
  const int tear_rows = kind.period(9);
  return carved(kind, [=, &noise](const BarkSample& s, double, double) {
    const double seam = fade(noise.cells(s.x, s.y, seam_columns, seam_rows), is_iron ? 0.38 : is_box ? 0.24 : 0.2);
    const double fibres = noise.noise(s.x + 0.002 * s.grit, s.y, columns, rows);
    const double tear = fade(ridge(3 * (s.y * tear_rows) + 0.5 * s.grain + 0.1 * s.chip), 0.18);
    if (is_iron)
      return BarkCut{.groove = clamp(seam + 0.3 * fade(fibres - 0.41, 0.18) + 0.26 * tear),
                     .lift = 0.26 * s.face + 0.12 * s.chip,
                     .stain = -0.16 + 0.2 * s.grain};
    if (is_box)
      return BarkCut{.groove = max(seam, 0.65 * tear),
                     .lift = 0.16 * s.chip + 0.12 * fibres,
                     .stain = 0.1 * s.grain + 0.11 * s.face};
    const double loose = fade(fibres - 0.53, is_stringy ? 0.12 : 0.24);
    return BarkCut{.groove = clamp(seam * (is_stringy ? 0.62 : 0.35) + 0.37 * loose),
                   .lift = (is_stringy ? 0.49 : 0.29) * (fibres - 0.5) + 0.09 * s.face,
                   .stain = is_stringy ? 0.31 * s.grain + 0.22 * loose : 0.14 * s.face};
  });
}

BarkPattern scaly(const BarkKind& kind) {
  const int columns = kind.period(13), rows = kind.period(9);
  return carved(kind, [=](const BarkSample& s, double, double) {
    const double v = s.y * rows, side = ridge(s.x * columns + 0.26 * sin(v * 2 * PI));
    const double lip = ridge(v + 0.39 * square(side) + 0.22 * s.chip);
    return BarkCut{.groove = max(fade(lip, 0.26), 0.62 * fade(side, 0.23)),
                   .lift = 0.19 * s.face + 0.17 * fade(lip - 0.32, 0.31),
                   .stain = 0.14 * cos(2 * PI * v)};
  });
}

// Rows of pores on a smooth skin.
BarkPattern porous(const BarkKind& kind, const Noise& noise) {
  const bool is_satin = kind.type == "satin";
  const double strength = kind.type == "smooth" ? 0.17 : is_satin ? 0.68 : 1;
  const int columns = kind.period(is_satin ? 10 : 24), rows = kind.period(90);
  const int sheen_rows = kind.period(148), tone_rows = kind.period(92);
  return carved(kind, [=, &noise](const BarkSample& s, double, double) {
    const double yy = s.y - 0.048 * s.grain - 0.012 * s.chip + 0.01 * s.drift;
    const double lines = noise.noise(s.x, yy, columns, rows), pore = clamp((lines + 0.08 * s.grit - 0.7) * 8);
    const double rim = fade(lines - 0.7, 0.092), sheen = noise.noise(s.x, yy, 6, sheen_rows);
    return BarkCut{.groove = pore * 0.46 * strength,
                   .lift = strength * (0.1 * rim + 0.071 * sheen) + 0.065 * s.grain,
                   .stain = is_satin ? 0.23 * noise.noise(s.x, yy, 3, tone_rows) - 0.18 * pore
                                     : 0.12 * s.drift - 0.22 * pore * strength};
  });
}

// Bark that comes off in shells, sheets or ribbons.
BarkPattern shelled(const BarkKind& kind, const Noise& noise) {
  const bool is_lace = kind.type == "lace", is_sheet = kind.type == "scroll";
  const bool is_long = kind.type == "ribbon", is_pale = kind.type == "scribbly";
  const int cell_columns = kind.period(13), cell_rows = kind.period(9);
  const int columns = kind.period(is_long ? 21 : is_sheet ? 6 : 8), rows = kind.period(is_long ? 3 : is_sheet ? 14 : 7);
  return carved(kind, [=, &noise](const BarkSample& s, double, double) {
    const double patch = is_lace ? noise.cells(s.x, s.y, cell_columns, cell_rows) * 0.48 + 0.3 * s.face + 0.14 * s.grain
                                 : noise.noise(s.x, s.y, columns, rows) + 0.18 * s.chip + 0.07 * s.grit;
    const double terrace = patch * (is_lace ? 6 : is_sheet ? 3 : 4), step = ridge(terrace);
    const double layer = clamp((floor(terrace) + 0.5) / 4);
    BarkCut cut{.groove = fade(step, is_sheet ? 0.37 : 0.2) * (is_sheet ? 0.54 : is_long ? 0.39 : 0.115),
                .lift = (is_sheet ? 0.3 : is_long ? 0.18 : 0.062) * layer + 0.12 * fade(step - 0.27, 0.2),
                .stain = (layer - 0.45) * (is_pale ? 0.32 : is_long ? 0.87 : 1.12),
                .fleck = 1 - layer};
    if (is_pale) {
      // The winding gallery of a larva turns back in a narrow, broken band.
      const double v = s.y * cell_rows;
      const double line = s.x * cell_columns + 0.32 * sin(2 * PI * v) + 0.085 * sin(6 * PI * v) + 0.4 * s.grain;
      const double track = fade(ridge(line), 0.1) * clamp((noise.noise(s.x, s.y, cell_columns, 4) - 0.62) * 10);
      cut.stain -= track * 0.73;
      cut.groove += track * 0.24;
    }
    return cut;
  });
}

// What is special to a species on its own type of bark.
BarkPattern nativeBark(const BarkKind& kind, const Noise& noise) {
  const std::string_view type = kind.type, species = kind.species;
  if (tables::broadleaves(species)) {
    if (type == "smooth") return fluted(kind, noise);
    if (type == "lenticel" || type == "satin") return banded(kind, noise);
    if (type == "scroll") return curled(kind, noise);
    if (type == "lace") return patchy(kind, noise);
    if (type == "fine") return fineGrained(kind, noise);
    return crossSplit(kind, noise);
  }
  if (species == "Striped Maple" || species == "Red Snakebark Maple") return striped(kind, noise);
  if (type == "lace") return patchy(kind, noise);
  if (species == "Quaking Aspen") return aspenBark(kind, noise);
  if (species.ends_with(" Birch")) return birchBark(kind, noise);
  if (type == "fibrous") return redwoodBark(kind, noise);
  if (species == "Wollemi Pine") return knobbed(kind, noise);
  if (species == "Tamarack" || species.ends_with(" Larch")) return larchBark(kind, noise);
  return spruceBark(kind, noise);
}

}  // namespace

BarkPattern woodyBark(const BarkKind& kind, const Noise& noise) {
  const std::string_view type = kind.type, species = kind.species;
  if (type == "cork" && species == "Hackberry") return corkStacks(kind, noise);
  if (type == "block" && (species == "Red Bloodwood" || species == "Marri")) return mosaic(kind, noise);
  const auto native = std::ranges::find(native_barks, species, &NativeBark::species);
  const bool is_native = native != std::end(native_barks) && native->type == type;
  if (const auto usual = std::ranges::find(fractures, type, &Fractures::type); usual != std::end(fractures))
    return splitBark(*usual, is_native ? species : type, kind, noise);
  if (is_native) return nativeBark(kind, noise);
  if (isOneOf(type, {"ironbark", "box", "stringybark", "fibrous"})) return fibrous(kind, noise);
  if (type == "scaly") return scaly(kind);
  if (isOneOf(type, {"satin", "lenticel", "smooth"})) return porous(kind, noise);
  if (isOneOf(type, {"spotted", "lace", "scribbly", "scroll", "ribbon"})) return shelled(kind, noise);
  return {};
}

}  // namespace treegen
