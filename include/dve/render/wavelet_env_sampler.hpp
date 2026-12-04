#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace dve::render {

enum class CubeFace : std::uint8_t {
  PosX = 0,
  NegX = 1,
  PosY = 2,
  NegY = 3,
  PosZ = 4,
  NegZ = 5
};

enum class EnvGuideMode : std::uint8_t {
  UniformCubemap = 0,
  ExactAliasTable = 1,
  HaarPositiveGuide = 2
};

struct EnvVec3 {
  double x = 0.0;
  double y = 0.0;
  double z = 0.0;
};

struct EnvRgb {
  double r = 0.0;
  double g = 0.0;
  double b = 0.0;

  double luminance() const noexcept {
    return 0.2126 * r + 0.7152 * g + 0.0722 * b;
  }
};

double cubeTexelSolidAngle(std::size_t faceResolution, std::size_t x, std::size_t y);

EnvVec3 cubeFaceUvToDirection(CubeFace face, double u, double v);

void directionToCubeFaceUv(const EnvVec3& dir, CubeFace& outFace, double& outU, double& outV);

std::vector<double> haar1dForward(const std::vector<double>& input);

std::vector<double> haar1dInverse(const std::vector<double>& coeffs);

std::vector<double> haar2dForward(const std::vector<double>& input, std::size_t width, std::size_t height);

std::vector<double> haar2dInverse(const std::vector<double>& coeffs, std::size_t width, std::size_t height);

struct HdrCubemap {
  std::size_t faceResolution = 0;
  std::array<std::vector<EnvRgb>, 6> faces;

  HdrCubemap() = default;
  explicit HdrCubemap(std::size_t resolution);

  EnvRgb& at(CubeFace face, std::size_t x, std::size_t y);
  const EnvRgb& at(CubeFace face, std::size_t x, std::size_t y) const;

  EnvRgb evaluateNearest(const EnvVec3& dir) const;
  EnvRgb evaluateBilinear(const EnvVec3& dir) const;
};

struct EnvSample {
  EnvVec3 direction;
  EnvRgb radiance;
  double pdfOmega = 0.0;
  CubeFace face = CubeFace::PosX;
  std::size_t x = 0;
  std::size_t y = 0;
};

struct EnvGuideConfig {
  EnvGuideMode mode = EnvGuideMode::HaarPositiveGuide;
  std::size_t retainedHaarCoeffsPerFace = 256;
  double explorationProbability = 0.05;
};

class WaveletEnvSampler {
public:
  WaveletEnvSampler(const HdrCubemap& cubemap, const EnvGuideConfig& config = {});

  EnvSample sample(double uCell, double uX, double uY) const;

  double pdfOmega(const EnvVec3& dir) const;

  const EnvGuideConfig& config() const noexcept { return config_; }
  std::size_t texelCount() const noexcept { return texelProbs_.size(); }
  double texelProbability(std::size_t linearIndex) const;

private:
  HdrCubemap cubemap_;
  EnvGuideConfig config_;
  std::vector<double> texelProbs_;
  std::vector<double> aliasProb_;
  std::vector<std::size_t> aliasIdx_;

  void buildDistribution();
  void buildAliasTable(const std::vector<double>& weights);
};

} // namespace dve::rendernamespace dve::render {
