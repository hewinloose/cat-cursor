#pragma once
#include "Canvas.h"
#include <wincodec.h>
namespace cat {
using Microsoft::WRL::ComPtr;
// A single premultiplied Direct2D surface for both layered windows and PNG export.
class Bitmap {
    ComPtr<IWICImagingFactory> wic;
    ComPtr<ID2D1Factory> factory;
    ComPtr<IWICBitmap> image;
    ComPtr<ID2D1RenderTarget> target;
    HDC dc=nullptr;
    HBITMAP dib=nullptr;
    HGDIOBJ previous=nullptr;
    void* pixels=nullptr;
    int width=0,height=0;
    void releaseDib();
public:
    Bitmap();
    ~Bitmap();
    Bitmap(const Bitmap&)=delete;
    Bitmap& operator=(const Bitmap&)=delete;
    ID2D1RenderTarget* begin(int w,int h);
    void end();
    void present(HWND window,POINT center);
    void save(const wchar_t* path);
};
void exportSheet(const wchar_t* path,bool ears);
void exportCoats(const wchar_t* path);
}
