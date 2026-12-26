#include "Canvas.h"
#include <algorithm>
namespace cat {
using namespace CatRigSpec;
using CatRigSolver::projectRigYDown;
using std::clamp;
static double smooth(double a,double b,double x){double f=clamp((x-a)/(b-a),0.,1.);return f*f*(3-2*f);}
static double noise(double x){double r=sin(x*127.1+3.7)*43758.5453;return (r-floor(r))*2-1;}
static constexpr unsigned amber=0xeab73c,sticker=0xf6f6f3;
static void tapered(Canvas& c,const Points& pts,Color color,auto width){
    int n=int(pts.size());Points shape(2*n);
    for(int i=0;i<n;i++){
        auto a=pts[std::max(0,i-1)],b=pts[std::min(n-1,i+1)],p=pts[i];
        double dx=b.x-a.x,dy=b.y-a.y,h=width(double(i)/(n-1))*.5/std::max(1e-6,hypot(dx,dy));
        shape[i]={p.x-dy*h,p.y+dx*h};shape[2*n-1-i]={p.x+dy*h,p.y-dx*h};
    }
    c.polygon(shape,color);
    for(int i:{0,1}){double r=width(i)*.5;c.ellipse(pts[i*(n-1)],r,r,color);}
}
static void bubble(Canvas& c,const SolvedCatRig& r,const CatFXState& f,const Bounds& view){
    struct Glyph{double w,rot,off;std::vector<Points> strokes;};
    static const Glyph letters[]={
        {10.6,-7,.7,{{{.2,10.3},{.9,.1},{4.7,6.6},{8.5,-.3},{9.5,10}}}},
        {6.6,4,-.8,{{{6.3,.2},{.5,0},{0,9.8},{6.6,10.1}},{{-.3,5.1},{5.3,4.6}}}},
        {9.4,-3,.5,{{{5.4,-.2},{1.5,.9},{-.1,5.2},{1.8,9.4},{5.2,10.1},{8.8,8},{9.3,4},{7.3,.6},{4,.1}}}},
        {12,6,-.3,{{{0,-.2},{2.8,10.1},{6,2.6},{8.9,9.8},{12.1,-.6}}}},
        {1.2,9,-.9,{{{.9,-.9},{.4,6.3}},{{.1,9.7},{.4,10}}}}
    };
    double loud=clamp(f.loud,0.,1.),meow=clamp(f.meow,0.,1.),boil=f.boil*31,s=(.72+.28*loud)*(.35+.65*meow);
    int n=loud>.5?5:4;double width=-3.1;for(int i=0;i<n;i++)width+=letters[i].w+3.1;
    double rx=(width*.5+10.5)*s,ry=13.6*s,bias=clamp(r.headAxisZ.x/headScale*1.5,-1.,1.);
    auto head=projectRigYDown(r.head);
    double bx=clamp(head.x+bias*24,view[0]+rx+5,std::max(view[0]+rx+5,view[2]-rx-5));
    double by=clamp(head.y-53.5-4*loud,view[1]+ry+4.5,std::max(view[1]+ry+4.5,view[3]));
    double alpha=smooth(.05,.4,meow);auto ink=rgb(0x050505,alpha),white=rgb(0xffffff,alpha);
    auto oval=[&](double x,double y,double a,double b,double seed,double amp,double overlap,double pen){
        int segments=a>9*s?64:24;double power=a>9*s?.86:1;
        auto wobble=[&](double t,double grow){
            double w=grow*(1+amp*(sin(2*t+seed)*.5+sin(3*t+seed*1.7)*.35+sin(5*t+seed*2.3)*.18));
            return Point{x+copysign(pow(fabs(cos(t)),power),cos(t))*a*w,y+copysign(pow(fabs(sin(t)),power),sin(t))*b*w};
        };
        Points fill,line;
        for(int i=0;i<=segments;i++){
            double u=double(i)/segments;
            if(i<segments)fill.push_back(wobble(-2.2+u*tau,1));
            line.push_back(wobble(-2.2+u*(tau+overlap),1+amp*1.5*(smooth(.8,1,u)-smooth(.86,1,1-u)*.5)));
        }
        c.polygon(fill,white);if(a<9*s)c.polyline(fill,white,pen+3*s,true);
        tapered(c,line,ink,[&](double u){return pen*(.8+.3*sin(u*9+seed)*sin(u*4+1))*(.45+.55*smooth(0,.09,std::min(u,1-u)));});
    };
    double qx=head.x+bias*5,mx=bx+clamp((qx-bx)*.55,-rx*.62,rx*.62),ratio=(mx-bx)/rx;
    double py=ry*sqrt(std::max(0.,1-ratio*ratio))+1.2*s,jx=clamp(qx-mx,-8.,8.)*s;
    oval(mx+jx*.35,by+py+4.6*s,3.9*s,3*s,1.3+boil,.1,.4,1.7*s);
    oval(mx+jx,by+py+11.2*s,2.2*s,1.8*s,4.1+boil,.1,.4,1.4*s);
    oval(bx,by,rx,ry,.6+boil*.4,.045,.3,3*s);
    double cursor=bx-width*.5*s;
    for(int i=0;i<n;i++){
        auto& g=letters[i];double rot=(g.rot+1.6*noise(i+boil))*deg;int j=0;
        for(auto& stroke:g.strokes){
            Points pts;
            for(auto p:stroke){
                double seed=i*40+j*9+double(pts.size())+boil;
                double x=(p.x-g.w*.5+noise(seed)*.32)*s,y=(p.y-5+noise(seed+.5)*.32)*s;
                pts.push_back({cursor+g.w*.5*s+x*cos(rot)-y*sin(rot),by+g.off*s+x*sin(rot)+y*cos(rot)});
            }
            c.begin();c.move(pts.front());
            for(size_t k=1;k<pts.size();k++){
                auto a=pts[k-1],b=pts[k];
                if(i==2){if(k+1<pts.size())c.quad(b,{(b.x+pts[k+1].x)*.5,(b.y+pts[k+1].y)*.5});else c.line(b);}
                else{double bend=.045*noise(i*7+j*3+k);c.quad({(a.x+b.x)*.5-(b.y-a.y)*bend,(a.y+b.y)*.5+(b.x-a.x)*bend},b);}
            }
            c.stroke(ink,(2.45+.35*noise(i*3+j))*s);j++;
        }
        cursor+=(g.w+3.1)*s;
    }
}
void drawFX(Canvas& c,const SolvedCatRig& r,const CatPose& p,bool front,const Bounds& view){
    auto f=p.fx;double phase=f.phase-floor(f.phase);auto head=projectRigYDown(r.head);
    if(f.stars>.01){
        double orbit=24*(.7+.3*f.stars),alpha=clamp(f.stars*1.5,0.,1.);std::array<Vec3,5> stars;
        for(int i=0;i<5;i++){double a=(i/5.+phase)*tau;stars[i]=r.head+Vec3{cos(a)*orbit,40+1.5*sin(a*2),sin(a)*orbit};}
        std::sort(stars.begin(),stars.end(),[](auto a,auto b){return a.z<b.z;});
        for(auto st:stars){
            if((st.z>=r.head.z)!=front)continue;
            auto pt=projectRigYDown(st);double rad=4.1*(.85+.15*(st.z-r.head.z)/orbit)*(.4+.6*f.stars);Points pts;
            for(int d=0;d<10;d++){double a=-pi*.5+d*pi/5,h=d%2?rad*.52:rad;pts.push_back({pt.x+cos(a)*h,pt.y+sin(a)*h});}
            c.polyline(pts,rgb(sticker,alpha),2.6,true);c.polygon(pts,rgb(amber,alpha));
        }
    }
    using Matrix=D2D1::Matrix3x2F;auto base=c.transform();
    for(int b=0;front&&b<3;b++){
        double u=fmod(phase+b/3.,1.),a=smooth(0,.18,u)*(1-smooth(.72,1,u))*f.zzz;
        if(a>=.02){
            double s=2.4+3*u,rot=-.14+.1*sin(u*6);
            c.transform(Matrix::Rotation(float(rot/deg))*Matrix::Translation(float(head.x+17+u*17+sin(u*7)*2.2),float(head.y-20-u*30))*base);
            Points z={{-s*.8,-s},{s*.8,-s},{-s*.8,s},{s*.8,s}};
            c.polyline(z,rgb(sticker,a),4.1+.7*u);c.polyline(z,rgba(.227,.227,.227,a),1.5+.7*u);c.transform(base);
        }
    }
    for(int b=0;front&&b<3;b++){
        double u=fmod(phase+b/3.,1.),a=smooth(0,.15,u)*(1-smooth(.7,1,u))*f.hearts;if(a<.02)continue;
        double s=2.6+2.2*smooth(0,.5,u),x=head.x+(b==1?-1:1)*(22+9*u+2.5*sin(u*9+b));
        c.transform(Matrix::Scale(float(s),float(s))*Matrix::Rotation(float(.16*sin(u*8+b)/deg))*Matrix::Translation(float(x),float(head.y-14-u*32))*base);
        c.begin();c.move({0,1});c.cubic({-1.5,-.05},{-1.15,-1.15},{-.5,-1.05});c.cubic({-.2,-1},{0,-.75},{0,-.5});
        c.cubic({0,-.75},{.2,-1},{.5,-1.05});c.cubic({1.15,-1.15},{1.5,-.05},{0,1});c.close();auto heart=c.finish();
        c.stroke(heart,rgb(sticker,a),2.6/s);c.fill(heart,rgb(amber,a));c.transform(base);
    }
    if(front&&f.meow>.01)bubble(c,r,f,view);
    if(!front&&f.purr>.01){
        auto body=projectRigYDown(r.chest.lerped(r.head,.15));
        for(int side:{-1,1})for(int i=0;i<3;i++){
            double u=fmod(phase*2+i/3.,1.),rad=29+u*11,alpha=smooth(0,.25,u)*(1-smooth(.55,1,u))*f.purr;
            if(alpha<.02)continue;
            double x=side>0?std::max({r.pelvis.x+17,r.chest.x+18,head.x+24})-24:std::min({r.pelvis.x-17,r.chest.x-18,head.x-24})+24;
            Points arc;for(int k=0;k<=16;k++){double a=(side>0?0:pi)-.3+.6*k/16;arc.push_back({x+cos(a)*rad,body.y+sin(a)*rad});}
            c.polyline(arc,rgb(0x8d8d8d,alpha),1.5);
        }
    }
    auto forward=r.frame.dir({0,0,1});if((forward.z>.1)!=front)return;
    bool both=f.impactL>.01&&f.impactR>.01;
    auto strike=[&](double power,Vec3 foot){
        if(power<.01)return;
        double inner=(both?17:11)+(1-power)*7,len=(3+5*power)*(both?1.15:1),alpha=clamp(power*1.8,0.,1.);
        c.begin();
        for(int i=-2;i<=2;i++){
            double a=atan2(forward.x,forward.z)+i*.62;
            auto pt=[&](double d){return Point{foot.x+sin(a)*d,(foot.z+cos(a)*d)*sinElev-p.root.y*cosElev};};
            c.move(pt(inner));c.line(pt(inner+len*(i%2?.6:1)));
        }
        auto rays=c.finish();c.stroke(rays,rgb(sticker,alpha),4.4);c.stroke(rays,rgba(.169,.169,.169,alpha),2);
    };
    if(both)strike(std::max(f.impactL,f.impactR),r.legFL.foot.lerped(r.legFR.foot,.5));
    else{strike(f.impactL,r.legFL.foot);strike(f.impactR,r.legFR.foot);}
}
void drawBones(Canvas& c,const SolvedCatRig& r,double scale){
    double inv=1/std::max(.25,scale),rad=std::max(1.15,1.5*inv);
    auto chain=[&](const std::vector<Vec3>& points,unsigned color){
        Points pts;for(auto v:points){auto p=projectRigYDown(v);pts.push_back({p.x,p.y});}
        c.polyline(pts,rgb(color),std::max(1.1,1.4*inv));
        for(auto p:pts){c.ellipse(p,rad,rad,rgb(0xffffff));c.ring(p,rad,rad,rgb(color),std::max(.5,.7*inv));}
    };
    for(auto& l:{r.legFL,r.legBL,r.legFR,r.legBR})chain({l.isFront?r.chest:r.pelvis,l.hip,l.knee,l.paw,l.toe},l.side>0?0x33b5e5:0xff5d73);
    std::vector<Vec3> tail{r.pelvis};tail.insert(tail.end(),r.tail.begin(),r.tail.end());chain(tail,0xb07cff);
    for(auto ear:{r.earL,r.earR})chain({r.head,ear.base,ear.tip},0x5fd38d);
    chain({r.pelvis,r.spine,r.chest,r.neck,r.head},amber);
}
}
