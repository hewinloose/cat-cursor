#pragma once
#include "../Core/CatSkeleton.h"
#include <d2d1.h>

namespace cat {
struct RenderOptions {
    CatCoat coat=CatCoat::black;
    bool showBones=false,showShadow=true,showPlatform=false;
    int platformActiveDirection=-1;
    double stickerOutlineScale=1;
};
// Draw into an existing BeginDraw / EndDraw pass. Rect and ppu are in target pixels.
void drawCat(ID2D1RenderTarget* target,D2D1_RECT_F rect,const CatPose& pose,double yaw,double pixelsPerUnit,const RenderOptions& options={});
}
