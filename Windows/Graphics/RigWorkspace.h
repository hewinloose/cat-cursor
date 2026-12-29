#pragma once
#include "../Core/CatSkeleton.h"
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace cat {

/// Pure native port of macOS `CatRenderer.swift` private `RigWorkspace` (lines 104-921):
/// thread-local reusable SDF & ellipsoid scratch workspace. Host creates one instance
/// per thread on the heap; no drawing logic lives here.
struct RigWorkspace {
    // High detail: 111 base ellipsoids + 17 chest, 32 head and 28 tail tuft samples.
    static constexpr int maxEllipsoids = 192;
    static constexpr int numDirs = 48;
    static constexpr int partBody = 0;
    static constexpr int partTail = 5;
    static constexpr int partSkull = 6;
    static constexpr int partEarL = 7;
    static constexpr int partEarR = 8;
    static constexpr double sdfPad = 7.0;
    static constexpr float sdfFar = 30.0f;

    struct Span {
        int part;
        int a;
        int b;
        int rim;
        bool sharpenTip = false;
    };

    // Precomputed unit circle directions (48 angles)
    std::array<double, numDirs> cosDir{};
    std::array<double, numDirs> sinDir{};

    // Ellipsoid arrays (`IA` entries)
    int count = 0;
    std::vector<Span> spans;
    int chestAt = 0;
    // Normalized position along the original tail, including off-axis fur samples.
    std::array<double, maxEllipsoids> tailU{};

    std::array<uint8_t, maxEllipsoids> part{};
    std::array<double, maxEllipsoids> wy{};
    std::array<double, maxEllipsoids> cx{};
    std::array<double, maxEllipsoids> cy{};
    std::array<double, maxEllipsoids> cz{};
    std::array<double, maxEllipsoids> rad2{};
    std::array<double, maxEllipsoids> approxR{};
    std::array<double, maxEllipsoids> cxx{};
    std::array<double, maxEllipsoids> cxy{};
    std::array<double, maxEllipsoids> cyy{};
    std::array<double, maxEllipsoids> cxz{};
    std::array<double, maxEllipsoids> cyz{};
    std::array<double, maxEllipsoids> inv00{};
    std::array<double, maxEllipsoids> inv01{};
    std::array<double, maxEllipsoids> inv11{};
    std::array<double, maxEllipsoids> dzx{};
    std::array<double, maxEllipsoids> dzy{};
    std::array<double, maxEllipsoids> zVar{};

    // Shadow ellipse arrays
    std::array<double, maxEllipsoids> shX{};
    std::array<double, maxEllipsoids> shZ{};
    std::array<double, maxEllipsoids> shXX{};
    std::array<double, maxEllipsoids> shXZ{};
    std::array<double, maxEllipsoids> shZZ{};
    std::array<double, maxEllipsoids> shMinR{};

    // Projected directional support caches (`maxEllipsoids * 48`)
    std::array<double, maxEllipsoids * numDirs> supX{};
    std::array<double, maxEllipsoids * numDirs> supY{};
    std::array<double, maxEllipsoids * numDirs> supD{};
    std::array<double, maxEllipsoids * numDirs> supAux{};

    // SDF grid buffers
    int gridW = 0;
    int gridH = 0;
    double gridX0 = 0;
    double gridY0 = 0;
    double gridStep = 1.0;
    int gridCap = 0;

    std::vector<std::vector<float>> partSDF;
    std::vector<float> mergedSDF;
    std::vector<float> sharpSDF;
    std::vector<float> blurTmp;
    std::vector<int32_t> msNext;

    RigWorkspace();

    void ensureGrid(double scale);

    int pushEllipsoid(
        int partId,
        Vec3 r,
        double inXX,
        double inXY,
        double inXZ,
        double inYY,
        double inYZ,
        double inZZ,
        std::optional<double> floorY = std::nullopt);

    void buildEllipsoids(const SolvedCatRig& rig, const CatPose& pose, bool hi);

    /// Precomputes directional ellipse support projections (`bq` in `rig.js`).
    void projectSupports(int dirStep);

    /// Front-most ellipsoid ray-hit depth at 2D rig coordinate `(x, y)` excluding bitmask `skipMask` (`hq` in `rig.js`).
    double depthAt(double x, double y, int skipMask) const;

    /// Stamps the 2D signed distance of the capsule/hull between ellipsoids `r` and `y` onto `grid` (`zA` in `rig.js`).
    void stampSegmentSDF(
        std::vector<float>& grid,
        int r,
        int y,
        int dirStep,
        double smoothK,
        double shrink = 0);

    std::array<int, 4> partBounds(int partId) const;

    /// Separable `[1, 2, 1] / 4` box blur (`_q` in `rig.js`).
    void blurGrid(
        std::vector<float>& grid,
        int passes,
        std::optional<std::array<int, 4>> bounds = std::nullopt);

    /// Builds and smoothly blends the 9-part SDF fields into `mergedSDF` (`bA` in `rig.js`).
    void evaluateSDF(double scale, int dirStep, const SolvedCatRig& rig, const CatPose& pose);

    /// Marching Squares iso-contour extractor + Laplacian smoothing (`Pq` in `rig.js`).
    /// Returns flat `x, y` point lists per loop, exactly like Swift `[[Double]]`.
    std::vector<std::vector<double>> marchingSquares(
        const std::vector<float>& grid,
        float iso,
        int smoothPasses,
        std::optional<std::array<int, 4>> bounds = std::nullopt);
};

} // namespace cat
