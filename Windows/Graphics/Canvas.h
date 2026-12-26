#pragma once
#include "CatRenderer.h"
#include <wrl/client.h>
#include <optional>
#include <initializer_list>
namespace cat {
struct RigWorkspace;
using Color=D2D1_COLOR_F;
inline Color rgb(unsigned hex,double alpha=1){return D2D1::ColorF(hex,float(alpha));}
inline Color rgba(double r,double g,double b,double a=1){return D2D1::ColorF(float(r),float(g),float(b),float(a));}
struct Palette {
    Color fur,rim,eye,lid;
    std::optional<Color> pupil;
    Vec3 spinLight,spinDark;
    std::optional<Color> stripe;
    Color mouth,sticker;
};
using Points=std::vector<Point>;
using Path=Microsoft::WRL::ComPtr<ID2D1PathGeometry>;
using Bounds=std::array<double,4>;
// Coordinates are in the projected Y-down rig frame. Each stroke has round caps and joins.
class Canvas {
    ID2D1RenderTarget* rt;
    Microsoft::WRL::ComPtr<ID2D1Factory> factory;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> style;
    Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
    Path path;
    bool figure=false;
    D2D1_MATRIX_3X2_F original;
    ID2D1Brush* ink(Color color);
public:
    explicit Canvas(ID2D1RenderTarget* rt);
    ~Canvas();
    void begin();
    void cubic(Point a,Point b,Point end);
    void move(Point p);
    void line(Point p);
    void quad(Point control,Point end);
    void close();
    Path finish();
    void fill(Color color);
    void stroke(Color color,double width);
    void fill(const Path& shape,Color color);
    void stroke(const Path& shape,Color color,double width);
    void polygon(const Points& points,Color color);
    void polyline(const Points& points,Color color,double width,bool closed=false);
    void ellipse(Point center,double rx,double ry,Color color);
    void ring(Point center,double rx,double ry,Color color,double width);
    void clip(const Path& shape);
    void unclip();
    D2D1::Matrix3x2F transform() const;
    void transform(const D2D1::Matrix3x2F& m);
};
void drawFace(Canvas&,const RigWorkspace&,const SolvedCatRig&,const CatPose&,const Palette&,double effScale,bool hi);
void drawFX(Canvas&,const SolvedCatRig&,const CatPose&,bool front,const Bounds& viewBounds);
void drawBones(Canvas&,const SolvedCatRig&,double scale);
bool fillPattern(ID2D1RenderTarget*,const Path&,const RigWorkspace&,const SolvedCatRig&,Color base,CatCoat,double scale);
void drawMarkings(Canvas&,RigWorkspace&,const SolvedCatRig&,const CatPose&,const Palette&,CatCoat,bool hi);
void drawDepthRim(Canvas&,RigWorkspace&,const SolvedCatRig&,Color rimColor,double effScale);
}
