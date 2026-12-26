#include "Bitmap.h"
#include "../Core/CatAnimations.h"
#include <system_error>
namespace cat {
static void check(HRESULT hr){if(FAILED(hr))throw std::system_error(hr,std::system_category());}
Bitmap::Bitmap(){
    check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&wic)));
    check(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,factory.GetAddressOf()));
}
void Bitmap::releaseDib(){
    if(dc){SelectObject(dc,previous);DeleteDC(dc);dc=nullptr;}
    if(dib){DeleteObject(dib);dib=nullptr;}
}
Bitmap::~Bitmap(){releaseDib();}
ID2D1RenderTarget* Bitmap::begin(int w,int h){
    if(!target||w!=width||h!=height){
        target.Reset();image.Reset();releaseDib();width=w;height=h;
        check(wic->CreateBitmap(w,h,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&image));
        auto props=D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96,96);
        check(factory->CreateWicBitmapRenderTarget(image.Get(),props,&target));
    }
    target->BeginDraw();target->Clear(rgb(0,0));return target.Get();
}
void Bitmap::end(){check(target->EndDraw());}
void Bitmap::present(HWND window,POINT center){
    if(!dib){
        BITMAPINFO bmi{};bmi.bmiHeader={sizeof(BITMAPINFOHEADER),width,-height,1,32,BI_RGB,0,0,0,0,0};
        dc=CreateCompatibleDC(nullptr);dib=CreateDIBSection(dc,&bmi,DIB_RGB_COLORS,&pixels,nullptr,0);
        if(!dc||!dib)throw std::runtime_error("DIB allocation failed");
        previous=SelectObject(dc,dib);
    }
    check(image->CopyPixels(nullptr,width*4,width*height*4,static_cast<BYTE*>(pixels)));
    POINT dst{center.x-width/2,center.y-height/2},src{};SIZE size{width,height};
    BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
    if(UpdateLayeredWindow(window,nullptr,&dst,&size,dc,&src,0,&blend,ULW_ALPHA)&&!IsWindowVisible(window))
        ShowWindow(window,SW_SHOWNOACTIVATE);
}
void Bitmap::save(const wchar_t* path){
    ComPtr<IWICStream> stream;check(wic->CreateStream(&stream));check(stream->InitializeFromFilename(path,GENERIC_WRITE));
    ComPtr<IWICBitmapEncoder> encoder;check(wic->CreateEncoder(GUID_ContainerFormatPng,nullptr,&encoder));
    check(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache));
    ComPtr<IWICBitmapFrameEncode> frame;check(encoder->CreateNewFrame(&frame,nullptr));check(frame->Initialize(nullptr));
    check(frame->SetSize(width,height));auto fmt=GUID_WICPixelFormat32bppBGRA;check(frame->SetPixelFormat(&fmt));
    ComPtr<IWICBitmapSource> src;check(WICConvertBitmapSource(fmt,image.Get(),&src));
    check(frame->WriteSource(src.Get(),nullptr));check(frame->Commit());check(encoder->Commit());
}
// Keep the original action and ear sheets stable for pixel regression checks.
void exportCoats(const wchar_t* path){
    struct View { CatClip clip; double progress,yaw; };
    constexpr View views[]={{CatClip::idle,.08,0},{CatClip::walk,.3,-53},
        {CatClip::rightPaw,.39,40},{CatClip::idle,.08,145},
        {CatClip::sleep,.41,-70},{CatClip::roll,.44,35}};
    constexpr int cell=320;
    Bitmap bitmap;
    auto target=bitmap.begin(coatCount*cell,int(std::size(views))*cell);
    int row=0;
    for(auto view:views){
        double yaw=view.yaw*deg;
        auto pose=CatAnimations::evaluate(view.clip,view.progress,yaw);
        for(int i=0;i<coatCount;++i){
            float x=float(i*cell),y=float(row*cell);
            drawCat(target,D2D1::RectF(x,y,x+cell,y+cell),pose,yaw,127,{CatCoat(i)});
        }
        ++row;
    }
    bitmap.end();bitmap.save(path);
}
void exportSheet(const wchar_t* path,bool ears){
    Bitmap bitmap;int cols=ears?5:6,rows=ears?3:4,cell=ears?512:300;
    auto target=bitmap.begin(cols*cell,rows*cell);
    constexpr double phase[]={.08,.3,.44,.23,.44,.75,.41,.56,.39,.39,.4,.25,.62,.5,.35,.37,.35};
    constexpr int angles[]={-90,-45,0,45,90,-24,-12,0,12,24,-135,-60,0,60,135};
    for(int i=0;i<cols*rows;i++){
        float x=float(i%cols*cell),y=float(i/cols*cell);
        auto rect=D2D1::RectF(x,y,x+cell,y+cell);RenderOptions opt;
        int clip=ears?0:i<17?i:0;
        opt.coat=CatCoat(ears?0:i<17?i%5:i<22?i-17:0);opt.showBones=ears?i>=10:i==23;
        double yaw=ears?angles[i]*deg:i<17?-pi/4:i==22?pi/2:0;
        auto pose=ears?CatPose::rest():CatAnimations::evaluate(CatClip(clip),phase[clip],yaw);
        target->PushAxisAlignedClip(rect,D2D1_ANTIALIAS_MODE_ALIASED);
        drawCat(target,rect,pose,yaw,ears?192:121,opt);
        target->PopAxisAlignedClip();
    }
    bitmap.end();bitmap.save(path);
}
}
