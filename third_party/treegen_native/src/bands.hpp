// Spreads the rows of a picture over all cores.
#pragma once
#include <cstdint>
#include <algorithm>
#include <atomic>
#include <future>
#include <thread>
#include <vector>

namespace treegen {

// How many threads a single plant may use. Zero means as many as there are cores.
inline std::atomic<unsigned> threads_per_plant = 0;

inline int threadsPerPlant() {
  const unsigned chosen = threads_per_plant;
  return int(chosen ? chosen : std::max(1u, std::thread::hardware_concurrency()));
}

// Calls work(from, to) for bands of rows that together make up those from `first` to `last`. Every band runs on a
// thread of its own, so what it changes has to be its own too. Small pictures stay on this one.
template <typename Work>
void inBands(int first, int last, const Work& work) {
  const int rows = last - first, bands = std::clamp(rows / 64, 1, threadsPerPlant());
  const auto start = [&](int band) { return first + int(int64_t(rows) * band / bands); };
  std::vector<std::future<void>> others;
  for (int band = 1; band < bands; band++)
    others.push_back(std::async(std::launch::async, [&, band] { work(start(band), start(band + 1)); }));
  work(first, start(1));
  for (auto& other : others) other.get();
}

}  // namespace treegen
