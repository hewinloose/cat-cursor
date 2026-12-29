#include "Canvas.h"
#include "RigWorkspace.h"
#include <algorithm>

namespace cat {
namespace {
using namespace CatRigSpec;
using Rig = RigWorkspace;

// Keep the socks distinct from the almost-white sticker outline.
const Color tuxedoWhite=rgb(0xdedfe0);
double ramp(double a,double b,double x){
    double t=std::clamp((x-a)/(b-a),0.,1.);
    return t*t*(3-2*t);
}
Color blend(Color a,Color b,double t){
    return rgba(a.r+(b.r-a.r)*t,a.g+(b.g-a.g)*t,a.b+(b.b-a.b)*t);
}
uint32_t bgra(Color c){
    auto byte=[](float v){return uint32_t(v*255+.5f);};
    return 0xff000000u | byte(c.r)<<16 | byte(c.g)<<8 | byte(c.b);
}

// Invert the actual head basis (including root squash), not just its rotation.
struct Pattern {
    const SolvedCatRig& rig;
    Color base;
    CatCoat coat;
    Vec3 hx,hy,hz,along,side;
    int tailStart=0;
    double tailStep=0;
    Pattern(const Rig& w,const SolvedCatRig& r,Color fur,CatCoat type):rig(r),base(fur),coat(type){
        auto x=r.headAxisX,y=r.headAxisY,z=r.headAxisZ;
        double inv=1/x.dot(y.cross(z));
        hx=y.cross(z)*(inv/skull.x);
        hy=z.cross(x)*(inv/skull.y);
        hz=x.cross(y)*(inv/skull.z);
        along=(r.chest-r.pelvis).normalized();
        side=r.back.cross(along).normalized({1,0,0});
        for(auto span:w.spans)if(span.part==Rig::partTail){
            tailStart=span.a;
            tailStep=1./(span.b-span.a);
        }
    }
    Color shade(double amount) const {
        bool gold=coat==CatCoat::goldenShaded;
        auto mid=gold?rgb(0xf3ad48):rgb(0xb8c4d3);
        auto tip=gold?rgb(0x885127):rgb(0x455064);
        double midWeight=gold?ramp(-.09,.75,amount):ramp(-.13,.79,amount);
        double tipWeight=gold?ramp(.45,1.20,amount):ramp(.41,1.24,amount);
        return blend(blend(base,mid,midWeight),tip,tipWeight);
    }
    // Ticked coat: increase the dark guard hair contribution along the spine.
    Color ruddy(double amount) const {
        auto warm=blend(rgb(0xffc175),base,ramp(-.82,.37,amount));
        return blend(warm,rgb(0x672f21),ramp(.04,1.32,amount));
    }
    Color head(Vec3 p,int part) const {
        auto d=p-rig.head;
        double x=hx.dot(d),y=hy.dot(d),z=hz.dot(d);
        if(coat==CatCoat::ragdoll){
            // A white inverted V widens down the muzzle between the dark points.
            double blaze=ramp(-.095,.095,.24-.48*y+.28*std::min(y,0.)*y-std::abs(x))*ramp(.12,.68,z);
            double mask=ramp(-.75,-.02,y)*(1-blaze);
            double points=.55+.37*ramp(-.39,.94,z)+.08*std::abs(x);
            points=points+(1-points)*ramp(.58,1.31,y);
            return blend(base,blend(rgb(0xd2b8a3),rgb(0x604339),points),mask);
        }
        if(coat==CatCoat::calico){
            auto black=rgb(0x302d32),ginger=rgb(0xeb8836);
            double split=x+.13*y+.1*z;
            double width=std::max(-.08,.12-.34*y+.09*z);
            double orange=ramp(-.085,.085,-split-width)*ramp(-.59,-.34,y+.15*z);
            double ink=ramp(-.08,.08,split-width)*ramp(-.41,-.18,y-.12*z);
            auto fur=blend(blend(base,ginger,orange),black,ink);
            if(part>=Rig::partEarL)return blend(fur,part==Rig::partEarL?black:ginger,ramp(.61,1.05,y));
            return fur;
        }
        double cheek=std::abs(x);
        if(coat==CatCoat::siamese){
            // Seal points: one soft mask across both eyes, never on the occiput.
            double mask=ramp(.10,.82,z)*(1-ramp(.28,1.,x*x+1.45*(y+.13)*(y+.13)));
            double ears=ramp(.45,1.24,y+.26*cheek);
            double point=std::max(mask,ears);
            return blend(blend(base,rgb(0xba9074),ramp(0,.64,point)),rgb(0x422c2b),ramp(.24,1.,point));
        }
        double muzzle=ramp(.45,.90,z)*ramp(.12,-.4,y+.42*cheek);
        if(coat==CatCoat::abyssinian){
            double brow=ramp(.31,.98,z)*ramp(-.02,.31,y)*ramp(.76,.32,y)*ramp(.25,.01,std::abs(cheek-.45));
            auto fur=ruddy(.22+.46*y+.25*cheek-.22*z);
            return blend(fur,rgb(0xffdb9e),std::max(muzzle,.76*brow));
        }
        if(coat==CatCoat::blackTabby){
            auto fur=blend(base,rgb(0x22222a),ramp(.27,1.38,y+.2*cheek));
            return blend(fur,rgb(0x858591),muzzle);
        }
        double crown=.41+.47*y+.14*std::abs(x)-.18*z;
        return shade(crown+(.98-crown)*ramp(.69,1.8,y));
    }
    Color body(Vec3 p) const {
        if(coat==CatCoat::tuxedo){
            // Anchor the bib to the front of the chest, independent of head turns.
            auto d=p-rig.chest;
            double x=d.dot(side)/8.5,y=(d.dot(rig.frame.dir({0,1,0}))+3.5)/11.5;
            double front=ramp(1.5,10.5,d.dot(rig.frame.dir({0,0,1})));
            return blend(base,tuxedoWhite,front*ramp(1.28,.72,x*x+y*y));
        }
        auto d=p-rig.spine;
        double x=d.dot(side)/16,y=d.dot(rig.back)/16,z=d.dot(along)/std::max(12.,rig.spineLen*.5);
        if(coat==CatCoat::ragdoll)return blend(base,rgb(0xc4a28c),ramp(-.4,1.05,y-.22*z));
        if(coat==CatCoat::calico){
            auto patch=[&](double cx,double cy,double cz,double radius){
                double u=x-cx,v=y-cy,t=z-cz;
                return ramp(1.2,.8,(u*u+v*v+t*t)/(radius*radius));
            };
            double orange=std::max(patch(.63,.62,-.97,.94),patch(-.66,.52,.52,.78));
            double black=std::max(patch(-.51,.4,-1.23,.85),patch(.42,.76,.65,.91));
            return blend(blend(base,rgb(0xeb8836),orange),rgb(0x302d32),black);
        }
        if(coat==CatCoat::siamese)return blend(base,rgb(0xc99f7d),ramp(-.32,1.46,y-.25*z));
        if(coat==CatCoat::abyssinian){
            double spine=ramp(.52,0.,std::abs(x))*ramp(.26,1.01,y);
            return ruddy(.72*y+.58*spine-.12*z);
        }
        if(coat==CatCoat::blackTabby)return blend(base,rgb(0x2c2d36),ramp(-.11,1.29,y));
        return shade(.45+.5*y-.08*z);
    }
    double tailPosition(double u,Vec3 p) const {
        // Measure along local segments, not discrete ellipsoid indices or
        // distant segments that may pass nearby when the tail curls.
        const int center=int(std::round(u*tailN));
        double nearest=0, distance=0;
        for(int i=std::max(0,center-1);i<std::min(tailN,center+1);++i){
            const auto segment=rig.tail[i+1]-rig.tail[i];
            const auto offset=p-rig.tail[i];
            const double t=std::clamp(offset.dot(segment)/std::max(1e-6,segment.dot(segment)),0.,1.);
            const auto delta=offset-segment*t;
            const double d=delta.dot(delta);
            if(i==std::max(0,center-1)||d<distance){distance=d;nearest=(i+t)/tailN;}
        }
        return nearest;
    }
    Color sample(int part,int index,Vec3 p) const {
        if(part>=Rig::partSkull)return coat==CatCoat::tuxedo?base:head(p,part);
        if(part==Rig::partBody)return body(p);
        if(part==Rig::partTail){
            double u=(index-tailStart)*tailStep;
            if(coat==CatCoat::tuxedo)return u<=.6?base:blend(base,tuxedoWhite,ramp(.71,.96,tailPosition(u,p)));
            if(coat==CatCoat::blackTabby)return base;
            u=tailPosition(u,p);
            if(coat==CatCoat::calico){
                double ring=ramp(.23,.37,u)*(1-ramp(.61,.75,u));
                return blend(rgb(0x302d32),rgb(0xeb8836),ring);
            }
            if(coat==CatCoat::ragdoll)return blend(rgb(0xac8873),rgb(0x50372f),ramp(-.08,.94,u));
            if(coat==CatCoat::siamese)return blend(rgb(0x886355),rgb(0x382324),ramp(-.08,.63,u));
            if(coat==CatCoat::abyssinian)return blend(rgb(0xa64b25),rgb(0x302026),ramp(.4,1.,u));
            return shade(.58+.48*ramp(.15,1.02,u));
        }
        const SolvedLeg* legs[]={&rig.legFL,&rig.legFR,&rig.legBL,&rig.legBR};
        auto& leg=*legs[part-1];
        double height=(p-leg.foot).length();
        if(coat==CatCoat::tuxedo)return blend(tuxedoWhite,base,ramp(5.9,10.3,height));
        if(coat==CatCoat::calico){
            if(part==1||part==4)return base;
            return blend(base,part==2?rgb(0xeb8836):rgb(0x302d32),ramp(12.5,17.5,height));
        }
        if(coat==CatCoat::ragdoll)return blend(base,rgb(0xc8a58d),ramp(5.5,13,height)*(1-ramp(13,23.5,height)));
        if(coat==CatCoat::siamese)return blend(rgb(0x49302e),base,ramp(4,23,height));
        if(coat==CatCoat::abyssinian)return blend(rgb(0x853d22),base,ramp(1.5,12.5,height));
        if(coat==CatCoat::blackTabby)return blend(rgb(0x2a2932),base,ramp(2.5,11.5,height));
        return shade(.42*ramp(3,25,height));
    }
};

struct Hit { double depth=-1e9; int index=-1; };
// Rasterize only the projected bounding boxes. Use the same front intersection
// as RigWorkspace::depthAt, retaining the winning ellipsoid for each texel.
void visibleSurface(const Rig& w,int width,int height,double density,std::vector<Hit>& hits){
    hits.assign(width*height,{});
    auto stamp=[&](int a,int b,double u){
        auto lerp=[&](const auto& v){return v[a]+(v[b]-v[a])*u;};
        double x=lerp(w.cx)-w.gridX0,y=lerp(w.cy)-w.gridY0,z=lerp(w.cz);
        double xx=lerp(w.cxx),xy=lerp(w.cxy),yy=lerp(w.cyy);
        double rx=std::sqrt(xx),ry=std::sqrt(yy),det=std::max(1e-6,xx*yy-xy*xy);
        double i00=yy/det,i01=-xy/det,i11=xx/det;
        double zx=lerp(w.dzx),zy=lerp(w.dzy),variance=lerp(w.zVar);
        int left=std::max(0,int((x-rx)*density)),right=std::min(width,int((x+rx)*density)+1);
        int top=std::max(0,int((y-ry)*density)),bottom=std::min(height,int((y+ry)*density)+1);
        for(int j=top;j<bottom;++j){
            double dy=(j+.5)/density-y;
            for(int i=left;i<right;++i){
                double dx=(i+.5)/density-x;
                double h=1-(dx*dx*i00+2*dx*dy*i01+dy*dy*i11);
                if(h<=0)continue;
                double depth=z+zx*dx+zy*dy+std::sqrt(h*variance);
                auto& hit=hits[j*width+i];
                // A weld bridges uncovered surfaces; it must not repaint the
                // skull or either ear where we already have an exact hit.
                if(w.part[a]!=w.part[b] && hit.index>=0 && w.part[hit.index]>=Rig::partSkull)continue;
                if(depth>hit.depth)hit={depth,u<.5?a:b};
            }
        }
    };
    for(int k=0;k<w.count;++k)stamp(k,k,0);
    // Follow the same spans as the SDF, including each ear's final bridge
    // to the skull. Adjacent part IDs alone miss these two mixed spans.
    for(const auto& span:w.spans){
        if(span.part!=Rig::partTail && span.part<Rig::partEarL)continue;
        for(int k=span.a;k<span.b;++k){
            double distance=std::hypot(w.cx[k+1]-w.cx[k],w.cy[k+1]-w.cy[k]);
            int n=int(std::ceil(distance/.8));
            for(int i=1;i<n;++i)stamp(k,k+1,double(i)/n);
        }
    }
}
}

bool fillPattern(ID2D1RenderTarget* target,const Path& fur,const Rig& w,const SolvedCatRig& rig,
                 Color base,CatCoat coat,double scale){
    double density=std::clamp(scale*1.35,1.25,3.5);
    int width=int(std::ceil(w.gridW*w.gridStep*density)),height=int(std::ceil(w.gridH*w.gridStep*density));
    static thread_local std::vector<Hit> hits;
    static thread_local std::vector<uint32_t> pixels;
    visibleSurface(w,width,height,density,hits);
    pixels.assign(hits.size(),bgra(base));
    Pattern pattern(w,rig,base,coat);
    for(int j=0;j<height;++j){
        double y=w.gridY0+(j+.5)/density;
        for(int i=0;i<width;++i){
            int pos=j*width+i;
            auto [z,k]=hits[pos];
            if(k<0)continue;
            Vec3 p{w.gridX0+(i+.5)/density,z*sinElev-y*cosElev,z*cosElev+y*sinElev};
            pixels[pos]=bgra(pattern.sample(w.part[k],k,p));
        }
    }
    // Extend the nearest sampled color just beyond the smoothed SDF edge.
    // Ignore the empty background rather than dilating the full texture.
    int radius=int(std::ceil(2*density));
    for(int j=radius;j<height-radius;++j){
        int row=int((j+.5)/(density*w.gridStep));
        for(int i=radius;i<width-radius;++i){
            int pos=j*width+i;
            if(hits[pos].index>=0)continue;
            int col=int((i+.5)/(density*w.gridStep));
            if(w.mergedSDF[row*w.gridW+col]>2)continue;
            for(int r=1;r<=radius;++r){
                int other=pos;
                for(int delta:{-r,r,-width*r,width*r}){
                    if(hits[pos+delta].index>=0){other=pos+delta;break;}
                }
                if(other!=pos){pixels[pos]=pixels[other];break;}
            }
        }
    }
    Microsoft::WRL::ComPtr<ID2D1Bitmap> texture;
    Microsoft::WRL::ComPtr<ID2D1BitmapBrush> brush;
    auto props=D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED));
    if(FAILED(target->CreateBitmap(D2D1::SizeU(width,height),pixels.data(),width*4,props,&texture)) ||
       FAILED(target->CreateBitmapBrush(texture.Get(),&brush)))return false;
    using Matrix=D2D1::Matrix3x2F;
    brush->SetTransform(Matrix::Scale(float(1/density),float(1/density))*Matrix::Translation(float(w.gridX0),float(w.gridY0)));
    target->FillGeometry(fur.Get(),brush.Get());
    return true;
}
}
