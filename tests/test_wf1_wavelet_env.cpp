#include "dve/render/wavelet_env_sampler.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace dve::render;

constexpr double kPi = 3.14159265358979323846;
constexpr double kFourPi = 4.0 * kPi;

void require(bool condition, const std::string& message) {
  if (!condition) {
    throw std::runtime_error("TEST FAILED: " + message);
  }
}

double dotVec3(const EnvVec3& a, const EnvVec3& b) noexcept {
  return a.x * b.x + a.y * b.y + a.z * b.z;
}

double lengthVec3(const EnvVec3& a) noexcept {
  return std::sqrt(dotVec3(a, a));
}

void testSolidAngleSum() {
  for (std::size_t res : {8u, 16u, 32u}) {
    double total = 0.0;
    for (std::size_t y = 0; y < res; ++y) {
      for (std::size_t x = 0; x < res; ++x) {
        const double w = cubeTexelSolidAngle(res, x, y);
        require(w > 0.0, "Texel solid angle must be positive");
        total += 6.0 * w;
      }
    }
    require(std::abs(total - kFourPi) < 1e-11, "Total cubemap solid angle must equal 4*pi");
  }
}

void testFaceDirectionRoundTripAndSeams() {
  const std::vector<CubeFace> faces = {
      CubeFace::PosX, CubeFace::NegX, CubeFace::PosY,
      CubeFace::NegY, CubeFace::PosZ, CubeFace::NegZ};

  for (CubeFace face : faces) {
    for (int iy = -3; iy <= 3; ++iy) {
      for (int ix = -3; ix <= 3; ++ix) {
        const double u = static_cast<double>(ix) * 0.25;
        const double v = static_cast<double>(iy) * 0.25;
        const EnvVec3 dir = cubeFaceUvToDirection(face, u, v);
        require(std::abs(lengthVec3(dir) - 1.0) < 1e-12, "Direction must be unit length");

        CubeFace outFace = CubeFace::PosX;
        double outU = 0.0;
        double outV = 0.0;
        directionToCubeFaceUv(dir, outFace, outU, outV);
        require(outFace == face, "Round-trip face mismatch");
        require(std::abs(outU - u) < 1e-12 && std::abs(outV - v) < 1e-12,
                "Round-trip UV mismatch");
      }
    }
  }

  for (int i = -4; i <= 4; ++i) {
    const double t = static_cast<double>(i) * 0.25;
    // PosZ right edge (u=1, v=t) == PosX left edge (u=-1, v=t)
    const EnvVec3 pzRight = cubeFaceUvToDirection(CubeFace::PosZ, 1.0, t);
    const EnvVec3 pxLeft = cubeFaceUvToDirection(CubeFace::PosX, -1.0, t);
    require(dotVec3(pzRight, pxLeft) > 1.0 - 1e-12, "Seam mismatch PosZ/PosX");

    // PosZ top edge (u=t, v=1) == PosY bottom edge (u=t, v=-1)
    const EnvVec3 pzTop = cubeFaceUvToDirection(CubeFace::PosZ, t, 1.0);
    const EnvVec3 pyBottom = cubeFaceUvToDirection(CubeFace::PosY, t, -1.0);
    require(dotVec3(pzTop, pyBottom) > 1.0 - 1e-12, "Seam mismatch PosZ/PosY");

    // NegZ right edge (u=1, v=t) == NegX left edge (u=-1, v=t)
    const EnvVec3 nzRight = cubeFaceUvToDirection(CubeFace::NegZ, 1.0, t);
    const EnvVec3 nxLeft = cubeFaceUvToDirection(CubeFace::NegX, -1.0, t);
    require(dotVec3(nzRight, nxLeft) > 1.0 - 1e-12, "Seam mismatch NegZ/NegX");

    // PosX top edge (u=t, v=1) == PosY right edge (u=1, v=t)
    const EnvVec3 pxTop = cubeFaceUvToDirection(CubeFace::PosX, t, 1.0);
    const EnvVec3 pyRight = cubeFaceUvToDirection(CubeFace::PosY, 1.0, t);
    require(dotVec3(pxTop, pyRight) > 1.0 - 1e-12, "Seam mismatch PosX/PosY");
  }
}

void testHaarParsevalAndRoundTrip() {
  const std::vector<double> vec1d = {1.5, -2.25, 0.75, 4.0, -0.5, 3.25, 1.0, -1.75};
  const std::vector<double> c1d = haar1dForward(vec1d);
  const std::vector<double> r1d = haar1dInverse(c1d);
  double eIn1 = 0.0;
  double eOut1 = 0.0;
  for (std::size_t i = 0; i < vec1d.size(); ++i) {
    eIn1 += vec1d[i] * vec1d[i];
    eOut1 += c1d[i] * c1d[i];
    require(std::abs(vec1d[i] - r1d[i]) < 1e-12, "1D Haar inverse round-trip failed");
  }
  require(std::abs(eIn1 - eOut1) < 1e-11, "1D Haar Parseval energy mismatch");

  const std::size_t w = 16;
  const std::size_t h = 16;
  std::vector<double> img(w * h, 0.0);
  double eIn2 = 0.0;
  for (std::size_t y = 0; y < h; ++y) {
    for (std::size_t x = 0; x < w; ++x) {
      const double val = std::sin(0.3 * static_cast<double>(x)) + 0.5 * static_cast<double>(y);
      img[y * w + x] = val;
      eIn2 += val * val;
    }
  }

  const std::vector<double> coeffs2d = haar2dForward(img, w, h);
  double eOut2 = 0.0;
  for (double c : coeffs2d) {
    eOut2 += c * c;
  }
  require(std::abs(eIn2 - eOut2) < 1e-10, "2D Haar Parseval energy mismatch");

  const std::vector<double> recon2d = haar2dInverse(coeffs2d, w, h);
  for (std::size_t i = 0; i < img.size(); ++i) {
    require(std::abs(img[i] - recon2d[i]) < 1e-10, "2D Haar inverse round-trip failed");
  }
}

void testWhiteDomeUnbiasedness() {
  const double radiance = 2.5;
  HdrCubemap whiteDome(16);
  for (auto& face : whiteDome.faces) {
    for (auto& texel : face) {
      texel = EnvRgb{radiance, radiance, radiance};
    }
  }

  const EnvVec3 normal{0.0, 1.0, 0.0};
  const double expectedIrradiance = kPi * radiance;
  const std::size_t sampleCount = 40000;

  for (EnvGuideMode mode :
       {EnvGuideMode::UniformCubemap, EnvGuideMode::ExactAliasTable, EnvGuideMode::HaarPositiveGuide}) {
    EnvGuideConfig cfg;
    cfg.mode = mode;
    cfg.retainedHaarCoeffsPerFace = 64;
    cfg.explorationProbability = 0.05;

    WaveletEnvSampler sampler(whiteDome, cfg);
    std::mt19937_64 rng(42 + static_cast<std::uint64_t>(mode));
    std::uniform_real_distribution<double> dist(0.0, 1.0);

    double sum = 0.0;
    for (std::size_t i = 0; i < sampleCount; ++i) {
      const EnvSample s = sampler.sample(dist(rng), dist(rng), dist(rng));
      require(s.pdfOmega > 0.0, "Sample PDF must be strictly positive");
      const double pdfCheck = sampler.pdfOmega(s.direction);
      require(std::abs(s.pdfOmega - pdfCheck) < 1e-9 * std::max(1.0, s.pdfOmega),
              "Sample pdfOmega must match pdfOmega(direction)");
      const double cosTheta = std::max(0.0, dotVec3(s.direction, normal));
      sum += (s.radiance.r * cosTheta) / s.pdfOmega;
    }

    const double estimate = sum / static_cast<double>(sampleCount);
    const double relErr = std::abs(estimate - expectedIrradiance) / expectedIrradiance;
    require(relErr < 0.025, "White dome irradiance estimate must be unbiased within 2.5%");
  }
}

HdrCubemap buildSunspotCathedralCubemap() {
  const std::size_t res = 32;
  HdrCubemap map(res);
  for (auto& face : map.faces) {
    for (auto& texel : face) {
      texel = EnvRgb{0.05, 0.05, 0.08};
    }
  }

  // Intense compact sunspot on PosY
  for (std::size_t y = 15; y <= 16; ++y) {
    for (std::size_t x = 15; x <= 16; ++x) {
      map.at(CubeFace::PosY, x, y) = EnvRgb{5000.0, 4500.0, 3500.0};
    }
  }

  // Cathedral stained-glass window on PosZ
  for (std::size_t y = 16; y <= 27; ++y) {
    for (std::size_t x = 13; x <= 18; ++x) {
      map.at(CubeFace::PosZ, x, y) = EnvRgb{180.0, 120.0, 260.0};
    }
  }

  return map;
}

struct Stats {
  double mean = 0.0;
  double variance = 0.0;
};

Stats measureIrradianceStats(const WaveletEnvSampler& sampler,
                             const EnvVec3& normal,
                             std::size_t sampleCount,
                             std::uint64_t seed) {
  std::mt19937_64 rng(seed);
  std::uniform_real_distribution<double> dist(0.0, 1.0);

  double mean = 0.0;
  double m2 = 0.0;
  for (std::size_t i = 0; i < sampleCount; ++i) {
    const EnvSample s = sampler.sample(dist(rng), dist(rng), dist(rng));
    const double cosTheta = std::max(0.0, dotVec3(s.direction, normal));
    const double val = (s.radiance.luminance() * cosTheta) / s.pdfOmega;
    const double delta = val - mean;
    mean += delta / static_cast<double>(i + 1);
    const double delta2 = val - mean;
    m2 += delta * delta2;
  }

  return Stats{mean, m2 / static_cast<double>(sampleCount - 1)};
}

void testHdrVarianceReduction() {
  const HdrCubemap hdr = buildSunspotCathedralCubemap();
  const double invSqrt2 = 1.0 / std::sqrt(2.0);
  const EnvVec3 normal{0.0, invSqrt2, invSqrt2};
  const std::size_t sampleCount = 30000;

  EnvGuideConfig uniformCfg;
  uniformCfg.mode = EnvGuideMode::UniformCubemap;
  WaveletEnvSampler uniformSampler(hdr, uniformCfg);

  EnvGuideConfig exactCfg;
  exactCfg.mode = EnvGuideMode::ExactAliasTable;
  exactCfg.explorationProbability = 0.02;
  WaveletEnvSampler exactSampler(hdr, exactCfg);

  EnvGuideConfig haarCfg;
  haarCfg.mode = EnvGuideMode::HaarPositiveGuide;
  haarCfg.retainedHaarCoeffsPerFace = 256;
  haarCfg.explorationProbability = 0.02;
  WaveletEnvSampler haarSampler(hdr, haarCfg);

  const Stats uniformStats = measureIrradianceStats(uniformSampler, normal, sampleCount, 1001);
  const Stats exactStats = measureIrradianceStats(exactSampler, normal, sampleCount, 1002);
  const Stats haarStats = measureIrradianceStats(haarSampler, normal, sampleCount, 1003);

  const double exactReduction = uniformStats.variance / exactStats.variance;
  const double haarReduction = uniformStats.variance / haarStats.variance;

  std::cout << "Uniform var=" << uniformStats.variance << " mean=" << uniformStats.mean << "\n";
  std::cout << "ExactAlias var=" << exactStats.variance << " mean=" << exactStats.mean
            << " reduction=" << exactReduction << "x\n";
  std::cout << "Haar-256 var=" << haarStats.variance << " mean=" << haarStats.mean
            << " reduction=" << haarReduction << "x\n";

  require(exactReduction > 20.0, "ExactAlias variance reduction must exceed 20x");
  require(haarReduction > 15.0, "Haar-256 variance reduction must exceed 15x");

  const double relDiff = std::abs(exactStats.mean - haarStats.mean) / std::max(1e-9, exactStats.mean);
  require(relDiff < 0.03, "ExactAlias and Haar-256 irradiance means must agree within 3%");
}

} // namespace

int main() {
  try {
    testSolidAngleSum();
    testFaceDirectionRoundTripAndSeams();
    testHaarParsevalAndRoundTrip();
    testWhiteDomeUnbiasedness();
    testHdrVarianceReduction();
    std::cout << "All WF-1 wavelet environment sampler tests passed.\n";
    return 0;
  } catch (const std::exception& ex) {
    std::cerr << ex.what() << "\n";
    return 1;
  }
}
