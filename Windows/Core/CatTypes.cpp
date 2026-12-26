#include "CatTypes.h"

namespace cat {

/// Standing pose matching `CatClips` idle neutral stance (`mq` in `clips.js`).
CatPose CatPose::neutralStanding() {
    CatPose p = rest();
    p.pelvis.y = 28;
    p.pelvis.z = -16.5;
    p.chest.y = 29.5;
    p.chest.z = 14;
    p.head.y = 53;
    p.head.z = 23;
    p.tail.lift = 50.0 * deg;
    p.tail.curlUp = 55.0 * deg;
    return p;
}

/// Exact `CatPose.lerp(a, b, t)` with angular shortest-path wrapping on
/// `root.yaw`, `root.roll`, `root.pitch`, `head.yaw`, and `tail.phase`.
CatPose CatPose::lerp(const CatPose& a, const CatPose& b, double rawT) {
    const double t = rawT;
    const auto mx = [t](double x, double y) { return x + (y - x) * t; };
    const auto ma = [t](double x, double y) { return x + wrap(y - x) * t; };

    CatPose out;
    out.root = Root{
        mx(a.root.x, b.root.x),
        mx(a.root.y, b.root.y),
        mx(a.root.z, b.root.z),
        ma(a.root.yaw, b.root.yaw),
        ma(a.root.pitch, b.root.pitch),
        ma(a.root.roll, b.root.roll),
        mx(a.root.pivotY, b.root.pivotY),
        mx(a.root.squash, b.root.squash)
    };
    out.pelvis = TorsoJoint{
        mx(a.pelvis.x, b.pelvis.x),
        mx(a.pelvis.y, b.pelvis.y),
        mx(a.pelvis.z, b.pelvis.z),
        mx(a.pelvis.roll, b.pelvis.roll)
    };
    out.chest = TorsoJoint{
        mx(a.chest.x, b.chest.x),
        mx(a.chest.y, b.chest.y),
        mx(a.chest.z, b.chest.z),
        mx(a.chest.roll, b.chest.roll)
    };
    out.head = Head{
        mx(a.head.x, b.head.x),
        mx(a.head.y, b.head.y),
        mx(a.head.z, b.head.z),
        ma(a.head.yaw, b.head.yaw),
        mx(a.head.pitch, b.head.pitch),
        mx(a.head.roll, b.head.roll)
    };
    out.earL = Ear{
        mx(a.earL.pitch, b.earL.pitch),
        mx(a.earL.splay, b.earL.splay)
    };
    out.earR = Ear{
        mx(a.earR.pitch, b.earR.pitch),
        mx(a.earR.splay, b.earR.splay)
    };
    out.legFL = LegTarget{
        mx(a.legFL.x, b.legFL.x),
        mx(a.legFL.y, b.legFL.y),
        mx(a.legFL.z, b.legFL.z),
        mx(a.legFL.curl, b.legFL.curl)
    };
    out.legFR = LegTarget{
        mx(a.legFR.x, b.legFR.x),
        mx(a.legFR.y, b.legFR.y),
        mx(a.legFR.z, b.legFR.z),
        mx(a.legFR.curl, b.legFR.curl)
    };
    out.legBL = LegTarget{
        mx(a.legBL.x, b.legBL.x),
        mx(a.legBL.y, b.legBL.y),
        mx(a.legBL.z, b.legBL.z),
        mx(a.legBL.curl, b.legBL.curl)
    };
    out.legBR = LegTarget{
        mx(a.legBR.x, b.legBR.x),
        mx(a.legBR.y, b.legBR.y),
        mx(a.legBR.z, b.legBR.z),
        mx(a.legBR.curl, b.legBR.curl)
    };
    out.tail = TailParams{
        mx(a.tail.lift, b.tail.lift),
        mx(a.tail.side, b.tail.side),
        mx(a.tail.curlUp, b.tail.curlUp),
        mx(a.tail.curlSide, b.tail.curlSide),
        mx(a.tail.wave, b.tail.wave),
        ma(a.tail.phase, b.tail.phase),
        mx(a.tail.ground, b.tail.ground)
    };
    out.eyes = Eyes{
        mx(a.eyes.open, b.eyes.open),
        mx(a.eyes.lookX, b.eyes.lookX),
        mx(a.eyes.lookY, b.eyes.lookY),
        mx(a.eyes.happy, b.eyes.happy),
        mx(a.eyes.dizzy, b.eyes.dizzy),
        mx(a.eyes.phase, b.eyes.phase)
    };
    out.mouth = Mouth{mx(a.mouth.open, b.mouth.open)};
    out.spinner = Spinner{
        mx(a.spinner.alpha, b.spinner.alpha),
        mx(a.spinner.phase, b.spinner.phase)
    };
    out.shadow = Shadow{
        mx(a.shadow.alpha, b.shadow.alpha),
        mx(a.shadow.scale, b.shadow.scale)
    };
    out.fx = CatFXState{
        mx(a.fx.zzz, b.fx.zzz),
        mx(a.fx.hearts, b.fx.hearts),
        mx(a.fx.stars, b.fx.stars),
        mx(a.fx.impactL, b.fx.impactL),
        mx(a.fx.impactR, b.fx.impactR),
        mx(a.fx.purr, b.fx.purr),
        mx(a.fx.meow, b.fx.meow),
        mx(a.fx.loud, b.fx.loud),
        mx(a.fx.boil, b.fx.boil),
        mx(a.fx.phase, b.fx.phase)
    };
    return out;
}

/// Mirrors a pose left-to-right (`YV` in `clips.js`, used for `pawRight` from `pawLeft`).
CatPose CatPose::mirroredX() const {
    CatPose out = *this;
    out.earL = earR;
    out.earR = earL;
    out.legFL = legFR;
    out.legFR = legFL;
    out.legBL = legBR;
    out.legBR = legBL;

    out.root.x = -out.root.x;
    out.root.yaw = -out.root.yaw;
    out.root.roll = -out.root.roll;
    out.pelvis.x = -out.pelvis.x;
    out.pelvis.roll = -out.pelvis.roll;
    out.chest.x = -out.chest.x;
    out.chest.roll = -out.chest.roll;
    out.head.x = -out.head.x;
    out.head.yaw = -out.head.yaw;
    out.head.roll = -out.head.roll;
    out.legFL.x = -out.legFL.x;
    out.legFR.x = -out.legFR.x;
    out.legBL.x = -out.legBL.x;
    out.legBR.x = -out.legBR.x;
    out.tail.side = -out.tail.side;
    out.tail.curlSide = -out.tail.curlSide;
    out.eyes.lookX = -out.eyes.lookX;
    const double tmpImpact = out.fx.impactL;
    out.fx.impactL = out.fx.impactR;
    out.fx.impactR = tmpImpact;
    return out;
}

} // namespace cat
