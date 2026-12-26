#include "Canvas.h"
#include <stdexcept>
namespace cat {
static void check(HRESULT hr){if(FAILED(hr)) throw std::runtime_error("Direct2D resource creation failed");}
static D2D1_POINT_2F pt(Point p){return {float(p.x),float(p.y)};}
Canvas::Canvas(ID2D1RenderTarget* target):rt(target){
    rt->GetFactory(&factory); rt->GetTransform(&original);
    check(rt->CreateSolidColorBrush(rgb(0),&brush));
    auto props=D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND,D2D1_CAP_STYLE_ROUND,D2D1_CAP_STYLE_ROUND,D2D1_LINE_JOIN_ROUND);
    check(factory->CreateStrokeStyle(props,nullptr,0,&style));
}
Canvas::~Canvas(){rt->SetTransform(original);}
ID2D1Brush* Canvas::ink(Color c){brush->SetColor(c);return brush.Get();}
void Canvas::begin(){
    check(factory->CreatePathGeometry(path.ReleaseAndGetAddressOf()));
    check(path->Open(sink.ReleaseAndGetAddressOf()));
    sink->SetFillMode(D2D1_FILL_MODE_WINDING);figure=false;
}
void Canvas::move(Point p){
    if(figure)sink->EndFigure(D2D1_FIGURE_END_OPEN);
    sink->BeginFigure(pt(p),D2D1_FIGURE_BEGIN_FILLED);figure=true;
}
void Canvas::line(Point p){sink->AddLine(pt(p));}
void Canvas::quad(Point a,Point b){sink->AddQuadraticBezier(D2D1::QuadraticBezierSegment(pt(a),pt(b)));}
void Canvas::cubic(Point a,Point b,Point end){sink->AddBezier(D2D1::BezierSegment(pt(a),pt(b),pt(end)));}
void Canvas::close(){if(figure)sink->EndFigure(D2D1_FIGURE_END_CLOSED);figure=false;}
Path Canvas::finish(){
    if(figure)sink->EndFigure(D2D1_FIGURE_END_OPEN);
    check(sink->Close());sink.Reset();figure=false;return std::move(path);
}
void Canvas::fill(Color c){fill(finish(),c);}
void Canvas::stroke(Color c,double w){stroke(finish(),c,w);}
void Canvas::fill(const Path& p,Color c){rt->FillGeometry(p.Get(),ink(c));}
void Canvas::stroke(const Path& p,Color c,double w){rt->DrawGeometry(p.Get(),ink(c),float(w),style.Get());}
void Canvas::polygon(const Points& points,Color c){
    if(points.size()<3)return;
    begin();move(points.front());for(size_t i=1;i<points.size();++i)line(points[i]);close();fill(c);
}
void Canvas::polyline(const Points& points,Color c,double w,bool closed){
    if(points.size()<2)return;
    begin();move(points.front());for(size_t i=1;i<points.size();++i)line(points[i]);
    if(closed)close();
    stroke(c,w);
}
void Canvas::ellipse(Point p,double rx,double ry,Color c){rt->FillEllipse(D2D1::Ellipse(pt(p),float(rx),float(ry)),ink(c));}
void Canvas::ring(Point p,double rx,double ry,Color c,double w){rt->DrawEllipse(D2D1::Ellipse(pt(p),float(rx),float(ry)),ink(c),float(w));}
void Canvas::clip(const Path& shape){rt->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(),shape.Get()),nullptr);}
void Canvas::unclip(){rt->PopLayer();}
D2D1::Matrix3x2F Canvas::transform()const{D2D1::Matrix3x2F t;rt->GetTransform(&t);return t;}
void Canvas::transform(const D2D1::Matrix3x2F& m){rt->SetTransform(m);}
}
