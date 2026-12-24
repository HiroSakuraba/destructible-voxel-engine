// Tables of numbers and words about every species, see tools/tables.mjs.
#pragma once
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace treegen {

// What is known about one species. Things inside of things are written with a dot: "habit.root".
class Row {
 public:
  explicit operator bool() const { return !cells_.empty(); }
  bool has(std::string_view name) const { return find(name) != nullptr; }
  // The same as `row.name ?? otherwise` in JavaScript.
  double number(std::string_view name, double otherwise = 0) const;
  std::optional<double> maybe(std::string_view name) const;
  // Empty if there is none.
  std::string_view text(std::string_view name) const;
  bool is(std::string_view name, std::string_view word) const { return text(name) == word; }
  // Numbers of a list.
  std::vector<double> numbers(std::string_view name) const;

  struct Cell {
    std::string_view name, word;
    double number;
    bool is_text;
  };
  std::span<const Cell> cells() const { return cells_; }

 private:
  friend class Table;
  const Cell* find(std::string_view name) const;
  std::vector<Cell> cells_;
};

class Table {
 public:
  explicit Table(std::span<const char* const> lines);
  // An empty row if the name is unknown.
  const Row& operator[](std::string_view name) const;
  const std::vector<std::string_view>& names() const { return names_; }

 private:
  std::unordered_map<std::string_view, Row> rows_;
  std::vector<std::string_view> names_;
};

namespace tables {

const Row& recipes(std::string_view species);
const std::vector<std::string_view>& species();  // their names. The first one is `woody`, which is none
const Row& limits(std::string_view kind);      // tree, shrub, flower, fern, crop, grass, nature or rock
const Row& nature(std::string_view species);   // `nature` in nature/catalog.js
const Row& shrubs(std::string_view species);   // `shrubs` in plants/catalog.js
const Row& woody_shrubs(std::string_view species);  // `woodyShrubs` in plants/woody.js
const Row& cover(std::string_view species);    // `cover` in plants/catalog.js
const Row& country_flowers(std::string_view species);  // `countryFlowers` in plants/countries/index.js, only the form
const Row& plant_kind(std::string_view species);  // `plantKind` in plants/catalog.js, as "value"
const Row& leaf_profiles(std::string_view species);  // `foliageProfiles` in foliage.js
const Row& broadleaves(std::string_view species);    // crown and blade in plants/broadleaves.js
const Row& evergreens(std::string_view species);     // which species plants/evergreens.js knows
const Row& crowns(std::string_view species);         // `woodlandCrowns` in plants/woodlands.js
const Row& scaffolds(std::string_view species);      // `australianCrowns` in plants/australian-trees.js
const Row& fronds(std::string_view species);         // `fronds` in plants/fronds.js
const Row& country_trees(std::string_view species);  // shape in plants/countries/index.js

}  // namespace tables
}  // namespace treegen
