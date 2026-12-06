#include "dve/render/wavelet_env_sampler.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>

namespace dve::render {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kFourPi = 4.0 * kPi;
constexpr double kInvSqrt2 = 0.70710678118654752440;

bool isPowerOfTwo(std::size_t n) noexcept {
  return n > 0 && (n & (n - 1)) == 0;
}

double sphericalAreaElement(double u, double v) noexcept {
  return std::atan2(u * v, std::sqrt(u * u + v * v + 1.0));
}

EnvVec3 normalizeVec3(double x, double y, double z) noexcept {
  const double lenSq = x * x + y * y + z * z;
  if (lenSq <= 0.0) {
    return EnvVec3{1.0, 0.0, 0.0};
  }
  const double invLen = 1.0 / std::sqrt(lenSq);
  return EnvVec3{x * invLen, y * invLen, z * invLen};
}

std::size_t clampTexelCoord(double unitCoord, std::size_t resolution) noexcept {
  const double clamped = std::clamp(unitCoord, -1.0, 1.0);
  const double mapped = (clamped + 1.0) * 0.5 * static_cast<double>(resolution);
  if (mapped <= 0.0) {
    return 0;
  }
  const std::size_t idx = static_cast<std::size_t>(std::floor(mapped));
  return std::min(idx, resolution - 1);
}

} // namespace

double cubeTexelSolidAngle(std::size_t faceResolution, std::size_t x, std::size_t y) {
  if (faceResolution == 0 || x >= faceResolution || y >= faceResolution) {
    throw std::out_of_range("Invalid cubemap texel coordinates");
  }
  const double invN = 2.0 / static_cast<double>(faceResolution);
  const double u0 = -1.0 + static_cast<double>(x) * invN;
  const double u1 = -1.0 + static_cast<double>(x + 1) * invN;
  const double v0 = -1.0 + static_cast<double>(y) * invN;
  const double v1 = -1.0 + static_cast<double>(y + 1) * invN;

  return sphericalAreaElement(u1, v1) - sphericalAreaElement(u0, v1) -
         sphericalAreaElement(u1, v0) + sphericalAreaElement(u0, v0);
}

EnvVec3 cubeFaceUvToDirection(CubeFace face, double u, double v) {
  switch (face) {
    case CubeFace::PosX:
      return normalizeVec3(1.0, v, -u);
    case CubeFace::NegX:
      return normalizeVec3(-1.0, v, u);
    case CubeFace::PosY:
      return normalizeVec3(u, 1.0, -v);
    case CubeFace::NegY:
      return normalizeVec3(u, -1.0, v);
    case CubeFace::PosZ:
      return normalizeVec3(u, v, 1.0);
    case CubeFace::NegZ:
      return normalizeVec3(-u, v, -1.0);
  }
  return EnvVec3{1.0, 0.0, 0.0};
}

void directionToCubeFaceUv(const EnvVec3& dir, CubeFace& outFace, double& outU, double& outV) {
  const double ax = std::abs(dir.x);
  const double ay = std::abs(dir.y);
  const double az = std::abs(dir.z);

  if (ax == 0.0 && ay == 0.0 && az == 0.0) {
    outFace = CubeFace::PosX;
    outU = 0.0;
    outV = 0.0;
    return;
  }

  if (ax >= ay && ax >= az) {
    if (dir.x >= 0.0) {
      outFace = CubeFace::PosX;
      outU = -dir.z / ax;
      outV = dir.y / ax;
    } else {
      outFace = CubeFace::NegX;
      outU = dir.z / ax;
      outV = dir.y / ax;
    }
  } else if (ay >= ax && ay >= az) {
    if (dir.y >= 0.0) {
      outFace = CubeFace::PosY;
      outU = dir.x / ay;
      outV = -dir.z / ay;
    } else {
      outFace = CubeFace::NegY;
      outU = dir.x / ay;
      outV = dir.z / ay;
    }
  } else {
    if (dir.z >= 0.0) {
      outFace = CubeFace::PosZ;
      outU = dir.x / az;
      outV = dir.y / az;
    } else {
      outFace = CubeFace::NegZ;
      outU = -dir.x / az;
      outV = dir.y / az;
    }
  }

  outU = std::clamp(outU, -1.0, 1.0);
  outV = std::clamp(outV, -1.0, 1.0);
}

std::vector<double> haar1dForward(const std::vector<double>& input) {
  const std::size_t n = input.size();
  if (n == 0) {
    return {};
  }
  if (!isPowerOfTwo(n)) {
    throw std::invalid_argument("haar1dForward requires power-of-two length");
  }
  std::vector<double> data = input;
  std::vector<double> temp(n, 0.0);

  for (std::size_t len = n; len > 1; len /= 2) {
    const std::size_t half = len / 2;
    for (std::size_t i = 0; i < half; ++i) {
      const double a = data[2 * i];
      const double b = data[2 * i + 1];
      temp[i] = (a + b) * kInvSqrt2;
      temp[half + i] = (a - b) * kInvSqrt2;
    }
    for (std::size_t i = 0; i < len; ++i) {
      data[i] = temp[i];
    }
  }
  return data;
}

std::vector<double> haar1dInverse(const std::vector<double>& coeffs) {
  const std::size_t n = coeffs.size();
  if (n == 0) {
    return {};
  }
  if (!isPowerOfTwo(n)) {
    throw std::invalid_argument("haar1dInverse requires power-of-two length");
  }
  std::vector<double> data = coeffs;
  std::vector<double> temp(n, 0.0);

  for (std::size_t len = 2; len <= n; len *= 2) {
    const std::size_t half = len / 2;
    for (std::size_t i = 0; i < half; ++i) {
      const double avg = data[i];
      const double diff = data[half + i];
      temp[2 * i] = (avg + diff) * kInvSqrt2;
      temp[2 * i + 1] = (avg - diff) * kInvSqrt2;
    }
    for (std::size_t i = 0; i < len; ++i) {
      data[i] = temp[i];
    }
  }
  return data;
}

std::vector<double> haar2dForward(const std::vector<double>& input, std::size_t width, std::size_t height) {
  if (!isPowerOfTwo(width) || !isPowerOfTwo(height)) {
    throw std::invalid_argument("haar2dForward requires power-of-two dimensions");
  }
  if (input.size() != width * height) {
    throw std::invalid_argument("haar2dForward input size mismatch");
  }
  std::vector<double> data = input;
  std::vector<double> row(width, 0.0);
  for (std::size_t y = 0; y < height; ++y) {
    for (std::size_t x = 0; x < width; ++x) {
      row[x] = data[y * width + x];
    }
    const std::vector<double> transformed = haar1dForward(row);
    for (std::size_t x = 0; x < width; ++x) {
      data[y * width + x] = transformed[x];
    }
  }

  std::vector<double> col(height, 0.0);
  for (std::size_t x = 0; x < width; ++x) {
    for (std::size_t y = 0; y < height; ++y) {
      col[y] = data[y * width + x];
    }
    const std::vector<double> transformed = haar1dForward(col);
    for (std::size_t y = 0; y < height; ++y) {
      data[y * width + x] = transformed[y];
    }
  }
  return data;
}

std::vector<double> haar2dInverse(const std::vector<double>& coeffs, std::size_t width, std::size_t height) {
  if (!isPowerOfTwo(width) || !isPowerOfTwo(height)) {
    throw std::invalid_argument("haar2dInverse requires power-of-two dimensions");
  }
  if (coeffs.size() != width * height) {
    throw std::invalid_argument("haar2dInverse input size mismatch");
  }
  std::vector<double> data = coeffs;
  std::vector<double> col(height, 0.0);
  for (std::size_t x = 0; x < width; ++x) {
    for (std::size_t y = 0; y < height; ++y) {
      col[y] = data[y * width + x];
    }
    const std::vector<double> invCol = haar1dInverse(col);
    for (std::size_t y = 0; y < height; ++y) {
      data[y * width + x] = invCol[y];
    }
  }

  std::vector<double> row(width, 0.0);
  for (std::size_t y = 0; y < height; ++y) {
    for (std::size_t x = 0; x < width; ++x) {
      row[x] = data[y * width + x];
    }
    const std::vector<double> invRow = haar1dInverse(row);
    for (std::size_t x = 0; x < width; ++x) {
      data[y * width + x] = invRow[x];
    }
  }
  return data;
}

HdrCubemap::HdrCubemap(std::size_t resolution) : faceResolution(resolution) {
  const std::size_t count = resolution * resolution;
  for (auto& face : faces) {
    face.assign(count, EnvRgb{});
  }
}

EnvRgb& HdrCubemap::at(CubeFace face, std::size_t x, std::size_t y) {
  if (faceResolution == 0 || x >= faceResolution || y >= faceResolution) {
    throw std::out_of_range("HdrCubemap::at out of range");
  }
  return faces[static_cast<std::size_t>(face)][y * faceResolution + x];
}

const EnvRgb& HdrCubemap::at(CubeFace face, std::size_t x, std::size_t y) const {
  if (faceResolution == 0 || x >= faceResolution || y >= faceResolution) {
    throw std::out_of_range("HdrCubemap::at out of range");
  }
  return faces[static_cast<std::size_t>(face)][y * faceResolution + x];
}

EnvRgb HdrCubemap::evaluateNearest(const EnvVec3& dir) const {
  if (faceResolution == 0) {
    return EnvRgb{};
  }
  CubeFace face = CubeFace::PosX;
  double u = 0.0;
  double v = 0.0;
  directionToCubeFaceUv(dir, face, u, v);
  const std::size_t x = clampTexelCoord(u, faceResolution);
  const std::size_t y = clampTexelCoord(v, faceResolution);
  return at(face, x, y);
}

EnvRgb HdrCubemap::evaluateBilinear(const EnvVec3& dir) const {
  if (faceResolution == 0) {
    return EnvRgb{};
  }
  CubeFace face = CubeFace::PosX;
  double u = 0.0;
  double v = 0.0;
  directionToCubeFaceUv(dir, face, u, v);

  const double fx = (u + 1.0) * 0.5 * static_cast<double>(faceResolution) - 0.5;
  const double fy = (v + 1.0) * 0.5 * static_cast<double>(faceResolution) - 0.5;

  const double maxCoord = static_cast<double>(faceResolution - 1);
  const double cx = std::clamp(fx, 0.0, maxCoord);
  const double cy = std::clamp(fy, 0.0, maxCoord);

  const std::size_t x0 = static_cast<std::size_t>(std::floor(cx));
  const std::size_t y0 = static_cast<std::size_t>(std::floor(cy));
  const std::size_t x1 = std::min(x0 + 1, faceResolution - 1);
  const std::size_t y1 = std::min(y0 + 1, faceResolution - 1);

  const double tx = cx - static_cast<double>(x0);
  const double ty = cy - static_cast<double>(y0);

  const EnvRgb& c00 = at(face, x0, y0);
  const EnvRgb& c10 = at(face, x1, y0);
  const EnvRgb& c01 = at(face, x0, y1);
  const EnvRgb& c11 = at(face, x1, y1);

  auto lerp = [](double a, double b, double t) -> double { return a + (b - a) * t; };
  const double r0 = lerp(c00.r, c10.r, tx);
  const double g0 = lerp(c00.g, c10.g, tx);
  const double b0 = lerp(c00.b, c10.b, tx);
  const double r1 = lerp(c01.r, c11.r, tx);
  const double g1 = lerp(c01.g, c11.g, tx);
  const double b1 = lerp(c01.b, c11.b, tx);

  return EnvRgb{lerp(r0, r1, ty), lerp(g0, g1, ty), lerp(b0, b1, ty)};
}

WaveletEnvSampler::WaveletEnvSampler(const HdrCubemap& cubemap, const EnvGuideConfig& config)
    : cubemap_(cubemap), config_(config) {
  if (!isPowerOfTwo(cubemap_.faceResolution)) {
    throw std::invalid_argument("WaveletEnvSampler requires power-of-two cubemap face resolution");
  }
  for (const auto& face : cubemap_.faces) {
    if (face.size() != cubemap_.faceResolution * cubemap_.faceResolution) {
      throw std::invalid_argument("WaveletEnvSampler cubemap face size mismatch");
    }
  }
  buildDistribution();
}

void WaveletEnvSampler::buildDistribution() {
  const std::size_t n = cubemap_.faceResolution;
  const std::size_t faceTexels = n * n;
  const std::size_t totalTexels = 6 * faceTexels;

  std::vector<double> solidAngles(totalTexels, 0.0);
  for (std::size_t y = 0; y < n; ++y) {
    for (std::size_t x = 0; x < n; ++x) {
      const double omega = cubeTexelSolidAngle(n, x, y);
      for (std::size_t f = 0; f < 6; ++f) {
        solidAngles[f * faceTexels + y * n + x] = omega;
      }
    }
  }

  std::vector<double> prior(totalTexels, 0.0);
  for (std::size_t i = 0; i < totalTexels; ++i) {
    prior[i] = solidAngles[i] / kFourPi;
  }

  texelProbs_.assign(totalTexels, 0.0);

  if (config_.mode == EnvGuideMode::UniformCubemap) {
    texelProbs_ = prior;
  } else if (config_.mode == EnvGuideMode::ExactAliasTable) {
    std::vector<double> exactWeights(totalTexels, 0.0);
    double sumExact = 0.0;
    for (std::size_t f = 0; f < 6; ++f) {
      for (std::size_t i = 0; i < faceTexels; ++i) {
        const double lum = std::max(0.0, cubemap_.faces[f][i].luminance());
        const double w = lum * solidAngles[f * faceTexels + i];
        exactWeights[f * faceTexels + i] = w;
        sumExact += w;
      }
    }
    const double eps = std::clamp(config_.explorationProbability, 0.0, 1.0);
    if (sumExact <= 0.0) {
      texelProbs_ = prior;
    } else {
      for (std::size_t i = 0; i < totalTexels; ++i) {
        texelProbs_[i] = (1.0 - eps) * (exactWeights[i] / sumExact) + eps * prior[i];
      }
    }
  } else {
    std::vector<double> positiveMass(totalTexels, 0.0);
    double sumMass = 0.0;

    const std::size_t keepCount = std::min(config_.retainedHaarCoeffsPerFace, faceTexels);
    std::vector<std::size_t> order(faceTexels);

    for (std::size_t f = 0; f < 6; ++f) {
      std::vector<double> signal(faceTexels, 0.0);
      for (std::size_t i = 0; i < faceTexels; ++i) {
        const double lum = std::max(0.0, cubemap_.faces[f][i].luminance());
        signal[i] = lum * solidAngles[f * faceTexels + i];
      }

      std::vector<double> coeffs = haar2dForward(signal, n, n);
      if (keepCount < faceTexels) {
        std::iota(order.begin(), order.end(), 0);
        if (keepCount > 0) {
          std::nth_element(
              order.begin(),
              order.begin() + static_cast<std::ptrdiff_t>(keepCount),
              order.end(),
              [&coeffs](std::size_t a, std::size_t b) {
                return std::abs(coeffs[a]) > std::abs(coeffs[b]);
              });
        }
        std::vector<double> filtered(faceTexels, 0.0);
        for (std::size_t k = 0; k < keepCount; ++k) {
          filtered[order[k]] = coeffs[order[k]];
        }
        coeffs = std::move(filtered);
      }

      const std::vector<double> reconstructed = haar2dInverse(coeffs, n, n);
      for (std::size_t i = 0; i < faceTexels; ++i) {
        const double clamped = std::max(0.0, reconstructed[i]);
        positiveMass[f * faceTexels + i] = clamped;
        sumMass += clamped;
      }
    }

    const double eps = std::clamp(config_.explorationProbability, 0.0, 1.0);
    if (sumMass <= 0.0) {
      texelProbs_ = prior;
    } else {
      for (std::size_t i = 0; i < totalTexels; ++i) {
        texelProbs_[i] = (1.0 - eps) * (positiveMass[i] / sumMass) + eps * prior[i];
      }
    }
  }

  double totalProb = 0.0;
  for (double p : texelProbs_) {
    totalProb += p;
  }
  if (totalProb <= 0.0) {
    texelProbs_ = prior;
  } else {
    const double invTotal = 1.0 / totalProb;
    for (double& p : texelProbs_) {
      p *= invTotal;
    }
  }

  buildAliasTable(texelProbs_);
}

void WaveletEnvSampler::buildAliasTable(const std::vector<double>& weights) {
  const std::size_t n = weights.size();
  aliasProb_.assign(n, 1.0);
  aliasIdx_.assign(n, 0);
  if (n == 0) {
    return;
  }

  std::vector<double> scaled(n, 0.0);
  std::vector<std::size_t> small;
  std::vector<std::size_t> large;
  small.reserve(n);
  large.reserve(n);

  for (std::size_t i = 0; i < n; ++i) {
    scaled[i] = weights[i] * static_cast<double>(n);
    if (scaled[i] < 1.0) {
      small.push_back(i);
    } else {
      large.push_back(i);
    }
  }

  while (!small.empty() && !large.empty()) {
    const std::size_t s = small.back();
    small.pop_back();
    const std::size_t l = large.back();
    large.pop_back();

    aliasProb_[s] = scaled[s];
    aliasIdx_[s] = l;
    scaled[l] = (scaled[l] + scaled[s]) - 1.0;

    if (scaled[l] < 1.0) {
      small.push_back(l);
    } else {
      large.push_back(l);
    }
  }

  while (!large.empty()) {
    const std::size_t l = large.back();
    large.pop_back();
    aliasProb_[l] = 1.0;
    aliasIdx_[l] = l;
  }
  while (!small.empty()) {
    const std::size_t s = small.back();
    small.pop_back();
    aliasProb_[s] = 1.0;
    aliasIdx_[s] = s;
  }
}

EnvSample WaveletEnvSampler::sample(double uCell, double uX, double uY) const {
  const std::size_t n = cubemap_.faceResolution;
  const std::size_t faceTexels = n * n;
  const std::size_t totalTexels = 6 * faceTexels;

  const double c = std::clamp(uCell, 0.0, 0.999999999999);
  const double rx = std::clamp(uX, 0.0, 0.999999999999);
  const double ry = std::clamp(uY, 0.0, 0.999999999999);

  const double scaled = c * static_cast<double>(totalTexels);
  const std::size_t idx = std::min(static_cast<std::size_t>(scaled), totalTexels - 1);
  const double frac = scaled - static_cast<double>(idx);
  const std::size_t chosen = (frac < aliasProb_[idx]) ? idx : aliasIdx_[idx];

  const std::size_t faceIdx = chosen / faceTexels;
  const std::size_t rem = chosen % faceTexels;
  const std::size_t y = rem / n;
  const std::size_t x = rem % n;
  const CubeFace face = static_cast<CubeFace>(faceIdx);

  const double invN = 2.0 / static_cast<double>(n);
  const double u = -1.0 + (static_cast<double>(x) + rx) * invN;
  const double v = -1.0 + (static_cast<double>(y) + ry) * invN;

  const EnvVec3 dir = cubeFaceUvToDirection(face, u, v);
  const double duDv = invN * invN;
  const double r2 = 1.0 + u * u + v * v;
  const double jacobianInv = r2 * std::sqrt(r2);
  const double pdf = (texelProbs_[chosen] / duDv) * jacobianInv;

  EnvSample out;
  out.direction = dir;
  out.radiance = cubemap_.at(face, x, y);
  out.pdfOmega = pdf;
  out.face = face;
  out.x = x;
  out.y = y;
  return out;
}

double WaveletEnvSampler::pdfOmega(const EnvVec3& dir) const {
  const std::size_t n = cubemap_.faceResolution;
  CubeFace face = CubeFace::PosX;
  double u = 0.0;
  double v = 0.0;
  directionToCubeFaceUv(dir, face, u, v);

  const std::size_t x = clampTexelCoord(u, n);
  const std::size_t y = clampTexelCoord(v, n);
  const std::size_t chosen = static_cast<std::size_t>(face) * (n * n) + y * n + x;

  const double invN = 2.0 / static_cast<double>(n);
  const double duDv = invN * invN;
  const double r2 = 1.0 + u * u + v * v;
  const double jacobianInv = r2 * std::sqrt(r2);
  return (texelProbs_[chosen] / duDv) * jacobianInv;
}

double WaveletEnvSampler::texelProbability(std::size_t linearIndex) const {
  if (linearIndex >= texelProbs_.size()) {
    throw std::out_of_range("texelProbability index out of range");
  }
  return texelProbs_[linearIndex];
}

} // namespace dve::render
