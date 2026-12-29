#include "RigWorkspace.h"
#include <algorithm>
#include <cassert>
#include <cmath>

namespace cat {

RigWorkspace::RigWorkspace() {
    const double tau2 = pi * 2.0;
    for (int i = 0; i < numDirs; ++i) {
        const double ang = double(i) / double(numDirs) * tau2;
        cosDir[i] = std::cos(ang);
        sinDir[i] = std::sin(ang);
    }
    spans.reserve(32);
}

void RigWorkspace::ensureGrid(double scale) {
    double minX = 1e9, minY = 1e9, maxX = -1e9, maxY = -1e9;
    for (int i = 0; i < count; ++i) {
        const double rx = std::sqrt(cxx[i]);
        const double ry = std::sqrt(cyy[i]);
        minX = std::min(minX, cx[i] - rx);
        maxX = std::max(maxX, cx[i] + rx);
        minY = std::min(minY, cy[i] - ry);
        maxY = std::max(maxY, cy[i] + ry);
    }
    const double step = scale > 3.0 ? 0.55 : std::min(std::max(3.2 / scale, 1.0), 1.25);
    gridStep = step;
    gridX0 = std::floor((minX - sdfPad) / step) * step;
    gridY0 = std::floor((minY - sdfPad) / step) * step;
    gridW = int(std::ceil((maxX + sdfPad - gridX0) / step)) + 1;
    gridH = int(std::ceil((maxY + sdfPad - gridY0) / step)) + 1;
    const int total = gridW * gridH;
    if (total > gridCap) {
        gridCap = int(std::ceil(double(total) * 1.3));
        partSDF.assign(9, std::vector<float>(gridCap, sdfFar));
        mergedSDF.assign(gridCap, sdfFar);
        sharpSDF.assign(gridCap, sdfFar);
        blurTmp.assign(gridCap, sdfFar);
        msNext.assign(gridCap * 2, -1);
    }
}

int RigWorkspace::pushEllipsoid(
    int partId,
    Vec3 r,
    double inXX,
    double inXY,
    double inXZ,
    double inYY,
    double inYZ,
    double inZZ,
    std::optional<double> floorY) {
    assert(count < maxEllipsoids);
    const int idx = count;
    count += 1;
    double y = inXX, f = inXY, k = inXZ, a = inYY, i = inYZ, h = inZZ;
    if (floorY.has_value()) {
        const double m = std::sqrt(a);
        const double p = r.y - *floorY;
        if (p < m) {
            const double j = std::max(0.3, p / m);
            const double u = std::pow(j, -0.22);
            f *= j * u;
            i *= j * u;
            a *= j * j;
            y *= u * u;
            k *= u * u;
            h *= u * u;
        }
    }
    const double sinE = CatRigSpec::sinElev;
    const double cosE = CatRigSpec::cosElev;

    part[idx] = uint8_t(partId);
    wy[idx] = r.y;
    cx[idx] = r.x;
    cy[idx] = r.z * sinE - r.y * cosE;
    cz[idx] = r.z * cosE + r.y * sinE;

    const double s00 = y;
    const double s01 = k * sinE - f * cosE;
    const double s11 = h * sinE * sinE - 2.0 * i * sinE * cosE + a * cosE * cosE;
    const double s02 = k * cosE + f * sinE;
    const double s12 = h * sinE * cosE + i * (sinE * sinE - cosE * cosE) - a * sinE * cosE;
    const double s22 = h * cosE * cosE + 2.0 * i * sinE * cosE + a * sinE * sinE;

    cxx[idx] = s00;
    cxy[idx] = s01;
    cyy[idx] = s11;
    cxz[idx] = s02;
    cyz[idx] = s12;

    const double det = std::max(s00 * s11 - s01 * s01, 1e-6);
    const double i00 = s11 / det;
    const double i01 = -s01 / det;
    const double i11 = s00 / det;
    inv00[idx] = i00;
    inv01[idx] = i01;
    inv11[idx] = i11;

    const double mx = i00 * s02 + i01 * s12;
    const double my = i01 * s02 + i11 * s12;
    dzx[idx] = mx;
    dzy[idx] = my;
    zVar[idx] = std::max(0.0, s22 - (mx * s02 + my * s12));
    rad2[idx] = s00 + s11;
    approxR[idx] = std::sqrt((s00 + s11) * 0.5);

    // Ground shadow covariance (`L = 0.34, j = 0.13, EA = 34`)
    const double b = std::exp(-std::max(0.0, r.y) / 34.0);
    const double lx = 0.34 * b;
    const double lz = 0.13 * b;
    const double q = 34.0 * (1.0 - b);
    shX[idx] = r.x + 0.34 * q;
    shZ[idx] = r.z + 0.13 * q;
    const double wxx = y + 2.0 * lx * f + lx * lx * a;
    const double wxz = k + lx * i + lz * f + lx * lz * a;
    const double wzz = h + 2.0 * lz * i + lz * lz * a;
    shXX[idx] = wxx;
    shXZ[idx] = wxz;
    shZZ[idx] = wzz;
    const double midEig = (wxx + wzz) * 0.5;
    const double spreadEig = std::hypot((wxx - wzz) * 0.5, wxz);
    shMinR[idx] = std::sqrt(std::max(0.0, partId >= partEarL ? (midEig + spreadEig) : (midEig - spreadEig)));
    return idx;
}

void RigWorkspace::buildEllipsoids(const SolvedCatRig& rig, const CatPose& pose, bool hi) {
    count = 0;
    spans.clear();

    const CatRootFrame frame = rig.frame;
    const double up = rig.up;
    const double rootY = pose.root.y;
    const Vec3 s0 = frame.vec(Vec3{1, 0, 0});
    const Vec3 s1 = frame.vec(Vec3{0, 1, 0});
    const Vec3 s2 = frame.vec(Vec3{0, 0, 1});
    const double m00 = s0.x * s0.x + s1.x * s1.x + s2.x * s2.x;
    const double m01 = s0.x * s0.y + s1.x * s1.y + s2.x * s2.y;
    const double m02 = s0.x * s0.z + s1.x * s1.z + s2.x * s2.z;
    const double m11 = s0.y * s0.y + s1.y * s1.y + s2.y * s2.y;
    const double m12 = s0.y * s0.z + s1.y * s1.z + s2.y * s2.z;
    const double m22 = s0.z * s0.z + s1.z * s1.z + s2.z * s2.z;

    auto addSphere = [&](int partId, Vec3 pos, double r, std::optional<double> floorY) {
        const double r2 = r * r;
        (void)pushEllipsoid(
            partId, pos,
            m00 * r2, m01 * r2, m02 * r2,
            m11 * r2, m12 * r2, m22 * r2,
            floorY);
    };

    auto addOriented = [&](int partId, Vec3 pos, Vec3 ax, Vec3 ay, Vec3 az, double rx, double ry, double rz) {
        const double x2 = rx * rx, y2 = ry * ry, z2 = rz * rz;
        (void)pushEllipsoid(
            partId, pos,
            ax.x * ax.x * x2 + ay.x * ay.x * y2 + az.x * az.x * z2,
            ax.x * ax.y * x2 + ay.x * ay.y * y2 + az.x * az.y * z2,
            ax.x * ax.z * x2 + ay.x * ay.z * y2 + az.x * az.z * z2,
            ax.y * ax.y * x2 + ay.y * ay.y * y2 + az.y * az.y * z2,
            ax.y * ax.z * x2 + ay.y * ay.z * y2 + az.y * az.z * z2,
            ax.z * ax.z * x2 + ay.z * ay.z * y2 + az.z * az.z * z2,
            std::nullopt);
    };

    auto mix = [](double a, double b, double t) { return a + (b - a) * t; };

    // 1. Torso & Neck (`FA`)
    int startIdx = count;
    const double slScale = std::min(std::max(std::pow(28.0 / std::max(rig.spineLen, 8.0), 0.25), 0.93), 1.13);
    const double rPelvis = mix(CatRigSpec::bodyPelvis.x, CatRigSpec::bodyPelvis.y, up) * slScale;
    const double rMid = mix(CatRigSpec::bodyMid.x, CatRigSpec::bodyMid.y, up) * slScale;
    const double rChest = mix(CatRigSpec::bodyChest.x, CatRigSpec::bodyChest.y, up) * slScale;
    const double rNeck = mix(CatRigSpec::bodyNeck.x, CatRigSpec::bodyNeck.y, up);
    const int uSteps = hi ? 10 : 5;
    const int dSteps = hi ? 8 : 3;
    const double fur = rig.furScale();

    for (int ii = 0; ii <= uSteps; ++ii) {
        const double u = double(ii) / double(uSteps);
        const double r = (1 - u) * (1 - u) * rPelvis + 2 * u * (1 - u) * rMid + u * u * rChest;
        Vec3 center = Vec3::bezier(rig.pelvis, rig.mid, rig.chest, u);
        if (fur > 0) center = center - s1 * (0.7 * fur);
        addSphere(partBody, center, r + 1.65 * fur, rootY);
    }
    for (int ii = 1; ii <= dSteps; ++ii) {
        const double u = double(ii) / double(dSteps);
        const double r = mix(rChest, rNeck, std::sqrt(u));
        addSphere(partBody, Vec3::bezier(rig.chest, rig.neckCtl, rig.head, u),
                  r + 2.6 * fur * (1 - u), rootY);
    }
    spans.push_back(Span{partBody, startIdx, count - 1, 0});
    chestAt = startIdx + uSteps;
    if (fur > 0) {
        // A soft hanging center and two shorter, flared layers on each side.
        auto chestTuft = [&](Vec3 from, Vec3 to, double radius, bool center = false) {
            if (rig.furLength == FurLength::medium) {
                // Shorten the protruding fur, not the underlying chest.
                const Vec3 delta = to - rig.chest;
                to = rig.chest + delta * (0.5 + 0.5 * rChest / delta.length());
                from = rig.chest.lerped(from, 0.91);
                radius *= 0.82;
            }
            const int start = count, steps = center ? 4 : 2;
            for (int j = 0; j <= steps; ++j) {
                const double t = double(j) / steps;
                const double taper = center ? 0.82 * std::pow(t, 1.55) : 0.935 * t;
                addSphere(partBody, from.lerped(to, t) - s1 * (1.5 * t * t), radius * (1 - taper), rootY);
            }
            spans.push_back({partBody, start, count - 1, 0, true});
        };
        const Vec3 bib = rig.chest + s2 * 11;
        chestTuft(bib + s1 * 2, bib + s2 * 9 - s1 * 13.5, 10.5, true);
        for (double side : {-1., 1.}) {
            chestTuft(bib + s0 * (side * 8) + s1 * 3, bib + s0 * (side * 17.8) + s2 * 8 - s1 * 3.2, 7.8);
            chestTuft(bib + s0 * (side * 7.5) - s1 * 0.5, bib + s0 * (side * 13.8) + s2 * 9.4 - s1 * 10.4, 7.5);
        }
    }

    // 2. 4 Articulated Legs & Feet (`1..4`)
    const SolvedLeg* legs[4] = {&rig.legFL, &rig.legFR, &rig.legBL, &rig.legBR};
    const int legSteps = hi ? 8 : 4;
    for (int idx = 0; idx < 4; ++idx) {
        const SolvedLeg& leg = *legs[idx];
        const int partId = 1 + idx;
        const Vec3 rootAnchor = leg.hip.lerped(leg.isFront ? rig.chest : rig.pelvis, 0.22);
        startIdx = count;
        const Vec3 ctrl{
            leg.knee.x * 1.7 - (leg.hip.x + leg.paw.x) * 0.35,
            leg.knee.y * 1.7 - (leg.hip.y + leg.paw.y) * 0.35,
            leg.knee.z * 1.7 - (leg.hip.z + leg.paw.z) * 0.35
        };
        const double r0 = leg.isFront ? CatRigSpec::bodyFront.x : mix(CatRigSpec::bodyBack0.x, CatRigSpec::bodyBack0.y, up);
        const double r1 = leg.isFront ? CatRigSpec::bodyFront.y : mix(CatRigSpec::bodyBack1.x, CatRigSpec::bodyBack1.y, up);
        const double r2 = CatRigSpec::bodyPaw;
        for (int k = 0; k <= legSteps; ++k) {
            const double u = double(k) / double(legSteps);
            const double rad = (1 - u) * (1 - u) * r0 + 2 * u * (1 - u) * r1 + u * u * r2;
            const double extra = leg.isFront ? 0 : 1.2 * fur * (1 - u * u);
            addSphere(partId, Vec3::bezier(rootAnchor, ctrl, leg.paw, u), rad + extra, rootY);
        }
        const Vec3 dirW = frame.vec(leg.dir);
        const double f0Sq = CatRigSpec::bodyFoot.x * CatRigSpec::bodyFoot.x;
        const double f1Diff = CatRigSpec::bodyFoot.y * CatRigSpec::bodyFoot.y - f0Sq;
        const Vec3 sideLocal = Vec3{0, 1, 0}.cross(leg.dir).normalized(Vec3{1, 0, 0});
        const Vec3 sideW = frame.vec(sideLocal);
        const double f2Diff = CatRigSpec::bodyFoot.z * CatRigSpec::bodyFoot.z - f0Sq;
        (void)pushEllipsoid(
            partId,
            leg.foot,
            m00 * f0Sq + dirW.x * dirW.x * f1Diff + sideW.x * sideW.x * f2Diff,
            m01 * f0Sq + dirW.x * dirW.y * f1Diff + sideW.x * sideW.y * f2Diff,
            m02 * f0Sq + dirW.x * dirW.z * f1Diff + sideW.x * sideW.z * f2Diff,
            m11 * f0Sq + dirW.y * dirW.y * f1Diff + sideW.y * sideW.y * f2Diff,
            m12 * f0Sq + dirW.y * dirW.z * f1Diff + sideW.y * sideW.z * f2Diff,
            m22 * f0Sq + dirW.z * dirW.z * f1Diff + sideW.z * sideW.z * f2Diff,
            rootY);
        spans.push_back(Span{partId, startIdx, count - 1, 1});
    }

    // 3. 12-segment Tail (`Qq = 5`)
    startIdx = count;
    const int tailN = CatRigSpec::tailN;
    for (int i = 0; i <= tailN; ++i) {
        addSphere(partTail, rig.tail[i], rig.tailRadius(i), std::nullopt);
        if (hi && i < tailN) {
            const Vec3 pPrev = rig.tail[std::max(0, i - 1)];
            const Vec3 pCur = rig.tail[i];
            const Vec3 pNext = rig.tail[i + 1];
            const Vec3 pNext2 = rig.tail[std::min(tailN, i + 2)];
            const Vec3 midPt{
                (9.0 * (pCur.x + pNext.x) - pPrev.x - pNext2.x) / 16.0,
                (9.0 * (pCur.y + pNext.y) - pPrev.y - pNext2.y) / 16.0,
                (9.0 * (pCur.z + pNext.z) - pPrev.z - pNext2.z) / 16.0
            };
            addSphere(partTail, midPt, rig.tailRadius(i + 0.5), std::nullopt);
        }
    }
    spans.push_back(Span{partTail, startIdx, count - 1, 1});
    const double tailStep = 1.0 / (count - 1 - startIdx);
    for (int k = startIdx; k < count; ++k) tailU[k] = (k - startIdx) * tailStep;

    if (fur > 0) {
        // Follow the projected tail at fixed bone positions, without widening the tail itself.
        auto tailTuft = [&](double segment, double side, double rise, double length) {
            const int i = int(segment);
            auto sample = [&](int k) {
                const Vec3 p = rig.tail[k].lerped(rig.tail[std::min(tailN, k + 1)], segment - i);
                return CatRigSolver::projectRigYDown(p);
            };
            const auto a = sample(i - 1), mid = sample(i), b = sample(i + 1);
            // Retract into the tail as the tangent turns end-on. This also bounds
            // depth offsets and avoids flipping a visible tuft across the silhouette.
            const double span = std::max(5.5, std::hypot(b.x - a.x, b.y - a.y));
            const double tx = (b.x - a.x) / span, ty = (b.y - a.y) / span;
            const double radius = rig.tailRadius(segment);
            const int start = count;
            for (int j = 0; j < 4; ++j) {
                const double t = j / 3.;
                const double along = fur * (2.55 - (length + 0.65) * (1 - t));
                const double out = side * (radius - 3.15 * fur + fur * (3.15 + rise) * (0.82*t + 0.18*t*t));
                const double x = mid.x + along*tx - out*ty;
                const double y = mid.y + along*ty + out*tx;
                const double depth = mid.depth + along * (b.depth - a.depth) / span;
                Vec3 p{x, depth*CatRigSpec::sinElev - y*CatRigSpec::cosElev,
                          depth*CatRigSpec::cosElev + y*CatRigSpec::sinElev};
                const double tuftRadius = 3.55 * fur * (1 - 0.95 * std::pow(t, 1.18));
                // Only bend the fur against the floor; keep the animated tail centerline intact.
                const double floor = rootY + tuftRadius * std::sqrt(m11);
                p.y += std::clamp(pose.tail.ground, 0., 1.) * std::max(0., floor - p.y);
                addSphere(partTail, p, tuftRadius, std::nullopt);
                tailU[count - 1] = std::clamp(segment / tailN + along / CatRigSpec::tailLen, 0., 1.);
            }
            spans.push_back({partTail, start, count - 1, 0});
        };
        tailTuft(3.25, 1, 2.75, 6.9);
        tailTuft(5.45, 1, 3.65, 8.3);
        tailTuft(7.95, 1, 3.25, 7.8);
        tailTuft(9.55, 1, 2.65, 6.8);
        tailTuft(11.48, 1, 3.2, 7.6);
        tailTuft(5.85, -1, 2.75, 6.7);
        tailTuft(9.1, -1, 2.9, 7.1);
    }

    // 4. Skull (`lA = 6`)
    const Vec3 hx = rig.headAxisX;
    const Vec3 hy = rig.headAxisY;
    const Vec3 hz = rig.headAxisZ;
    const Vec3 sk = CatRigSpec::skull;
    const int skull = count;
    addOriented(partSkull, rig.head, hx, hy, hz, sk.x, sk.y, sk.z);
    spans.push_back(Span{partSkull, skull, count - 1, 2});

    // 5. Ears (`EARL = 7`, `EARR = 8`) + skull base weld
    struct EarSpec {
        int partId;
        double side;
        const CatPose::Ear* ear;
    };
    const EarSpec earSpecs[2] = {
        {partEarL, 1.0, &pose.earL},
        {partEarR, -1.0, &pose.earR}
    };
    const int earSteps = hi ? 12 : 6;
    int earStart[2];
    for (const EarSpec& spec : earSpecs) {
        const int partId = spec.partId;
        const CatPose::Ear& earParam = *spec.ear;
        startIdx = count;
        earStart[partId - partEarL] = startIdx;
        for (int d = 0; d < earSteps; ++d) {
            const double u = double(d) / double(earSteps - 1);
            const double wa = CatRigSpec::earH * (0.4 * u + 0.6 * u * u);
            const EarSlice sl = CatRigSolver::earSlice(spec.side, earParam, wa);
            const double ca = std::cos(sl.a), sa = std::sin(sl.a);
            const double cb = std::cos(sl.b), sb = std::sin(sl.b);
            auto earAxis = [&](double ex, double ey, double ez) -> Vec3 {
                const double pv = ey * ca - ez * sa;
                const double ev = ey * sa + ez * ca;
                const double nq = ex * cb - pv * sb;
                const double xa = ex * sb + pv * cb;
                return Vec3{
                    hx.x * nq + hy.x * xa + hz.x * ev,
                    hx.y * nq + hy.y * xa + hz.y * ev,
                    hx.z * nq + hy.z * xa + hz.z * ev
                };
            };
            addOriented(
                partId,
                rig.headPoint(sl.x, sl.y, sl.z),
                earAxis(1, 0, 0), earAxis(0, 1, 0), earAxis(0, 0, 1),
                sl.hw, 1.0 + 0.03 * wa, sl.th);
        }
        spans.push_back(Span{partId, startIdx, count - 1, 3});
        // Weld ear root smoothly into skull
        const int weldStart = count - 1;
        addOriented(partSkull, rig.head, hx, hy, hz, sk.x * 0.995, sk.y * 0.995, sk.z * 0.995);
        spans.push_back(Span{partId, weldStart, count - 1, 0});
    }

    if (fur == 0) return;

    // Work in screen axes aligned to the head. The edge of each projected
    // ellipse anchors the fur even when the face turns away or rolls over.
    const auto upAxis = CatRigSolver::projectRigYDown(hy);
    const double len = std::hypot(upAxis.x, upAxis.y);
    const double c = len > 1e-6 ? -upAxis.y / len : 1;
    const double s = len > 1e-6 ? upAxis.x / len : 0;
    auto headTuft = [&](int k, double side, double offset, double width, double reach, double sweep) {
        width *= fur;
        reach *= fur;
        sweep *= fur;
        const double xx = c*c*cxx[k] + 2*c*s*cxy[k] + s*s*cyy[k];
        const double yy = s*s*cxx[k] - 2*c*s*cxy[k] + c*c*cyy[k];
        const double xy = c*s*(cyy[k] - cxx[k]) + (c*c - s*s)*cxy[k];
        const double halfWidth = std::sqrt(std::max(0., (xx - xy*xy/yy) * (1 - offset*offset/yy)));
        const double edge = xy*offset/yy + side*halfWidth;
        const double dx = c*edge - s*offset, dy = s*edge + c*offset;
        const double z = cz[k] + dzx[k]*dx + dzy[k]*dy;
        const int start = count;
        for (int j = 0; j < 4; ++j) {
            const double t = j / 3.;
            const double out = side * (-0.55*width + reach*(0.72*t + 0.28*t*t));
            const double down = sweep * (1.24*t - 0.24*t*t);
            const double x = cx[k] + dx + c*out - s*down;
            const double y = cy[k] + dy + s*out + c*down;
            const double depth = z + 0.25*width*(1 - t);
            const Vec3 p{x, depth*CatRigSpec::sinElev - y*CatRigSpec::cosElev,
                            depth*CatRigSpec::cosElev + y*CatRigSpec::sinElev};
            addSphere(part[k], p, width * (1 - 0.935 * std::pow(t, 1.48)), std::nullopt);
        }
        spans.push_back({part[k], start, count - 1, 0, true});
    };
    // Ease across the ear cross-section in profile rather than switching sides in one frame.
    const auto across = CatRigSolver::projectRigYDown(hx);
    const double facing = std::clamp(4 * (c*across.x + s*across.y), -1., 1.);
    for (const auto& spec : earSpecs) {
        const double side = spec.side;
        headTuft(skull, side, -3.5, 4.4, 7.3, 4.7);
        headTuft(skull, side, 4.3, 4.15, 5.95, 5.1);
        const int ear = earStart[spec.partId - partEarL];
        headTuft(ear + int(std::round(0.55 * (earSteps - 1))), side*facing, 0, 2.45, 3.9, -3.15);
        headTuft(ear + int(std::round(0.73 * (earSteps - 1))), side*facing, 0, 2.8, 4.05, -3.25);
    }
}

void RigWorkspace::projectSupports(int dirStep) {
    const int n = numDirs;
    for (int r = 0; r < count; ++r) {
        const double s00 = cxx[r], s01 = cxy[r], s11 = cyy[r];
        const double ax = cx[r], ay = cy[r];
        const int base = r * n;
        int g = 0;
        while (g < n) {
            const double dx = cosDir[g], dy = sinDir[g];
            const double gx = s00 * dx + s01 * dy;
            const double gy = s01 * dx + s11 * dy;
            const double w = std::sqrt(std::max(1e-12, gx * dx + gy * dy));
            supX[base + g] = ax + gx / w;
            supY[base + g] = ay + gy / w;
            supD[base + g] = ax * dx + ay * dy + w;
            g += dirStep;
        }
    }
}

double RigWorkspace::depthAt(double x, double y, int skipMask) const {
    double best = -1e9;
    for (int k = 0; k < count; ++k) {
        if (((skipMask >> int(part[k])) & 1) != 0) continue;
        const double dx = x - cx[k];
        const double dy = y - cy[k];
        if (dx * dx + dy * dy > rad2[k]) continue;
        const double h = 1.0 - (dx * dx * inv00[k] + 2.0 * dx * dy * inv01[k] + dy * dy * inv11[k]);
        if (h <= 0) continue;
        const double d = cz[k] + dzx[k] * dx + dzy[k] * dy + std::sqrt(h * zVar[k]);
        if (d > best) best = d;
    }
    return best;
}

void RigWorkspace::stampSegmentSDF(
    std::vector<float>& grid,
    int r,
    int y,
    int dirStep,
    double smoothK,
    double shrink) {
    const int n = numDirs;
    const int iBase = r * n;
    const int hBase = y * n;
    const int oct = n / 8;

    int dIdx = 0;
    while (dIdx < n) {
        supAux[dIdx] = std::max(supD[iBase + dIdx], supD[hBase + dIdx]) - shrink;
        dIdx += dirStep;
    }

    const int sCol = std::max(0, int(std::floor((-supAux[n / 2] - sdfPad - gridX0) / gridStep)));
    const int eCol = std::min(gridW - 1, int(std::ceil((supAux[0] + sdfPad - gridX0) / gridStep)));
    const int sRow = std::max(0, int(std::floor((-supAux[n * 3 / 4] - sdfPad - gridY0) / gridStep)));
    const int eRow = std::min(gridH - 1, int(std::ceil((supAux[n / 4] + sdfPad - gridY0) / gridStep)));
    if (sCol > eCol || sRow > eRow) return;

    const double d0 = supAux[0], d1 = supAux[oct], d2 = supAux[2 * oct], d3 = supAux[3 * oct];
    const double d4 = supAux[4 * oct], d5 = supAux[5 * oct], d6 = supAux[6 * oct], d7 = supAux[7 * oct];
    const double midX = (cx[r] + cx[y]) * 0.5;
    const double midY = (cy[r] + cy[y]) * 0.5;
    const double boundR = std::max(
        std::sqrt(std::max(cxx[r], cyy[r]) + std::abs(cxy[r])),
        std::sqrt(std::max(cxx[y], cyy[y]) + std::abs(cxy[y]))) + std::hypot(cx[r] - cx[y], cy[r] - cy[y]) * 0.5 - shrink;
    const double invSqrt2 = 0.7071067811865476;
    const double pad = sdfPad;
    const int gw = gridW;
    const double x0 = gridX0;
    const double y0 = gridY0;
    const double step = gridStep;

    for (int row = sRow; row <= eRow; ++row) {
        const double py = y0 + double(row) * step;
        const double dy2 = (py - midY) * (py - midY);
        const int rowOff = row * gw;
        for (int col = sCol; col <= eCol; ++col) {
            const int off = rowOff + col;
            const double cur = double(grid[off]);
            if (cur < -7.0) continue;
            const double px = x0 + double(col) * step;
            const double limit = boundR + (cur + smoothK < pad ? cur + smoothK : pad);
            if (limit < 0 || (px - midX) * (px - midX) + dy2 > limit * limit) continue;

            const double diag1 = (px + py) * invSqrt2;
            const double diag2 = (py - px) * invSqrt2;
            double best = px - d0;
            int bestIdx = 0;
            double cand = diag1 - d1;
            if (cand > best) { best = cand; bestIdx = oct; }
            cand = py - d2;
            if (cand > best) { best = cand; bestIdx = 2 * oct; }
            cand = diag2 - d3;
            if (cand > best) { best = cand; bestIdx = 3 * oct; }
            cand = -px - d4;
            if (cand > best) { best = cand; bestIdx = 4 * oct; }
            cand = -diag1 - d5;
            if (cand > best) { best = cand; bestIdx = 5 * oct; }
            cand = -py - d6;
            if (cand > best) { best = cand; bestIdx = 6 * oct; }
            cand = -diag2 - d7;
            if (cand > best) { best = cand; bestIdx = 7 * oct; }

            if (best > cur + smoothK || best > pad) continue;

            int nxt = bestIdx + dirStep;
            if (nxt == n) nxt = 0;
            double rightVal = px * cosDir[nxt] + py * sinDir[nxt] - supAux[nxt];
            int prv = bestIdx != 0 ? bestIdx - dirStep : n - dirStep;
            double leftVal = px * cosDir[prv] + py * sinDir[prv] - supAux[prv];

            if (rightVal > best) {
                do {
                    leftVal = best;
                    best = rightVal;
                    bestIdx = bestIdx + dirStep == n ? 0 : bestIdx + dirStep;
                    nxt = bestIdx + dirStep == n ? 0 : bestIdx + dirStep;
                    rightVal = px * cosDir[nxt] + py * sinDir[nxt] - supAux[nxt];
                } while (rightVal > best);
            } else {
                while (leftVal > best) {
                    rightVal = best;
                    best = leftVal;
                    bestIdx = bestIdx != 0 ? bestIdx - dirStep : n - dirStep;
                    prv = bestIdx != 0 ? bestIdx - dirStep : n - dirStep;
                    leftVal = px * cosDir[prv] + py * sinDir[prv] - supAux[prv];
                }
            }

            const double curv = 2.0 * best - leftVal - rightVal;
            if (curv > 1e-6) {
                best += (rightVal - leftVal) * (rightVal - leftVal) / (8.0 * curv);
            }

            if (smoothK > 0) {
                const double h = std::max(smoothK - std::abs(best - cur), 0.0) / smoothK;
                grid[off] = float(std::min(best, cur) - h * h * smoothK * 0.25);
            } else if (best < cur) {
                grid[off] = float(best);
            }
        }
    }
}

std::array<int, 4> RigWorkspace::partBounds(int partId) const {
    double minX = 1e9, minY = 1e9, maxX = -1e9, maxY = -1e9;
    for (int a = 0; a < count; ++a) {
        const int p = int(part[a]);
        if (p == partId || (partId >= partEarL && p == partSkull)) {
            const double rad = approxR[a] * 1.5 + 4.0;
            minX = std::min(minX, cx[a] - rad);
            maxX = std::max(maxX, cx[a] + rad);
            minY = std::min(minY, cy[a] - rad);
            maxY = std::max(maxY, cy[a] + rad);
        }
    }
    return std::array<int, 4>{
        std::max(0, int(std::floor((minX - gridX0) / gridStep))),
        std::max(0, int(std::floor((minY - gridY0) / gridStep))),
        std::min(gridW - 1, int(std::ceil((maxX - gridX0) / gridStep))),
        std::min(gridH - 1, int(std::ceil((maxY - gridY0) / gridStep)))
    };
}

void RigWorkspace::blurGrid(
    std::vector<float>& grid,
    int passes,
    std::optional<std::array<int, 4>> bounds) {
    if (!(passes > 0)) return;
    const std::array<int, 4> b = bounds ? *bounds : std::array<int, 4>{0, 0, gridW - 1, gridH - 1};
    const int xMin = b[0], yMin = b[1], xMax = b[2], yMax = b[3];
    if (xMin >= xMax || yMin >= yMax) return;
    const int gw = gridW;
    for (int pass = 0; pass < passes; ++pass) {
        float* e = grid.data();
        float* tmp = blurTmp.data();
        for (int row = yMin; row <= yMax; ++row) {
            const int g = row * gw + xMin;
            const int end = row * gw + xMax;
            tmp[g] = e[g];
            tmp[end] = e[end];
            if (g + 1 < end) {
                for (int s = g + 1; s < end; ++s) {
                    tmp[s] = (e[s - 1] + 2.0f * e[s] + e[s + 1]) * 0.25f;
                }
            }
        }
        if (yMin + 1 < yMax) {
            for (int row = yMin + 1; row < yMax; ++row) {
                const int g = row * gw + xMin;
                const int end = row * gw + xMax;
                for (int s = g; s <= end; ++s) {
                    e[s] = (tmp[s - gw] + 2.0f * tmp[s] + tmp[s + gw]) * 0.25f;
                }
            }
        }
    }
}

void RigWorkspace::evaluateSDF(double scale, int dirStep, const SolvedCatRig& rig, const CatPose& pose) {
    ensureGrid(scale);
    const int total = gridW * gridH;
    std::array<bool, 9> touched{};

    for (const Span& sp : spans) {
        if (!touched[sp.part]) {
            touched[sp.part] = true;
            std::vector<float>& buf = partSDF[sp.part];
            for (int i = 0; i < total; ++i) buf[i] = sdfFar;
        }
        const int lastStart = std::max(sp.b, sp.a + 1);
        const bool isLeg = sp.rim == 1 && sp.part != partTail;
        for (int j = sp.a; j < lastStart; ++j) {
            stampSegmentSDF(
                partSDF[sp.part],
                j,
                std::min(j + 1, sp.b),
                dirStep,
                (isLeg && j == lastStart - 1) ? 2.5 : 0.0);
        }
    }

    // Crouch / loaf belly fill (`g` in `bA`)
    auto smooth = [](double e0, double e1, double x) {
        const double f = std::min(std::max((x - e0) / (e1 - e0), 0.0), 1.0);
        return f * f * (3.0 - 2.0 * f);
    };
    const double rootY = pose.root.y;
    const double up = rig.up;
    const double crouch = (1.0 - smooth(17.0, 24.0, rig.pelvis.y - rootY)) * (1.0 - smooth(0.2, 0.6, std::abs(pose.root.roll)));
    if (crouch > 0.02) {
        struct Foot {
            int idx;
            double up;
        };
        std::vector<Foot> feet;
        for (const Span& sp : spans) {
            if (sp.rim == 1 && sp.part != partTail) {
                feet.push_back(Foot{sp.b, std::max(0.0, wy[sp.b] - rootY - 5.0)});
            }
        }
        if (feet.size() >= 4u) {
            for (int q = 0; q < 4; ++q) {
                for (int m = q + 1; m < 4; ++m) {
                    stampSegmentSDF(
                        partSDF[partBody],
                        feet[q].idx,
                        feet[m].idx,
                        dirStep,
                        0.0,
                        14.0 * (1.0 - crouch) + 1.2 * std::max(feet[q].up, feet[m].up));
                }
                if (q < 2 && up > 0.05) {
                    stampSegmentSDF(
                        partSDF[partBody],
                        chestAt,
                        feet[q].idx,
                        dirStep,
                        0.0,
                        14.0 * (1.0 - crouch * up) + 1.2 * feet[q].up);
                }
            }
        }
    }

    auto blurCount = [&](double r) -> int {
        return int(std::round(2.0 * r * r / (gridStep * gridStep)));
    };
    for (int legPart = 1; legPart <= 4; ++legPart) {
        if (touched[legPart]) {
            blurGrid(partSDF[legPart], blurCount(1.1), partBounds(legPart));
        }
    }

    const float legMelt = float(0.5 + 4.5 * (1.0 - crouch));
    const float earMelt = float(CatRigSpec::earMelt);

    auto smin = [](float a, float b, float k) -> float {
        const float h = k - std::abs(a - b);
        return (a < b ? a : b) - (h > 0 ? h * h / k * 0.25f : 0.0f);
    };

    {
        const float* bodyArr = partSDF[partBody].data();
        const float* skullArr = partSDF[partSkull].data();
        const float* earLArr = partSDF[partEarL].data();
        const float* earRArr = partSDF[partEarR].data();
        const float* legArr[4] = {
            partSDF[1].data(), partSDF[2].data(), partSDF[3].data(), partSDF[4].data()
        };
        for (int t = 0; t < total; ++t) {
            const float bodyV = bodyArr[t];
            const float skullV = skullArr[t];
            float m = smin(bodyV, skullV, 4.0f);
            for (int p = 0; p < 4; ++p) {
                const float lv = smin(bodyV, legArr[p][t], legMelt);
                if (lv < m) m = lv;
            }
            const float earV = std::min(earLArr[t], earRArr[t]);
            const float headEar = smin(skullV, earV, earMelt);
            const float v = std::min(m, headEar);
            mergedSDF[t] = v;
            sharpSDF[t] = v;
        }
    }

    blurGrid(mergedSDF, blurCount(1.7));

    // Restore crisp pointed ear tips & smooth-min merge tail
    const Projected tipL = CatRigSolver::projectRigYDown(rig.earL.tip);
    const Projected tipR = CatRigSolver::projectRigYDown(rig.earR.tip);
    const int gw = gridW;
    const int gh = gridH;
    const double x0 = gridX0;
    const double y0 = gridY0;
    const double step = gridStep;
    const float* tailArr = partSDF[partTail].data();
    const bool hasTufts = rig.furLength != FurLength::shortCoat;
    if (hasTufts) {
        // Reuse the idle blur buffer for local sharpening. Overlapping tips
        // use the strongest weight, not a second sharpening pass.
        std::fill_n(blurTmp.begin(), total, 0.f);
        for (const auto& span : spans) {
            if (!span.sharpenTip) continue;
            const int k = span.b;
            const int left = std::max(0, int((cx[k] - 7 - x0) / step));
            const int right = std::min(gw - 1, int((cx[k] + 7 - x0) / step));
            const int top = std::max(0, int((cy[k] - 7 - y0) / step));
            const int bottom = std::min(gh - 1, int((cy[k] + 7 - y0) / step));
            for (int row = top; row <= bottom; ++row) {
                const double dy = y0 + row*step - cy[k];
                for (int col = left; col <= right; ++col) {
                    const double dx = x0 + col*step - cx[k];
                    const double d = std::sqrt(dx*dx + dy*dy);
                    auto& weight = blurTmp[row*gw + col];
                    weight = std::max(weight, 0.81f * (1.f - float(smooth(2, 7, d))));
                }
            }
        }
    }
    int qIdx = 0;
    for (int row = 0; row < gh; ++row) {
        const double py = y0 + double(row) * step;
        for (int col = 0; col < gw; ++col) {
            const double px = x0 + double(col) * step;
            const double dL = (px - tipL.x) * (px - tipL.x) + (py - tipL.y) * (py - tipL.y);
            const double dR = (px - tipR.x) * (px - tipR.x) + (py - tipR.y) * (py - tipR.y);
            const double dMin = std::min(dL, dR);
            if (hasTufts) {
                mergedSDF[qIdx] += blurTmp[qIdx] * (sharpSDF[qIdx] - mergedSDF[qIdx]);
            }
            if (dMin < 144.0) {
                const float blend = float(smooth(4.0, 12.0, std::sqrt(dMin)));
                mergedSDF[qIdx] = sharpSDF[qIdx] + (mergedSDF[qIdx] - sharpSDF[qIdx]) * blend;
            }
            mergedSDF[qIdx] = smin(mergedSDF[qIdx], tailArr[qIdx], 5.0f);
            qIdx += 1;
        }
    }
    blurGrid(mergedSDF, 1);
}

std::vector<std::vector<double>> RigWorkspace::marchingSquares(
    const std::vector<float>& grid,
    float iso,
    int smoothPasses,
    std::optional<std::array<int, 4>> bounds) {
    const int gw = gridW;
    const int gh = gridH;
    const int total = gw * gh;
    const std::array<int, 4> b = bounds ? *bounds : std::array<int, 4>{0, 0, gw - 1, gh - 1};
    const int xMin = b[0], yMin = b[1], xMax = b[2], yMax = b[3];
    if (xMin >= xMax || yMin >= yMax) return {};

    {
        int32_t* next = msNext.data();
        for (int i = 0; i < total * 2; ++i) next[i] = -1;
        const float* e = grid.data();
        for (int row = yMin; row < yMax; ++row) {
            int g = row * gw + xMin;
            const int end = row * gw + xMax;
            while (g < end) {
                const int w = (e[g] < iso ? 1 : 0)
                    | (e[g + 1] < iso ? 2 : 0)
                    | (e[g + gw + 1] < iso ? 4 : 0)
                    | (e[g + gw] < iso ? 8 : 0);
                if (w != 0 && w != 15) {
                    const int32_t top = int32_t(g * 2);
                    const int32_t right = int32_t((g + 1) * 2 + 1);
                    const int32_t bot = int32_t((g + gw) * 2);
                    const int32_t left = int32_t(g * 2 + 1);
                    switch (w) {
                    case 1: next[left] = top; break;
                    case 2: next[top] = right; break;
                    case 3: next[left] = right; break;
                    case 4: next[right] = bot; break;
                    case 6: next[top] = bot; break;
                    case 7: next[left] = bot; break;
                    case 8: next[bot] = left; break;
                    case 9: next[bot] = top; break;
                    case 11: next[bot] = right; break;
                    case 12: next[right] = left; break;
                    case 13: next[right] = top; break;
                    case 14: next[top] = left; break;
                    case 5: next[left] = top; next[right] = bot; break;
                    case 10: next[top] = right; next[bot] = left; break;
                    default: break;
                    }
                }
                g += 1;
            }
        }
    }

    std::vector<std::vector<double>> loops;
    const int startEdge = yMin * gw * 2;
    const int endEdge = std::min(total, (yMax + 1) * gw) * 2;
    const double x0 = gridX0;
    const double y0 = gridY0;
    const double step = gridStep;

    for (int s = startEdge; s < endEdge; ++s) {
        if (msNext[s] < 0) continue;
        std::vector<double> pts;
        int cur = s;
        while (cur >= 0 && msNext[cur] >= 0) {
            const int cell = cur >> 1;
            const bool isVert = (cur & 1) != 0;
            const float vA = grid[cell];
            const float vB = grid[isVert ? (cell + gw) : (cell + 1)];
            const float denom = vB - vA;
            const double frac = std::abs(denom) > 1e-12f ? std::min(std::max(double((iso - vA) / denom), 0.0), 1.0) : 0.5;
            const int col = cell % gw;
            const int row = (cell - col) / gw;
            pts.push_back(x0 + (double(col) + (isVert ? 0.0 : frac)) * step);
            pts.push_back(y0 + (double(row) + (isVert ? frac : 0.0)) * step);
            const int nxt = int(msNext[cur]);
            msNext[cur] = -1;
            cur = nxt;
        }
        if (pts.size() >= 12u) {
            if (smoothPasses > 0) {
                for (int pass = 0; pass < smoothPasses; ++pass) {
                    const int m = int(pts.size());
                    std::vector<double> smoothed(size_t(m), 0.0);
                    for (int i = 0; i < m; ++i) {
                        smoothed[i] = (pts[(i - 2 + m) % m] + 2.0 * pts[i] + pts[(i + 2) % m]) * 0.25;
                    }
                    pts = std::move(smoothed);
                }
            }
            loops.push_back(std::move(pts));
        }
    }
    return loops;
}

} // namespace cat
