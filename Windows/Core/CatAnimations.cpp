#include "CatAnimations.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <vector>

/// Procedural 3D animation clip evaluator ported 1:1 from cat-cursor-xi.vercel.app (`clips.js`),
/// matching macOS/Sources/CatCursorCore/Core/CatAnimations.swift exactly.
namespace cat {
namespace CatAnimations {
namespace {

// MARK: - Math Helpers (Exact `clips.js` primitives)

inline double sinTau(double q) { return std::sin(q * tau); }

inline double cosTau(double q) { return std::cos(q * tau); }

inline double clamp(double q, double lo = 0.0, double hi = 1.0) {
    return q < lo ? lo : (q > hi ? hi : q);
}

inline double mix(double a, double b, double t) { return a + (b - a) * t; }

inline double ss(double e0, double e1, double x) {
    const double u = clamp((x - e0) / (e1 - e0), 0.0, 1.0);
    return u * u * (3.0 - 2.0 * u);
}

inline double frac(double q) { return q - std::floor(q); }

inline double bump(double q, double center, double halfW) {
    const double a = std::abs(q - center) / halfW;
    return a >= 1.0 ? 0.0 : (1.0 + std::cos(a * pi)) * 0.5;
}

inline double win(double q, double start, double end, double ramp) {
    return ss(start, start + ramp, q) * (1.0 - ss(end - ramp, end, q));
}

// MARK: - Monotone Cubic Hermite Keyframe Sequencer (`Iq` in `clips.js`)

// PosePart: exact part groupings preserved for follow-through lag.
enum Part : int {
    P_root = 0, P_pelvis, P_chest, P_head, P_earL, P_earR,
    P_legFL, P_legFR, P_legBL, P_legBR,
    P_tail, P_eyes, P_mouth, P_spinner, P_shadow, P_fx,
    P_count
};

// 70 channels total (matches packPose/unpackPose exact indices 0...69)
constexpr int kChannelCount = 70;

/// Flat 70-channel serialization of `CatPose` preserving exact part groupings for follow-through lag.
std::array<double, kChannelCount> packPose(const CatPose& p) {
    return {
        p.root.x, p.root.y, p.root.z, p.root.yaw, p.root.pitch, p.root.roll, p.root.pivotY, p.root.squash,
        p.pelvis.x, p.pelvis.y, p.pelvis.z, p.pelvis.roll,
        p.chest.x, p.chest.y, p.chest.z, p.chest.roll,
        p.head.x, p.head.y, p.head.z, p.head.yaw, p.head.pitch, p.head.roll,
        p.earL.pitch, p.earL.splay,
        p.earR.pitch, p.earR.splay,
        p.legFL.x, p.legFL.y, p.legFL.z, p.legFL.curl,
        p.legFR.x, p.legFR.y, p.legFR.z, p.legFR.curl,
        p.legBL.x, p.legBL.y, p.legBL.z, p.legBL.curl,
        p.legBR.x, p.legBR.y, p.legBR.z, p.legBR.curl,
        p.tail.lift, p.tail.side, p.tail.curlUp, p.tail.curlSide, p.tail.wave, p.tail.phase, p.tail.ground,
        p.eyes.open, p.eyes.lookX, p.eyes.lookY, p.eyes.happy, p.eyes.dizzy, p.eyes.phase,
        p.mouth.open,
        p.spinner.alpha, p.spinner.phase,
        p.shadow.alpha, p.shadow.scale,
        p.fx.zzz, p.fx.hearts, p.fx.stars, p.fx.impactL, p.fx.impactR, p.fx.purr, p.fx.meow, p.fx.loud, p.fx.boil, p.fx.phase
    };
}

CatPose unpackPose(const std::array<double, kChannelCount>& v) {
    CatPose out;
    out.root = CatPose::Root{v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]};
    out.pelvis = CatPose::TorsoJoint{v[8], v[9], v[10], v[11]};
    out.chest = CatPose::TorsoJoint{v[12], v[13], v[14], v[15]};
    out.head = CatPose::Head{v[16], v[17], v[18], v[19], v[20], v[21]};
    out.earL = CatPose::Ear{v[22], v[23]};
    out.earR = CatPose::Ear{v[24], v[25]};
    out.legFL = CatPose::LegTarget{v[26], v[27], v[28], v[29]};
    out.legFR = CatPose::LegTarget{v[30], v[31], v[32], v[33]};
    out.legBL = CatPose::LegTarget{v[34], v[35], v[36], v[37]};
    out.legBR = CatPose::LegTarget{v[38], v[39], v[40], v[41]};
    out.tail = CatPose::TailParams{v[42], v[43], v[44], v[45], v[46], v[47], v[48]};
    out.eyes = CatPose::Eyes{v[49], v[50], v[51], v[52], v[53], v[54]};
    out.mouth = CatPose::Mouth{v[55]};
    out.spinner = CatPose::Spinner{v[56], v[57]};
    out.shadow = CatPose::Shadow{v[58], v[59]};
    out.fx = CatFXState{
        v[60], v[61], v[62],
        v[63], v[64], v[65],
        v[66], v[67], v[68], v[69]
    };
    return out;
}

// 70 channels total (matches packPose/unpackPose exact indices 0...69)
constexpr std::array<int, kChannelCount> channelPartFull = {
    P_root, P_root, P_root, P_root, P_root, P_root, P_root, P_root,
    P_pelvis, P_pelvis, P_pelvis, P_pelvis,
    P_chest, P_chest, P_chest, P_chest,
    P_head, P_head, P_head, P_head, P_head, P_head,
    P_earL, P_earL, P_earR, P_earR,
    P_legFL, P_legFL, P_legFL, P_legFL,
    P_legFR, P_legFR, P_legFR, P_legFR,
    P_legBL, P_legBL, P_legBL, P_legBL,
    P_legBR, P_legBR, P_legBR, P_legBR,
    P_tail, P_tail, P_tail, P_tail, P_tail, P_tail, P_tail,
    P_eyes, P_eyes, P_eyes, P_eyes, P_eyes, P_eyes,
    P_mouth,
    P_spinner, P_spinner,
    P_shadow, P_shadow,
    P_fx, P_fx, P_fx, P_fx, P_fx, P_fx, P_fx, P_fx, P_fx, P_fx
};

struct Keyframe {
    double t;
    CatPose pose;
    bool isHit;
};

Keyframe key(double t, const CatPose& pose, bool hit = false) {
    return Keyframe{t, pose, hit};
}

struct HermiteSequence {
    int n = 0;
    std::vector<double> times;
    // Per channel: values, incoming tangents (mi), outgoing tangents (mo)
    std::array<std::vector<double>, kChannelCount> values;
    std::array<std::vector<double>, kChannelCount> mi;
    std::array<std::vector<double>, kChannelCount> mo;
    std::array<double, P_count> partLag{}; // indexed by Part

    HermiteSequence() = default;

    HermiteSequence(const std::vector<Keyframe>& keys, const std::vector<std::pair<int, double>>& lag) {
        n = static_cast<int>(keys.size());
        times.resize(static_cast<size_t>(n));
        std::vector<std::array<double, kChannelCount>> packed(static_cast<size_t>(n));
        for (int i = 0; i < n; ++i) {
            times[static_cast<size_t>(i)] = keys[static_cast<size_t>(i)].t;
            packed[static_cast<size_t>(i)] = packPose(keys[static_cast<size_t>(i)].pose);
        }

        for (int ch = 0; ch < kChannelCount; ++ch) {
            std::vector<double> z(static_cast<size_t>(n), 0.0);
            for (int k = 0; k < n; ++k) z[static_cast<size_t>(k)] = packed[static_cast<size_t>(k)][static_cast<size_t>(ch)];
            values[static_cast<size_t>(ch)] = z;
            mi[static_cast<size_t>(ch)].assign(static_cast<size_t>(n), 0.0);
            mo[static_cast<size_t>(ch)].assign(static_cast<size_t>(n), 0.0);

            std::vector<double> slopes(static_cast<size_t>(n > 1 ? n - 1 : 0), 0.0);
            for (int k = 0; k < n - 1; ++k) {
                slopes[static_cast<size_t>(k)] =
                    (z[static_cast<size_t>(k + 1)] - z[static_cast<size_t>(k)]) /
                    (times[static_cast<size_t>(k + 1)] - times[static_cast<size_t>(k)]);
            }
            for (int k = 1; k < n - 1; ++k) {
                if (keys[static_cast<size_t>(k)].isHit) {
                    mi[static_cast<size_t>(ch)][static_cast<size_t>(k)] = 2.0 * slopes[static_cast<size_t>(k - 1)];
                    mo[static_cast<size_t>(ch)][static_cast<size_t>(k)] = 0.0;
                    continue;
                }
                const double s0 = slopes[static_cast<size_t>(k - 1)];
                const double s1 = slopes[static_cast<size_t>(k)];
                if (s0 * s1 > 0) {
                    const double d0 = times[static_cast<size_t>(k)] - times[static_cast<size_t>(k - 1)];
                    const double d1 = times[static_cast<size_t>(k + 1)] - times[static_cast<size_t>(k)];
                    const double w0 = 2.0 * d1 + d0;
                    const double w1 = d1 + 2.0 * d0;
                    const double m = (w0 + w1) / (w0 / s0 + w1 / s1);
                    mi[static_cast<size_t>(ch)][static_cast<size_t>(k)] = m;
                    mo[static_cast<size_t>(ch)][static_cast<size_t>(k)] = m;
                }
            }
        }

        for (const auto& entry : lag) partLag[static_cast<size_t>(entry.first)] = entry.second;
    }

    CatPose evaluate(double j) const {
        std::array<double, kChannelCount> out{};

        // Precompute lagged time per part
        std::array<double, P_count> partTime;
        partTime.fill(j);
        for (int p = 0; p < P_count; ++p) {
            const double lag = partLag[static_cast<size_t>(p)];
            if (lag > 0) {
                partTime[static_cast<size_t>(p)] = clamp(
                    j - lag * ss(0.0, 3.0 * lag, j) * (1.0 - ss(1.0 - 3.0 * lag, 1.0, j)),
                    0.0,
                    1.0
                );
            }
        }

        for (int ch = 0; ch < kChannelCount; ++ch) {
            const double tEval = partTime[static_cast<size_t>(channelPartFull[static_cast<size_t>(ch)])];
            int seg = 0;
            while (seg < n - 2 && tEval >= times[static_cast<size_t>(seg + 1)]) seg += 1;
            const double dt = times[static_cast<size_t>(seg + 1)] - times[static_cast<size_t>(seg)];
            const double u = clamp((tEval - times[static_cast<size_t>(seg)]) / dt, 0.0, 1.0);
            const double u2 = u * u;
            const double u3 = u2 * u;
            const std::vector<double>& v = values[static_cast<size_t>(ch)];
            const std::vector<double>& mOut = mo[static_cast<size_t>(ch)];
            const std::vector<double>& mIn = mi[static_cast<size_t>(ch)];
            out[static_cast<size_t>(ch)] = (2.0 * u3 - 3.0 * u2 + 1.0) * v[static_cast<size_t>(seg)]
                + (u3 - 2.0 * u2 + u) * dt * mOut[static_cast<size_t>(seg)]
                + (3.0 * u2 - 2.0 * u3) * v[static_cast<size_t>(seg + 1)]
                + (u3 - u2) * dt * mIn[static_cast<size_t>(seg + 1)];
        }
        return unpackPose(out);
    }
};

// MARK: - Clip evaluator entry points (forward declarations for lazy stance sequences)

CatPose evalIdle(double q);
CatPose evalWalk(double q);
CatPose evalRun(double q);
CatPose evalSit(double q);
CatPose evalLoading(double q);
CatPose evalLieDown(double q);
CatPose evalSleep(double q);
CatPose evalWake(double q);
CatPose evalPawLeft(double q, double yaw);
CatPose evalPawRight(double q, double yaw);
CatPose evalPawBoth(double q, double yaw);
CatPose evalDrag(double q);
CatPose evalSpinFall(double q);
CatPose evalPurr360(double q);
CatPose evalStretch(double q);
CatPose evalMeow(double q);
CatPose evalRollCycle(double q);

// MARK: - Canonical Stances (`QV`, `mq`, `Jq`, `Bq`, `pA`, `EV` in `clips.js`)

CatPose standBase() {
    CatPose p = CatPose::rest();
    p.pelvis.y = 28;
    p.pelvis.z = -16.5;
    p.chest.y = 29.5;
    p.chest.z = 14;
    p.head.y = 53;
    p.head.z = 23;
    return p;
}

const CatPose& idleBase() {
    static const CatPose value = [] {
        CatPose p = standBase();
        p.tail.lift = 50.0 * deg;
        p.tail.curlUp = 55.0 * deg;
        p.tail.side = 0;
        p.tail.curlSide = 0;
        return p;
    }();
    return value;
}

const CatPose& idleZero() {
    static const CatPose value = evalIdle(0.0);
    return value;
}

const CatPose& sitBase() {
    static const CatPose value = [] {
        CatPose p = CatPose::rest();
        p.pelvis.y = 14;
        p.pelvis.z = -6;
        p.chest.y = 33;
        p.chest.z = 3.5;
        p.head = CatPose::Head{0, 62.5, 12, 0.47, -0.04, 0.15};
        p.legFL = CatPose::LegTarget{7.5, 0, 18, 0};
        p.legFR = CatPose::LegTarget{-7.5, 0, 18, 0};
        p.legBL = CatPose::LegTarget{16, 0, 8, 0};
        p.legBR = CatPose::LegTarget{-16, 0, 8, 0};
        p.tail.lift = 0;
        p.tail.side = 2.35;
        p.tail.curlUp = 0;
        p.tail.curlSide = -2.1;
        return p;
    }();
    return value;
}

const CatPose& sleepBase() {
    static const CatPose value = [] {
        CatPose p = CatPose::rest();
        p.pelvis = CatPose::TorsoJoint{6, 12, -15, 0};
        p.chest = CatPose::TorsoJoint{-2, 12, 5, 0};
        p.head = CatPose::Head{4, 14, 22, 52.0 * deg, 10.0 * deg, 14.0 * deg};
        p.earL = CatPose::Ear{8.0 * deg, 6.0 * deg};
        p.earR = CatPose::Ear{8.0 * deg, 4.0 * deg};
        p.legFL = CatPose::LegTarget{13, 0, 9, 1};
        p.legFR = CatPose::LegTarget{-4, 0, 16, 1};
        p.legBL = CatPose::LegTarget{17, 0, 1, 0.6};
        p.legBR = CatPose::LegTarget{-9, 0, -10, 0.6};
        p.tail.lift = -10.0 * deg;
        p.tail.side = 84.0 * deg;
        p.tail.curlUp = 0;
        p.tail.curlSide = 140.0 * deg;
        p.eyes.open = 0;
        p.shadow.scale = 1.05;
        return p;
    }();
    return value;
}

const CatPose& sleepZero() {
    static const CatPose value = evalSleep(0.0);
    return value;
}

// MARK: - 1. Idle (`wV`)

CatPose evalIdle(double q) {
    CatPose v = idleBase();
    const double c = 0.5 - 0.5 * cosTau(2.0 * q);
    v.chest.y += 0.9 * c;
    v.pelvis.y += 0.5 * c;
    v.head.y += 1.4 * (0.5 - 0.5 * cosTau(2.0 * q - 0.08));
    v.head.x += 0.9 * sinTau(q);
    v.head.yaw += 6.0 * deg * bump(q, 0.62, 0.2);
    v.head.roll += 4.0 * deg * bump(q, 0.62, 0.22);
    v.pelvis.x += 0.7 * sinTau(q);
    v.chest.x += 0.7 * sinTau(q);
    v.tail.side += 14.0 * deg * sinTau(q);
    v.tail.curlSide += 30.0 * deg * sinTau(q - 0.14);
    v.tail.curlUp += 8.0 * deg * sinTau(2.0 * q - 0.2);
    v.eyes.open = 1.0 - bump(q, 0.3, 0.035);
    const double twitch = bump(q, 0.545, 0.022) + 0.7 * bump(q, 0.6, 0.022);
    v.earL.splay += 24.0 * deg * twitch;
    v.earL.pitch += 14.0 * deg * twitch;
    return v;
}

// MARK: - 2. Walk (`Eq` + `OA`)

struct GaitFoot {
    double z;
    double y;
    double curl;
    double swing;
};

GaitFoot gaitFoot(double rawQ, double stride, double duty, double liftH) {
    const double q = frac(rawQ);
    const double halfSpan = stride * duty * 0.5;
    if (q < duty) {
        return GaitFoot{halfSpan - stride * q, 0.0, 0.0, 0.0};
    }
    const double u = (q - duty) / (1.0 - duty);
    const double swingDur = 1.0 - duty;
    const double vel = -stride * swingDur;
    const double u2 = u * u;
    const double u3 = u2 * u;
    const double z = (2.0 * u3 - 3.0 * u2 + 1.0) * (-halfSpan)
        + (u3 - 2.0 * u2 + u) * vel
        + (3.0 * u2 - 2.0 * u3) * halfSpan
        + (u3 - u2) * vel;
    const double y = liftH * std::pow(std::sin(pi * std::pow(u, 0.85)), 1.25);
    const double curl = std::pow(std::sin(pi * std::pow(u, 0.7)), 2.0);
    return GaitFoot{z, y, curl, std::sin(pi * u)};
}

CatPose evalWalk(double q) {
    CatPose v = standBase();
    const double strideLen = 40.0;
    const double duty = 0.62;

    const GaitFoot fBL = gaitFoot(q - 0.00, strideLen, duty, 9.0);
    const GaitFoot fFL = gaitFoot(q - 0.25, strideLen, duty, 10.5);
    const GaitFoot fBR = gaitFoot(q - 0.50, strideLen, duty, 9.0);
    const GaitFoot fFR = gaitFoot(q - 0.75, strideLen, duty, 10.5);

    v.legBL.z += fBL.z; v.legBL.y = fBL.y; v.legBL.curl = 0.8 * fBL.curl; v.legBL.x = 1.0 * (8.6 - 1.4 * fBL.swing);
    v.legFL.z += fFL.z; v.legFL.y = fFL.y; v.legFL.curl = 0.8 * fFL.curl; v.legFL.x = 1.0 * (8.6 - 1.4 * fFL.swing);
    v.legBR.z += fBR.z; v.legBR.y = fBR.y; v.legBR.curl = 0.8 * fBR.curl; v.legBR.x = -1.0 * (8.6 - 1.4 * fBR.swing);
    v.legFR.z += fFR.z; v.legFR.y = fFR.y; v.legFR.curl = 0.8 * fFR.curl; v.legFR.x = -1.0 * (8.6 - 1.4 * fFR.swing);

    v.pelvis.y = 27.4 + 1.3 * cosTau(2.0 * q - 0.62);
    v.chest.y = 29.0 + 1.3 * cosTau(2.0 * q - 0.62 - 0.5);
    v.pelvis.x = 1.6 * cosTau(q - 0.31);
    v.chest.x = 1.4 * cosTau(q - 0.56);
    v.pelvis.roll = 6.0 * deg * cosTau(q - 0.31);
    v.chest.roll = 5.0 * deg * cosTau(q - 0.56);
    v.head.y = 52.0 + 1.2 * cosTau(2.0 * q - 1.28);
    v.head.z = 24.5 + 0.8 * cosTau(2.0 * q - 0.3);
    v.head.x = 1.0 * cosTau(q - 0.62);
    v.head.pitch = 3.0 * deg + 2.2 * deg * cosTau(2.0 * q - 0.2);
    v.head.roll = -2.0 * deg * cosTau(q - 0.6);
    const double earP = 5.0 * deg + 3.0 * deg * cosTau(2.0 * q - 0.45);
    v.earL.pitch = earP;
    v.earR.pitch = earP;
    v.tail.lift = 48.0 * deg + 4.0 * deg * cosTau(2.0 * q - 0.8);
    v.tail.curlUp = 62.0 * deg + 9.0 * deg * cosTau(2.0 * q - 1.05);
    v.tail.side = 12.0 * deg * cosTau(q - 0.45);
    v.tail.curlSide = 30.0 * deg * cosTau(q - 0.68);
    return v;
}

// MARK: - 3. Run (`DA`)

CatPose evalRun(double q) {
    CatPose v = standBase();
    const double strideLen = 100.0;
    const double duty = 0.27;
    const double c = cosTau(q - 0.36);
    const double a = 0.5 + 0.5 * cosTau(2.0 * q - 0.74);

    const GaitFoot fBL = gaitFoot(q - 0.00, strideLen, duty, 12.0);
    const GaitFoot fBR = gaitFoot(q - 0.07, strideLen, duty, 12.0);
    const GaitFoot fFR = gaitFoot(q - 0.43, strideLen, duty, 13.0);
    const GaitFoot fFL = gaitFoot(q - 0.51, strideLen, duty, 13.0);

    v.legBL.z = -16.0 + fBL.z; v.legBL.y = fBL.y; v.legBL.curl = 0.9 * fBL.curl; v.legBL.x = 9.0;
    v.legBR.z = -16.0 + fBR.z; v.legBR.y = fBR.y; v.legBR.curl = 0.9 * fBR.curl; v.legBR.x = -9.0;
    v.legFR.z = 22.0 + fFR.z;  v.legFR.y = fFR.y; v.legFR.curl = 0.9 * fFR.curl; v.legFR.x = -7.5;
    v.legFL.z = 22.0 + fFL.z;  v.legFL.y = fFL.y; v.legFL.curl = 0.9 * fFL.curl; v.legFL.x = 7.5;

    v.pelvis.y = 26.0 + 4.0 * a + 4.5 * cosTau(q - 0.86);
    v.chest.y = 27.0 + 4.0 * a + 4.0 * cosTau(q - 0.3);
    v.pelvis.z = -16.0 - 4.5 * c;
    v.chest.z = 14.0 + 5.0 * c;
    v.head.y = 47.0 + 4.0 * a + 2.6 * cosTau(q - 0.36);
    v.head.z = 27.0 + 5.0 * c;
    v.head.pitch = 7.0 * deg - 6.0 * deg * cosTau(q - 0.42);
    const double earP = 18.0 * deg + 7.0 * deg * cosTau(q - 0.62);
    v.earL.pitch = earP; v.earR.pitch = earP;
    v.earL.splay = 6.0 * deg; v.earR.splay = 6.0 * deg;
    v.tail.lift = 20.0 * deg + 13.0 * deg * cosTau(q - 0.16);
    v.tail.curlUp = 12.0 * deg + 28.0 * deg * cosTau(q - 0.42);
    v.tail.side = 5.0 * deg * sinTau(q);
    v.tail.curlSide = 10.0 * deg * sinTau(q - 0.15);
    v.tail.wave = 0.1;
    v.tail.phase = -tau * q;
    v.shadow.scale = 1.0 - 0.1 * a;
    v.shadow.alpha = 1.0 - 0.15 * a;
    return v;
}

// MARK: - 4. Sit (`dA`)

CatPose evalSit(double q) {
    CatPose v = sitBase();
    const double c = 0.5 - 0.5 * cosTau(2.0 * q);
    v.chest.y += 0.9 * c;
    v.head.y += 1.3 * (0.5 - 0.5 * cosTau(2.0 * q - 0.08));
    v.head.x += 0.5 * sinTau(q);
    v.head.roll += 3.0 * deg * sinTau(q);
    v.tail.curlSide += 16.0 * deg * sinTau(q - 0.1);
    v.tail.side += 4.0 * deg * sinTau(q);
    v.tail.curlUp += 14.0 * deg * bump(q, 0.55, 0.13);
    v.eyes.open = 1.0 - bump(q, 0.4, 0.035);
    const double twitch = bump(q, 0.7, 0.025);
    v.earR.splay += 22.0 * deg * twitch;
    v.earR.pitch += 12.0 * deg * twitch;
    return v;
}

// MARK: - 5. Loading (`yq`)

CatPose evalLoading(double q) {
    CatPose v = sitBase();
    const double c = 0.5 - 0.5 * cosTau(2.0 * q);
    v.chest.y += 0.8 * c;
    v.head.y += 1.3 * (0.5 - 0.5 * cosTau(2.0 * q - 0.08));
    const double a = win(q, 0.12, 0.46, 0.09);
    const double b = win(q, 0.58, 0.92, 0.09);
    v.head.roll += 9.0 * deg * a - 8.0 * deg * b;
    v.head.x += 1.6 * a - 1.4 * b;
    v.earL.splay += 5.0 * deg * a;
    v.earR.splay += 5.0 * deg * b;
    v.eyes.lookX = 0;
    v.eyes.open = 1.0 - bump(q, 0.53, 0.03);
    v.tail.curlSide += 16.0 * deg * sinTau(q - 0.1);
    v.tail.side += 4.0 * deg * sinTau(q);
    v.spinner.alpha = 1.0;
    v.spinner.phase = frac(0.75 + 4.0 * q);
    return v;
}

// MARK: - 6. Sleep (`Wq`)

CatPose evalSleep(double q) {
    CatPose v = sleepBase();
    const double c = 0.5 - 0.5 * cosTau(q);
    v.root.squash = 1.0 + 0.035 * c;
    v.chest.y += 1.3 * c;
    v.pelvis.y += 1.0 * c;
    v.head.y += 0.7 * (0.5 - 0.5 * cosTau(q - 0.08));
    v.tail.curlSide += 5.0 * deg * c;
    const double twitch = bump(q, 0.72, 0.03) + 0.6 * bump(q, 0.79, 0.03);
    v.earL.splay += 14.0 * deg * twitch;
    v.fx.zzz = 1.0;
    v.fx.phase = q;
    return v;
}

// MARK: - 7. Lie down (`Oq` + `Fq`)

const HermiteSequence& lieDownSeq() {
    static const HermiteSequence seq = [] {
        CatPose q = sitBase();
        q.eyes.open = 1;
        q.head.pitch = 3.0 * deg;

        CatPose q2 = q;
        q2.head.y = 61;

        CatPose v = sitBase();
        v.pelvis.y = 11; v.pelvis.z = -12;
        v.chest.y = 12; v.chest.z = 6;
        v.head.y = 32; v.head.z = 16; v.head.pitch = 6.0 * deg; v.head.yaw = 8.0 * deg;
        v.legFL.x = 8; v.legFL.z = 24;
        v.legFR.x = -8; v.legFR.z = 24;
        v.legBL.x = 13; v.legBL.z = -5;
        v.legBR.x = -12; v.legBR.z = -6;
        v.tail.side = 112.0 * deg; v.tail.curlSide = 0;
        v.eyes.open = 0.78;

        CatPose c = sleepBase();
        c.pelvis.y = 13;
        c.head.y = 22; c.head.x = 5; c.head.z = 21;
        c.head.yaw = 36.0 * deg; c.head.roll = 5.0 * deg; c.head.pitch = 2.0 * deg;
        c.chest.y = 13;
        c.legFL.z = 19; c.legFL.curl = 0.6;
        c.legFR.z = 19; c.legFR.curl = 0.6;
        c.tail.curlSide = 100.0 * deg;
        c.eyes.open = 0.08;

        CatPose a = sleepZero();
        a.root.squash = 0.95;
        a.head.y = 13.2;
        a.fx.zzz = 0;

        return HermiteSequence(
            {
                key(0.00, idleZero()),
                key(0.26, q),
                key(0.36, q2),
                key(0.58, v),
                key(0.78, c),
                key(0.90, a),
                key(1.00, sleepZero())
            },
            {{P_tail, 0.05}, {P_earL, 0.03}, {P_earR, 0.03}, {P_head, 0.02}}
        );
    }();
    return seq;
}

CatPose evalLieDown(double q) {
    CatPose v = lieDownSeq().evaluate(q);
    v.eyes.open *= 1.0 - bump(q, 0.33, 0.045);
    v.legBL.y += 3.5 * bump(q, 0.12, 0.07);
    v.legBR.y += 3.5 * bump(q, 0.19, 0.07);
    v.legFL.y += 3.0 * bump(q, 0.43, 0.05);
    v.legFR.y += 3.0 * bump(q, 0.50, 0.05);
    v.fx.zzz = ss(0.92, 1.0, q);
    v.fx.phase = 0;
    return v;
}

// MARK: - 8. Wake up (`VV` + `hV` + `lV` head-shake)

const HermiteSequence& wakeSeq() {
    static const HermiteSequence seq = [] {
        CatPose q = sleepBase();
        q.head.y = 24; q.head.x = 8; q.head.yaw = 26.0 * deg; q.head.roll = 4.0 * deg; q.head.pitch = 0;
        q.eyes.open = 0.55;
        q.fx.zzz = 0;

        CatPose q2 = q;
        q2.head.y = 24.6;

        CatPose v = idleZero();
        v.pelvis.y = 21; v.pelvis.z = -14;
        v.chest.y = 19; v.chest.z = 7;
        v.head.y = 40; v.head.z = 18; v.head.pitch = 4.0 * deg;
        v.legFL.z = 20; v.legFR.z = 20;
        v.tail.lift = 30.0 * deg; v.tail.side = 20.0 * deg; v.tail.curlSide = 30.0 * deg;
        v.eyes.open = 0.6;

        CatPose c = idleZero();
        c.pelvis.y = 32; c.pelvis.z = -18;
        c.chest.y = 13; c.chest.z = 7;
        c.head.y = 27; c.head.z = 21; c.head.pitch = -8.0 * deg;
        c.legFL.x = 11; c.legFL.z = 38;
        c.legFR.x = -11; c.legFR.z = 38;
        c.legBL.x = 11; c.legBL.z = -18;
        c.legBR.x = -11; c.legBR.z = -18;
        c.earL.pitch = 13.0 * deg; c.earL.splay = 10.0 * deg;
        c.earR.pitch = 13.0 * deg; c.earR.splay = 10.0 * deg;
        c.tail.lift = 88.0 * deg; c.tail.curlUp = 55.0 * deg;
        c.eyes.open = 0;

        CatPose a = c;
        a.pelvis.y = 33.5; a.pelvis.z = -19;
        a.chest.y = 11.5;
        a.head.y = 25; a.head.pitch = -14.0 * deg;
        a.legFL.z = 40; a.legFR.z = 40;
        a.tail.lift = 96.0 * deg; a.tail.curlUp = 40.0 * deg;

        CatPose bigC = idleZero();
        bigC.pelvis.y = 27;
        bigC.chest.y = 31; bigC.chest.z = 15;
        bigC.head.y = 55; bigC.head.z = 24; bigC.head.pitch = -3.0 * deg;
        bigC.eyes.open = 0.35;

        return HermiteSequence(
            {
                key(0.00, sleepZero()),
                key(0.13, q),
                key(0.20, q2),
                key(0.34, v),
                key(0.46, c),
                key(0.60, a),
                key(0.74, bigC),
                key(0.90, idleZero()),
                key(1.00, idleZero())
            },
            {{P_tail, 0.035}, {P_earL, 0.025}, {P_earR, 0.025}}
        );
    }();
    return seq;
}

/// Adorable brisk head-shake with flapping ears (`lV` in `clips.js`).
void applyHeadShake(CatPose& p, double q, double start, double end, double cycles) {
    if (!(q > start && q < end)) return;
    const double u = (q - start) / (end - start);
    const double env = std::pow(std::sin(pi * u), 1.2);
    const double j = sinTau(cycles * u);
    const double ea = sinTau(cycles * u - 0.16);
    p.head.roll += 15.0 * deg * env * j;
    p.head.yaw += 13.0 * deg * env * j;
    p.earL.splay += 20.0 * deg * env * (0.6 - ea);
    p.earR.splay += 20.0 * deg * env * (0.6 + ea);
    p.chest.roll += 4.0 * deg * env * sinTau(cycles * u - 0.1);
    p.tail.curlSide -= 14.0 * deg * env * sinTau(cycles * u - 0.3);
    p.eyes.open *= 1.0 - 0.95 * ss(0.0, 0.2, u) * (1.0 - ss(0.8, 1.0, u));
}

CatPose evalWake(double q) {
    CatPose v = wakeSeq().evaluate(q);
    v.fx.zzz = 1.0 - ss(0.0, 0.09, q);
    v.fx.phase = 0;
    v.legFL.y += 4.0 * bump(q, 0.27, 0.05) + 3.0 * bump(q, 0.40, 0.05) + 5.0 * bump(q, 0.66, 0.05);
    v.legFR.y += 4.0 * bump(q, 0.31, 0.05) + 3.0 * bump(q, 0.43, 0.05) + 5.0 * bump(q, 0.70, 0.05);
    const double quiver = win(q, 0.44, 0.62, 0.05) * std::sin(q * 230.0);
    v.tail.curlSide += 8.0 * deg * quiver;
    applyHeadShake(v, q, 0.76, 0.93, 3.5);
    v.eyes.open *= 1.0 - bump(q, 0.17, 0.03);
    return v;
}

// MARK: - 9 & 10. Left Paw / Right Paw (`mA`, `lq`, `IA`, `fA`, `ZA`)

constexpr double pawHitTime = 0.4;
constexpr double pawReachX = 5.0;
constexpr double pawReachZ = 40.0;

HermiteSequence buildSinglePawSeq(const CatPose& base, bool wideTurn) {
    CatPose windup;
    if (wideTurn) {
        windup = base;
        windup.root.yaw = 24.0 * deg;
        windup.pelvis.x = 0; windup.pelvis.y = 21; windup.pelvis.z = -13;
        windup.chest.x = -4; windup.chest.y = 36; windup.chest.z = 7; windup.chest.roll = 10.0 * deg;
        windup.head.x = -9; windup.head.y = 57; windup.head.z = 14;
        windup.head.yaw = 2.0 * deg; windup.head.pitch = 2.0 * deg; windup.head.roll = -16.0 * deg;
        windup.legFL = CatPose::LegTarget{38, 55, 10, 0.1};
    } else {
        windup = base;
        windup.root.yaw = 0;
        windup.pelvis.x = 0; windup.pelvis.y = 21; windup.pelvis.z = -15;
        windup.chest.x = -4; windup.chest.y = 36; windup.chest.z = 2; windup.chest.roll = 10.0 * deg;
        windup.head.x = -9; windup.head.y = 57; windup.head.z = 6;
        windup.head.yaw = 4.0 * deg; windup.head.pitch = 2.0 * deg; windup.head.roll = -14.0 * deg;
        windup.legFL = CatPose::LegTarget{27, 47, 26, 0.15};
    }
    windup.legFR.z = 16;
    windup.earL.pitch = 10.0 * deg;
    windup.earR.pitch = 10.0 * deg;
    windup.tail.side = -10.0 * deg;
    windup.tail.curlSide = -24.0 * deg;

    CatPose strike = base;
    strike.pelvis.x = 0; strike.pelvis.y = 26.5; strike.pelvis.z = -12;
    strike.chest.x = 2; strike.chest.y = 20.5; strike.chest.z = 18; strike.chest.roll = 7.0 * deg;
    strike.head.x = 0; strike.head.y = 39; strike.head.z = 25;
    strike.head.yaw = 6.0 * deg; strike.head.pitch = 14.0 * deg; strike.head.roll = 5.0 * deg;
    strike.legFL = CatPose::LegTarget{pawReachX, 0, pawReachZ, 0};
    strike.legFR.z = 16;
    strike.earL.pitch = 24.0 * deg; strike.earL.splay = 6.0 * deg;
    strike.earR.pitch = 24.0 * deg; strike.earR.splay = 6.0 * deg;
    strike.tail.lift = 60.0 * deg; strike.tail.side = 4.0 * deg; strike.tail.curlSide = 4.0 * deg;

    CatPose follow = strike;
    follow.chest.y = 19.8;
    follow.head.y = 38;
    follow.legFL.z = pawReachZ + 0.6;

    CatPose recover = base;
    recover.chest.y = 28; recover.chest.z = 14.5;
    recover.head.y = 50; recover.head.z = 23.5; recover.head.pitch = 4.0 * deg;
    recover.legFL = CatPose::LegTarget{9, 7, 25, 0.5};

    return HermiteSequence(
        {
            key(0.00, base),
            key(0.24, windup),
            key(pawHitTime, strike, true),
            key(0.55, follow),
            key(0.76, recover),
            key(1.00, base)
        },
        {{P_tail, 0.07}, {P_earL, 0.03}, {P_earR, 0.03}}
    );
}

const HermiteSequence& leftPawWideSeq() {
    static const HermiteSequence seq = buildSinglePawSeq(idleZero(), true);
    return seq;
}

const HermiteSequence& leftPawFrontSeq() {
    static const HermiteSequence seq = buildSinglePawSeq(idleZero(), false);
    return seq;
}

const HermiteSequence& rightPawWideSeq() {
    static const HermiteSequence seq = buildSinglePawSeq(idleZero().mirroredX(), true);
    return seq;
}

const HermiteSequence& rightPawFrontSeq() {
    static const HermiteSequence seq = buildSinglePawSeq(idleZero().mirroredX(), false);
    return seq;
}

double pawTurnBlend(double yaw, double side) {
    return std::max(ss(-0.6, 0.6, -side * std::sin(yaw)), ss(-0.1, 0.6, -std::cos(yaw)));
}

CatPose evalSinglePaw(double q, double yaw, double side) {
    const double blendW = pawTurnBlend(yaw, side);
    CatPose a;
    if (side > 0) {
        a = CatPose::lerp(leftPawFrontSeq().evaluate(q), leftPawWideSeq().evaluate(q), blendW);
    } else {
        a = CatPose::lerp(rightPawFrontSeq().evaluate(q), rightPawWideSeq().evaluate(q), blendW);
    }
    const double cy = std::cos(a.root.yaw);
    const double sy = std::sin(a.root.yaw);
    // Pin non-striking feet while upper body twists
    const double frX = a.legFR.x, frZ = a.legFR.z;
    a.legFR.x = frX * cy - frZ * sy; a.legFR.z = frZ * cy + frX * sy;
    const double blX = a.legBL.x, blZ = a.legBL.z;
    a.legBL.x = blX * cy - blZ * sy; a.legBL.z = blZ * cy + blX * sy;
    const double brX = a.legBR.x, brZ = a.legBR.z;
    a.legBR.x = brX * cy - brZ * sy; a.legBR.z = brZ * cy + brX * sy;

    a.fx.impactL = q < pawHitTime ? 0 : std::pow(clamp(1.0 - (q - pawHitTime) / 0.36), 1.4);
    if (q >= pawHitTime) {
        a.fx.phase = q < 1.0 ? clamp((q - pawHitTime) / 0.36) : 0;
    }
    return side > 0 ? a : a.mirroredX();
}

CatPose evalPawLeft(double q, double yaw) {
    return evalSinglePaw(q, yaw, 1.0);
}

CatPose evalPawRight(double q, double yaw) {
    return evalSinglePaw(q, yaw, -1.0);
}

// MARK: - 11. Both Paws (`Mq` + `xq`)

const HermiteSequence& bothPawsSeq() {
    static const HermiteSequence seq = [] {
        CatPose k1 = idleZero();
        k1.pelvis.y = 22; k1.pelvis.z = -15;
        k1.chest.y = 25; k1.chest.z = 9;
        k1.head.x = 0; k1.head.y = 46; k1.head.z = 19; k1.head.pitch = 6.0 * deg;
        k1.earL.pitch = 8.0 * deg; k1.earR.pitch = 8.0 * deg;
        k1.legFL = CatPose::LegTarget{11, 4, 19, 0.5};
        k1.legFR = CatPose::LegTarget{-11, 4, 19, 0.5};

        CatPose k2 = idleZero();
        k2.pelvis.x = 0; k2.pelvis.y = 21; k2.pelvis.z = -13;
        k2.chest.x = 0; k2.chest.y = 43; k2.chest.z = 0;
        k2.head = CatPose::Head{0, 65, 6, 0, -4.0 * deg, 0};
        k2.earL.pitch = 10.0 * deg; k2.earL.splay = 8.0 * deg;
        k2.earR.pitch = 10.0 * deg; k2.earR.splay = 8.0 * deg;
        k2.tail.lift = 25.0 * deg; k2.tail.curlUp = 50.0 * deg; k2.tail.side = 0; k2.tail.curlSide = 0;
        k2.eyes.open = 1.12;
        k2.legFL = CatPose::LegTarget{39, 58, 9, 0.1};
        k2.legFR = CatPose::LegTarget{-39, 58, 9, 0.1};

        CatPose k3 = idleZero();
        k3.pelvis.x = 0; k3.pelvis.y = 28; k3.pelvis.z = -11;
        k3.chest.x = 0; k3.chest.y = 19.5; k3.chest.z = 18;
        k3.head = CatPose::Head{0, 37, 26, 0, 16.0 * deg, 0};
        k3.earL.pitch = 28.0 * deg; k3.earL.splay = 10.0 * deg;
        k3.earR.pitch = 28.0 * deg; k3.earR.splay = 10.0 * deg;
        k3.tail.lift = 72.0 * deg; k3.tail.side = 0; k3.tail.curlSide = 0;
        k3.legFL = CatPose::LegTarget{7.5, 0, pawReachZ, 0};
        k3.legFR = CatPose::LegTarget{-7.5, 0, pawReachZ, 0};

        CatPose k4 = k3;
        k4.chest.y = 18.6;
        k4.head.y = 35.5;

        CatPose k5 = idleZero();
        k5.chest.y = 28; k5.chest.z = 14.5;
        k5.head.x = 0; k5.head.y = 50; k5.head.z = 23.5; k5.head.pitch = 4.0 * deg;
        k5.legFL = CatPose::LegTarget{9.5, 6, 25, 0.5};
        k5.legFR = CatPose::LegTarget{-9.5, 6, 25, 0.5};

        return HermiteSequence(
            {
                key(0.00, idleZero()),
                key(0.07, k1),
                key(0.27, k2),
                key(pawHitTime, k3, true),
                key(0.56, k4),
                key(0.78, k5),
                key(1.00, idleZero())
            },
            {{P_tail, 0.07}, {P_earL, 0.03}, {P_earR, 0.03}}
        );
    }();
    return seq;
}

CatPose evalPawBoth(double q, double yaw) {
    CatPose c = bothPawsSeq().evaluate(q);
    const double a = -38.0 * deg * std::sin(yaw) * ss(0.04, 0.24, q) * (1.0 - ss(0.28, pawHitTime, q));
    c.root.yaw += a;
    const double ca = std::cos(a), sa = std::sin(a);
    const double blX = c.legBL.x, blZ = c.legBL.z;
    c.legBL.x = blX * ca - blZ * sa; c.legBL.z = blZ * ca + blX * sa;
    const double brX = c.legBR.x, brZ = c.legBR.z;
    c.legBR.x = brX * ca - brZ * sa; c.legBR.z = brZ * ca + brX * sa;

    const double impact = q < pawHitTime ? 0 : std::pow(clamp(1.0 - (q - pawHitTime) / 0.36), 1.4);
    c.fx.impactL = impact;
    c.fx.impactR = impact;
    if (q >= pawHitTime) {
        c.fx.phase = q < 1.0 ? clamp((q - pawHitTime) / 0.36) : 0;
    }
    return c;
}

// MARK: - 12. Purr and turn (`Hq` + `oq` + `vq`)

/// Pivoting foot-shuffle helper during in-place turns (`vq` in `clips.js`).
void applyTurnSteps(
    CatPose& p,
    double angle,
    double stepSpan,
    double duty,
    double liftH,
    double weight
) {
    const auto stepLeg = [&](CatPose::LegTarget& leg, double phase) {
        const double ea = frac(angle / stepSpan - phase);
        double qa = 0.0;
        double fa = 0.0;
        double qq = 0.0;
        if (ea < duty) {
            qa = stepSpan * (duty * 0.5 - ea);
        } else {
            const double u = (ea - duty) / (1.0 - duty);
            qa = stepSpan * duty * (ss(0.0, 1.0, u) - 0.5);
            fa = std::sin(pi * u);
            qq = fa * fa;
        }
        qa *= weight;
        const double x0 = leg.x, z0 = leg.z;
        const double c = std::cos(qa), s = std::sin(qa);
        leg.x = x0 * c + z0 * s;
        leg.z = z0 * c - x0 * s;
        leg.y += liftH * weight * fa;
        leg.curl = std::max(leg.curl, 0.9 * weight * qq);
    };
    stepLeg(p.legFL, 0.00);
    stepLeg(p.legBR, 0.04);
    stepLeg(p.legFR, 0.50);
    stepLeg(p.legBL, 0.54);
}

const HermiteSequence& purrSeq() {
    static const HermiteSequence seq = [] {
        CatPose k1 = idleZero();
        k1.chest.y = 27;
        k1.head.y = 49; k1.head.pitch = 6.0 * deg;
        k1.pelvis.y = 26;
        k1.tail.lift = 60.0 * deg;

        CatPose k2 = idleZero();
        k2.chest.y = 32; k2.chest.z = 14;
        k2.pelvis.y = 29.5;
        k2.head.y = 57; k2.head.z = 22; k2.head.pitch = -7.0 * deg;
        k2.tail.lift = 90.0 * deg; k2.tail.curlUp = 6.0 * deg;

        CatPose k3 = idleZero();
        k3.chest.y = 28.5;
        k3.head.y = 51;

        return HermiteSequence(
            {
                key(0.00, idleZero()),
                key(0.07, k1),
                key(0.17, k2),
                key(0.84, k2),
                key(0.93, k3),
                key(1.00, idleZero())
            },
            {{P_tail, 0.03}, {P_earL, 0.02}, {P_earR, 0.02}}
        );
    }();
    return seq;
}

CatPose evalPurr360(double q) {
    CatPose v = purrSeq().evaluate(q);
    const double c = win(q, 0.07, 0.95, 0.1);
    const double a = clamp((q - 0.09) / 0.8);
    const double ramp = 0.16;
    double yawProg = 0.0;
    if (a < ramp) {
        yawProg = a * a / (2.0 * ramp);
    } else if (a > 1.0 - ramp) {
        yawProg = 1.0 - ramp - (1.0 - a) * (1.0 - a) / (2.0 * ramp);
    } else {
        yawProg = a - ramp * 0.5;
    }
    const double yawAngle = tau * yawProg / (1.0 - ramp);
    v.root.yaw = q >= 0.89 ? tau : yawAngle;
    const double stepCount = 6.0;
    const double j = v.root.yaw / tau * stepCount;
    applyTurnSteps(v, v.root.yaw, tau / stepCount, 0.56, 12.0, win(q, 0.08, 0.92, 0.07));

    const double ea = 0.5 - 0.5 * cosTau(2.0 * j - 0.05);
    v.chest.y += 1.9 * c * ea;
    v.pelvis.y += 1.6 * c * (0.5 - 0.5 * cosTau(2.0 * j - 0.12));
    v.head.y += 2.0 * c * (0.5 - 0.5 * cosTau(2.0 * j - 0.16));
    v.head.roll += 7.0 * deg * c * sinTau(j - 0.1);
    v.head.yaw += 14.0 * deg * c;
    v.chest.roll += 4.0 * deg * c * sinTau(j);
    v.pelvis.roll -= 4.0 * deg * c * sinTau(j);
    v.tail.wave += 0.1 * c;
    v.tail.phase = -tau * 9.0 * q;
    v.tail.curlSide += 9.0 * deg * c * std::sin(tau * 17.0 * q) - 10.0 * deg * c * win(q, 0.1, 0.9, 0.15);
    v.eyes.happy = ss(0.09, 0.14, q) * (1.0 - ss(0.9, 0.95, q));
    v.fx.purr = c;
    v.fx.hearts = win(q, 0.16, 0.97, 0.1);
    v.fx.phase = q < 1.0 ? frac(q * 2.0) : 0;
    return v;
}

// MARK: - 13. Spin and fall (`mV` + `rV` + `GA` + `aV`)

constexpr double spinA = 0.05;
constexpr double spinB = 0.40;
constexpr double spinTurns = 3.0;

const std::array<double, 201>& spinIntegralTable() {
    static const std::array<double, 201> table = [] {
        std::array<double, 201> c{};
        c[0] = 0.0;
        for (int i = 0; i < 200; ++i) {
            const double u = (static_cast<double>(i) + 0.5) / 200.0;
            const double vel = std::min(1.0, u / 0.14) * std::pow(1.0 - u, 0.75);
            c[static_cast<size_t>(i + 1)] = c[static_cast<size_t>(i)] + vel;
        }
        return c;
    }();
    return table;
}

double spinAngleAt(double q) {
    const std::array<double, 201>& table = spinIntegralTable();
    const double idxFloat = clamp((q - spinA) / (spinB - spinA)) * 200.0;
    const int i = std::min(199, static_cast<int>(std::floor(idxFloat)));
    const double t = idxFloat - static_cast<double>(i);
    return spinTurns * tau * mix(table[static_cast<size_t>(i)], table[static_cast<size_t>(i + 1)], t) / table[200];
}

const HermiteSequence& spinFallSeq() {
    static const HermiteSequence seq = [] {
        CatPose wideStance = idleZero();
        wideStance.legFL.x = 14; wideStance.legFL.z = 19;
        wideStance.legFR.x = -14; wideStance.legFR.z = 19;
        wideStance.legBL.x = 14; wideStance.legBL.z = -19;
        wideStance.legBR.x = -14; wideStance.legBR.z = -19;

        CatPose kV = idleZero();
        kV.root.yaw = -26.0 * deg;
        kV.chest.y = 22; kV.pelvis.y = 21;
        kV.head.y = 42; kV.head.yaw = -14.0 * deg;
        kV.tail.side = 20.0 * deg; kV.tail.curlSide = 40.0 * deg;
        kV.earL.pitch = 8.0 * deg; kV.earR.pitch = 8.0 * deg;

        CatPose kC = wideStance;
        kC.chest.y = 26; kC.pelvis.y = 24;
        kC.head.y = 48; kC.head.pitch = -2.0 * deg;
        kC.earL.pitch = 8.0 * deg; kC.earL.splay = 14.0 * deg;
        kC.earR.pitch = 8.0 * deg; kC.earR.splay = 14.0 * deg;
        kC.tail.lift = 30.0 * deg; kC.tail.curlUp = 10.0 * deg; kC.tail.side = -25.0 * deg; kC.tail.curlSide = -95.0 * deg;
        kC.eyes.dizzy = 0.7;

        CatPose kA = wideStance;
        kA.root.roll = -10.0 * deg;
        kA.chest.x = 6; kA.chest.y = 24;
        kA.pelvis.x = 3; kA.pelvis.y = 22;
        kA.head.x = 12; kA.head.y = 44; kA.head.roll = -18.0 * deg; kA.head.pitch = 4.0 * deg;
        kA.tail.lift = 45.0 * deg; kA.tail.side = 25.0 * deg; kA.tail.curlSide = 60.0 * deg;
        kA.eyes.dizzy = 1;
        kA.legFR = CatPose::LegTarget{-14, 9, 21, 0.3};
        kA.legBR.y = 4;

        CatPose kBigC = wideStance;
        kBigC.root.roll = 13.0 * deg; kBigC.root.yaw = -10.0 * deg;
        kBigC.chest.x = -6; kBigC.chest.y = 25;
        kBigC.pelvis.x = -4; kBigC.pelvis.y = 22;
        kBigC.head.x = -14; kBigC.head.y = 45; kBigC.head.roll = 20.0 * deg; kBigC.head.pitch = -6.0 * deg;
        kBigC.tail.lift = 60.0 * deg; kBigC.tail.side = -20.0 * deg; kBigC.tail.curlSide = -50.0 * deg;
        kBigC.eyes.dizzy = 1;
        kBigC.legFL = CatPose::LegTarget{18, 17, 22, 0.2};
        kBigC.legBL.y = 9; kBigC.legBL.x = 17;

        CatPose kI = idleZero();
        kI.root.roll = 90.0 * deg; kI.root.yaw = -30.0 * deg; kI.root.x = 24; kI.root.z = 6; kI.root.y = 7;
        kI.chest.y = 25; kI.chest.z = 11;
        kI.pelvis.y = 25;
        kI.head.x = -2; kI.head.y = 38; kI.head.z = 27; kI.head.yaw = 8.0 * deg; kI.head.pitch = 40.0 * deg;
        kI.legFL = CatPose::LegTarget{12, -6, 18, 0};
        kI.legFR = CatPose::LegTarget{-6, -8, 23, 0};
        kI.legBL = CatPose::LegTarget{12, -6, -18, 0};
        kI.legBR = CatPose::LegTarget{-6, -8, -23, 0};
        kI.tail.lift = 25.0 * deg; kI.tail.side = -10.0 * deg; kI.tail.curlUp = 25.0 * deg; kI.tail.curlSide = 0;
        kI.eyes.dizzy = 1;

        CatPose kL = kI;
        kL.root.roll = 150.0 * deg; kL.root.yaw = -35.0 * deg; kL.root.x = 12; kL.root.z = 9; kL.root.y = 9;
        kL.head.y = 34; kL.head.yaw = -25.0 * deg; kL.head.pitch = 62.0 * deg;
        kL.legFL = CatPose::LegTarget{24, -13, 13, 0};
        kL.legFR = CatPose::LegTarget{-24, -9, 12, 0};
        kL.legBL = CatPose::LegTarget{26, -8, -22, 0};
        kL.legBR = CatPose::LegTarget{-18, -13, -22, 0};
        kL.tail.side = 0; kL.tail.curlUp = -20.0 * deg; kL.tail.curlSide = -55.0 * deg;

        CatPose kJ = kL;
        kJ.root.roll = 162.0 * deg; kJ.root.y = 13;
        kJ.head.pitch = 50.0 * deg;
        kJ.legFL = CatPose::LegTarget{28, -14, 18, 0};
        kJ.legBL = CatPose::LegTarget{30, -8, -28, 0};
        kJ.legFR.x = -23; kJ.legFR.y = -10;
        kJ.legBR.x = -21; kJ.legBR.y = -14;
        kJ.tail.curlUp = 20.0 * deg;

        CatPose kEA = idleZero();
        kEA.root.roll = 34.0 * deg; kEA.root.yaw = -14.0 * deg; kEA.root.x = 8; kEA.root.y = 3;
        kEA.chest.y = 18; kEA.pelvis.y = 17;
        kEA.head.x = 5; kEA.head.y = 37; kEA.head.z = 21; kEA.head.pitch = 14.0 * deg; kEA.head.roll = -16.0 * deg;
        kEA.eyes.dizzy = 0.5;
        kEA.legFL.x = 15; kEA.legFL.z = 20;
        kEA.legFR.x = -6; kEA.legFR.z = 17;
        kEA.legBL.x = 14;
        kEA.legBR.x = -7;

        CatPose kZ = wideStance;
        kZ.chest.y = 25; kZ.pelvis.y = 23.5;
        kZ.head.y = 46; kZ.head.pitch = 5.0 * deg;

        return HermiteSequence(
            {
                key(0.000, idleZero()),
                key(0.050, kV),
                key(0.130, kC),
                key(0.340, kC),
                key(0.430, kA),
                key(0.510, kBigC),
                key(0.570, kI, true),
                key(0.610, kJ),
                key(0.650, kL),
                key(0.820, kL),
                key(0.885, kEA),
                key(0.925, kZ),
                key(1.000, idleZero())
            },
            {{P_tail, 0.02}, {P_earL, 0.012}, {P_earR, 0.012}}
        );
    }();
    return seq;
}

/// Transfers `root.x/z` into body-local coordinates across `root.roll` (`aV` in `clips.js`).
void bakeRootShiftIntoBody(CatPose& q) {
    const double vx = q.root.x;
    const double vz = q.root.z;
    const double cr = std::cos(q.root.roll);
    const double sr = std::sin(q.root.roll);
    q.root.x = 0;
    q.root.z = 0;
    const double dx = vx * cr;
    const double dy = -vx * sr;
    q.pelvis.x += dx; q.pelvis.y += dy; q.pelvis.z += vz;
    q.chest.x += dx;  q.chest.y += dy;  q.chest.z += vz;
    q.head.x += dx;   q.head.y += dy;   q.head.z += vz;
    q.legFL.x += dx;  q.legFL.y += dy;  q.legFL.z += vz;
    q.legFR.x += dx;  q.legFR.y += dy;  q.legFR.z += vz;
    q.legBL.x += dx;  q.legBL.y += dy;  q.legBL.z += vz;
    q.legBR.x += dx;  q.legBR.y += dy;  q.legBR.z += vz;
}

CatPose evalSpinFall(double q) {
    CatPose v = spinFallSeq().evaluate(q);
    bakeRootShiftIntoBody(v);
    const double c = clamp((q - spinA) / (spinB - spinA));
    const double a = spinAngleAt(q);
    const double w = win(q, 0.07, 0.43, 0.05);

    v.root.yaw += a;
    applyTurnSteps(v, a, tau * 0.42, 0.5, 12.0, w);
    v.root.x += 3.5 * w * sinTau(a / tau);
    v.root.z += 3.5 * w * cosTau(a / tau);
    v.root.roll += 6.0 * deg * w * sinTau(c * 3.0);
    v.head.roll += 9.0 * deg * w * sinTau(c * 3.0 - 0.12);

    const double kickEnv = win(q, 0.64, 0.85, 0.05);
    const double kickT = (q - 0.64) / 0.115;
    v.legFL.z += 3.5 * kickEnv * sinTau(kickT);
    v.legBL.z += 3.0 * kickEnv * sinTau(kickT - 0.3);
    v.legFR.z += 2.0 * kickEnv * sinTau(kickT - 0.5);
    v.legBR.y += 2.0 * kickEnv * sinTau(kickT - 0.2);
    v.head.roll += 7.0 * deg * kickEnv * sinTau(kickT * 0.5);
    v.tail.curlUp += 40.0 * deg * bump(q, 0.745, 0.05);
    v.eyes.dizzy = ss(0.12, 0.2, q) * (1.0 - ss(0.885, 0.9, q));
    applyHeadShake(v, q, 0.885, 0.985, 3.0);
    v.eyes.phase = q < 0.92 ? 3.0 * q * tau : 0;
    v.fx.stars = ss(0.52, 0.6, q) * (1.0 - ss(0.85, 0.9, q));
    v.fx.phase = q < 0.95 ? frac(q * 3.0) : 0;
    return v;
}

// MARK: - 14. Stretch (`MV` / `stretchAt`) & Drag

/// Exact `CatClips.stretchAt(q, height)` (`$A` in `clips.js`).
CatPose evalStretchAtImpl(double q, double height) {
    const double c = clamp(height / 34.0);
    const double a = 0.5 - 0.5 * cosTau(2.0 * q);
    const double b = 0.5 - 0.5 * cosTau(q);
    CatPose p = idleZero();
    p.pelvis = CatPose::TorsoJoint{0, 32.0 - 2.0 * c, -20.0 - 1.5 * b, 0};
    p.chest = CatPose::TorsoJoint{0, 15.5 + 8.0 * c + 0.6 * a, 11.0 - b, 0};
    p.head = CatPose::Head{
        0,
        32.0 + 27.0 * c + 0.8 * a,
        21.0 - 9.0 * c - b,
        0,
        (4.0 - 2.0 * c) * deg,
        3.0 * deg * sinTau(q)
    };
    p.earL = CatPose::Ear{14.0 * deg, 8.0 * deg};
    p.earR = CatPose::Ear{14.0 * deg, 8.0 * deg};
    p.tail.lift = 74.0 * deg;
    p.tail.curlUp = 34.0 * deg;
    p.tail.side = 12.0 * deg * sinTau(q);
    p.tail.curlSide = 34.0 * deg * sinTau(q - 0.14);
    p.legFL = CatPose::LegTarget{6.5 - c, height, pawReachZ, 0};
    p.legFR = CatPose::LegTarget{-(6.5 - c), height, pawReachZ, 0};
    p.legBL.z = -22;
    p.legBR.z = -22;
    p.eyes.open = 1.0 - bump(q, 0.5, 0.05);
    return p;
}

CatPose evalStretch(double q) {
    return evalStretchAtImpl(q, 0.0);
}

/// Drag clip matching `controller.js` (`kA` grab blend: `stretchAt` upper body + extended front paws clutching target + walking hind legs!).
CatPose evalDrag(double q) {
    CatPose walk = evalWalk(q);
    const CatPose grip = evalStretchAtImpl(q, 2.0);

    walk.pelvis.x = mix(walk.pelvis.x, grip.pelvis.x, 0.85);
    walk.pelvis.y = mix(walk.pelvis.y, grip.pelvis.y, 0.85);
    walk.pelvis.z = mix(walk.pelvis.z, grip.pelvis.z, 0.85);
    walk.chest.x = mix(walk.chest.x, grip.chest.x, 0.90);
    walk.chest.y = mix(walk.chest.y, grip.chest.y, 0.90);
    walk.chest.z = mix(walk.chest.z, grip.chest.z, 0.90);
    walk.head.x = mix(walk.head.x, grip.head.x, 0.90);
    walk.head.y = mix(walk.head.y, grip.head.y, 0.90);
    walk.head.z = mix(walk.head.z, grip.head.z, 0.90);
    walk.head.pitch = mix(walk.head.pitch, grip.head.pitch, 0.90);
    walk.head.roll = mix(walk.head.roll, grip.head.roll, 0.90);
    walk.earL = grip.earL;
    walk.earR = grip.earR;
    walk.tail.lift = mix(walk.tail.lift, grip.tail.lift, 0.90);
    walk.tail.curlUp = mix(walk.tail.curlUp, grip.tail.curlUp, 0.90);
    walk.legFL = grip.legFL;
    walk.legFR = grip.legFR;
    walk.legBL.z -= 5.0;
    walk.legBR.z -= 5.0;
    return walk;
}

// MARK: - 15. Meow (`wA` + `f` / `scream` + `rA`)

CatPose evalMeow(double q) {
    CatPose v = idleZero();
    applyScream(v, meowEnvelope(q), 1.0, q * 1.1);
    return v;
}

// MARK: - 16. Roll (`Y` + `l`, plus interactive scroll curl helper)

const CatPose& rollBase() {
    static const CatPose value = [] {
        CatPose p = CatPose::rest();
        p.root.pivotY = 22;
        p.pelvis = CatPose::TorsoJoint{0, 18, -10, 0};
        p.chest = CatPose::TorsoJoint{0, 26, 0, 0};
        p.head = CatPose::Head{0, 21, 14, 0, 32.0 * deg, 0};
        p.legFL = CatPose::LegTarget{7, 3, 6, 1};
        p.legFR = CatPose::LegTarget{-7, 3, 6, 1};
        p.legBL = CatPose::LegTarget{9, 2, -2, 1};
        p.legBR = CatPose::LegTarget{-9, 2, -2, 1};
        p.tail.lift = -115.0 * deg;
        p.tail.curlUp = -120.0 * deg;
        p.tail.ground = 0;
        return p;
    }();
    return value;
}

CatPose evalRollCycle(double q) {
    CatPose v = rollBase();
    const double c = tau * q;
    v.root.pitch = c;
    const double a = std::pow(0.5 + 0.5 * std::cos(c - 130.0 * deg), 1.5);
    const double earP = (10.0 + 85.0 * a) * deg;
    v.earL.pitch = earP;
    v.earR.pitch = earP;
    v.root.y = 2.0 * a;
    v.shadow.scale = 1.0 - 0.06 * a;
    return v;
}

} // namespace

// MARK: - Public API

/// Evaluates a `CatPose` for any clip at normalized phase `progress` (`0.0 ... 1.0`).
CatPose evaluate(CatClip clip, double progress, double yaw, double ambientTime) {
    (void)ambientTime;
    const double t = loops(clip) ? frac(progress) : clamp(progress, 0.0, 1.0);

    switch (clip) {
    case CatClip::idle: return evalIdle(t);
    case CatClip::walk: return evalWalk(t);
    case CatClip::run: return evalRun(t);
    case CatClip::sit: return evalSit(t);
    case CatClip::loading: return evalLoading(t);
    case CatClip::lieDown: return evalLieDown(t);
    case CatClip::sleep: return evalSleep(t);
    case CatClip::wakeUp: return evalWake(t);
    case CatClip::leftPaw: return evalPawLeft(t, yaw);
    case CatClip::rightPaw: return evalPawRight(t, yaw);
    case CatClip::bothPaws: return evalPawBoth(t, yaw);
    case CatClip::drag: return evalDrag(t);
    case CatClip::spinAndFall: return evalSpinFall(t);
    case CatClip::purrAndTurn: return evalPurr360(t);
    case CatClip::stretch: return evalStretch(t);
    case CatClip::meow: return evalMeow(t);
    case CatClip::roll: return evalRollCycle(t);
    }
    return CatPose::rest();
}

/// Interpolates smoothly between two poses (`CatPose.lerp`).
CatPose blend(const CatPose& a, const CatPose& b, double weight) {
    const double w = clamp(weight, 0.0, 1.0);
    if (w <= 0.0005) return a;
    if (w >= 0.9995) return b;
    return CatPose::lerp(a, b, w);
}

double applyYarnPlay(CatPose& pose, double seconds) {
    constexpr double turn = 2.5, tapGap = .30, contact = .10, range = 7.5;
    const double elapsed = std::max(0., seconds - .40);
    const double t = std::fmod(elapsed, turn);
    const double side = std::fmod(elapsed, 2 * turn) < turn ? 1. : -1.;

    // The first nudge starts at the drop point. Later turns start where the
    // previous roll ended, even though the paws have already come to rest.
    const double start = elapsed < turn ? 0. : side * range;
    const auto roll = [](double progress) {
        const double remaining = 1 - clamp(progress);
        return 1 - remaining * remaining;
    };
    const double first = roll((t - contact) / tapGap);
    const double second = roll((t - tapGap - contact) / 2.);
    const double travel = mix(start, -side * range, .28 * first + .72 * second);
    const double swing = travel / range;

    // Lift, reach in and withdraw twice, then leave both paws planted.
    const double stroke = t < tapGap ? t : t - tapGap;
    const double reach = win(stroke, .03, .27, .09);
    const double lift = bump(stroke, .065, .065) + bump(stroke, .21, .07);
    const auto paw = [&](double pawSide) {
        CatPose::LegTarget target{pawSide * 16, 0, 18, 0};
        if (pawSide == side) {
            const double inward = ss(contact, .18, stroke);
            target.x = mix(target.x, travel + side * (13 - 4 * inward), reach) + side * 3 * lift;
            target.y = 2 * reach + 8 * lift;
            target.z += 13 * reach;
            target.curl = .32 * lift;
        }
        return target;
    };
    CatPose play = pose;
    play.legFL = paw(1);
    play.legFR = paw(-1);
    play.head.x += 2 * swing;
    play.head.y -= 3 + reach;
    play.head.yaw = .13 * swing;
    play.head.pitch = .32;
    play.head.roll = -.08 * swing;
    play.eyes.lookX = .6 * swing;
    play.eyes.lookY = -.8;
    const double weight = clamp((seconds - .20) / .18, 0., 1.);
    pose = blend(pose, play, weight);
    return travel * weight;
}

/// Subtle stand-up perk-up anticipation when exiting Sit on a micro-move.
CatPose evaluateSitStandUpAnticipation(double weight) {
    const double w = clamp(weight, 0.0, 1.0);
    CatPose p = idleZero();
    p.pelvis.y += 1.5;
    p.chest.y -= 2.0;
    p.chest.z += 3.0;
    p.head.y -= 3.0;
    p.head.z += 3.5;
    p.head.pitch += 4.0 * deg;
    p.tail.lift = 18.0 * deg;
    p.tail.curlUp = 20.0 * deg;
    return blend(idleZero(), p, w);
}

/// Exact `CatClips.stretchAt(q, height)` (`$A` in `clips.js`).
CatPose evalStretchAt(double q, double height) {
    return evalStretchAtImpl(q, height);
}

double meowEnvelope(double q) {
    return ss(0.03, 0.17, q) * (1.0 - ss(0.72, 0.95, q)) - 0.16 * bump(q, 0.03, 0.05);
}

/// Layers expressive meow facial/posture animation and speech bubble onto any base pose (`scream` in `clips.js`).
void applyScream(CatPose& pose, double rawEnv, double loudness, double clockSec) {
    const double c = rawEnv * (0.6 + 0.4 * loudness);
    const double clamped = clamp(rawEnv, 0.0, 1.0);
    const double posLoud = std::max(0.0, rawEnv) * loudness;

    pose.pelvis.y += -1.5 * c;
    pose.chest.y += 3.0 * c;
    pose.chest.z += 1.5 * c;
    pose.head.y += 6.0 * c;
    pose.head.z += 3.0 * c;
    pose.head.pitch += -19.0 * deg * c;
    pose.earL.pitch += 20.0 * deg * c;
    pose.earL.splay += 16.0 * deg * c;
    pose.earR.pitch += 20.0 * deg * c;
    pose.earR.splay += 16.0 * deg * c;
    pose.tail.lift += 16.0 * deg * c;
    pose.tail.curlUp += -22.0 * deg * c;

    pose.mouth.open = std::max(pose.mouth.open, clamped * (0.62 + 0.38 * loudness) * (1.0 + 0.07 * std::sin(clockSec * 41.0)));
    pose.head.x += 0.5 * posLoud * std::sin(clockSec * 67.0);
    pose.head.roll += 1.6 * deg * posLoud * std::sin(clockSec * 53.0);
    pose.eyes.happy = std::max(pose.eyes.happy, ss(0.3, 0.7, rawEnv));
    pose.fx.meow = std::max(pose.fx.meow, clamped);
    pose.fx.loud = loudness;
    pose.fx.boil = static_cast<double>(static_cast<int>(std::floor(clockSec * 7.0)) % 3);
}

/// Evaluates continuous scroll-driven 3D roll with smooth curl-in/out between standing and `rollBase`.
CatPose evaluateRoll(double angle, double rawCurl, double landingBounce) {
    const double curl = clamp(rawCurl, 0.0, 1.0);
    const double q = frac(angle / tau);
    const CatPose rolled = evalRollCycle(q);
    if (curl >= 0.995) return rolled;

    CatPose base = idleZero();
    if (landingBounce > 0.01) {
        const double b = std::sin(std::min(1.0, landingBounce) * pi);
        base.root.squash = 1.0 - 0.05 * b;
        base.tail.lift = mix(base.tail.lift, 16.0 * deg, b);
        base.tail.curlUp = mix(base.tail.curlUp, 18.0 * deg, b);
    }
    return CatPose::lerp(base, rolled, ss(0.0, 1.0, curl));
}

} // namespace CatAnimations
} // namespace cat
