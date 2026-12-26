#include "../Core/CatAnimations.h"
#include "../Graphics/CatRenderer.h"
#include <wincodec.h>
#include <wrl/client.h>
#include <cstdio>
#include <stdexcept>

using namespace cat;
using Microsoft::WRL::ComPtr;

static void check(HRESULT hr){
    if(FAILED(hr))throw std::runtime_error("Blink test rendering failed");
}

int main(){
    check(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED));
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICBitmap> image;
    ComPtr<ID2D1Factory> factory;
    ComPtr<ID2D1RenderTarget> target;
    check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&wic)));
    check(wic->CreateBitmap(320,320,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&image));
    check(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,factory.GetAddressOf()));
    check(factory->CreateWicBitmapRenderTarget(image.Get(),D2D1::RenderTargetProperties(),&target));

    // Same frontal pose as exportCoats. Both eye centers are still inside the lids at 20%.
    auto pose=CatAnimations::evaluate(CatClip::idle,.08,0);
    constexpr int eyeCenters[] = {143,178};
    constexpr int topY=149,centerY=159;
    struct Sample { double open; int rimY; };
    constexpr Sample samples[]={{1.,149},{.424,153},{.2,154}};
    int failures=0;
    for(int i=0;i<coatCount;++i){
        DWORD reference[2]{},rim[2]{};
        for(auto [open,rimY]:samples){
            pose.eyes.open=open;
            target->BeginDraw();
            target->Clear();
            drawCat(target.Get(),D2D1::RectF(0,0,320,320),pose,0,127,{CatCoat(i)});
            check(target->EndDraw());
            for(int eye=0;eye<2;++eye){
                // Sample the upper rim as well as the center: a dark lid around
                // an intact pupil can make the entire half-open eye look black.
                WICRect column{eyeCenters[eye],topY,1,centerY-topY+1};
                DWORD pixels[centerY-topY+1];
                check(image->CopyPixels(&column,4,sizeof(pixels),reinterpret_cast<BYTE*>(pixels)));
                const DWORD centerColor=pixels[centerY-topY],rimColor=pixels[rimY-topY];
                if(open==1){
                    reference[eye]=centerColor;
                    rim[eye]=rimColor;
                }else if(centerColor!=reference[eye]||rimColor!=rim[eye]){
                    std::fprintf(stderr,"Lost eye fill or rim: coat %d, eye %d, open %.3f\n",i,eye,open);
                    ++failures;
                }
            }
        }
    }
    if(failures)return 1;
    std::printf("OK: blink eye fill and rim for %d coats\n",coatCount);
}
