#include "Canvas.h"
#include "RigWorkspace.h"
#include <algorithm>
#include <memory>
namespace cat {
using namespace CatRigSpec;
using Matrix=D2D1::Matrix3x2F;
static Palette palette(CatCoat coat){
    static const Palette colors[]={
        {rgb(0x050505),rgb(0x414141),rgb(0xeab73c),rgb(0xeab73c),{},{255,255,255},{62,62,62},{},rgb(0xa32a38),rgb(0xf6f6f3)},
        {rgb(0xee8e35),rgb(0xb4520f),rgb(0xfff3d6),rgb(0x4a1f06),rgb(0x1d0d04),{255,255,255},{190,92,20},rgb(0xc55f14),rgb(0x6b1420),rgb(0xf6f6f3)},
        {rgb(0x101116),rgb(0x4d505c),rgb(0xeab73c),rgb(0xeab73c),{},{255,255,255},{72,74,84},{},rgb(0xa32a38),rgb(0xf6f6f3)},
        {rgb(0xf7f5f0),rgb(0xcbc7be),rgb(0x285b8e),rgb(0x3d3a35),rgb(0x162e47),{70,70,74},{205,202,196},{},rgb(0xb84a5a),rgb(0xdcdad4)},
        {rgb(0x888d96),rgb(0x5e636c),rgb(0xfaf6e6),rgb(0x2a2d33),rgb(0x1b1e22),{255,255,255},{92,96,106},rgb(0x4e535e),rgb(0x8f2d3a),rgb(0xf6f6f3)},
        {rgb(0xfffaf3),rgb(0xb39c92),rgb(0x89ddff),rgb(0x291e27),rgb(0x154377),{255,255,255},{80,55,49},{},rgb(0x963748),rgb(0xe2d9d2)},
        {rgb(0xfffaf1),rgb(0xb69b86),rgb(0xffda82),rgb(0x643e28),rgb(0x221f24),{255,255,255},{98,65,50},{},rgb(0x973844),rgb(0xe5dacf)},
        {rgb(0xffefd3),rgb(0xb47232),rgb(0x327056),rgb(0x492813),rgb(0x18291e),{255,251,222},{112,66,32},{},rgb(0x912b36),rgb(0xfff7ea)},
        {rgb(0xf7faff),rgb(0x8995a5),rgb(0x29867d),rgb(0x283042),rgb(0x142931),{255,255,255},{70,81,98},{},rgb(0x9a374b),rgb(0xe0e5eb)},
        {rgb(0xffedd2),rgb(0x62413b),rgb(0x7cdeff),rgb(0x99dcfa),rgb(0x102944),{235,250,255},{69,49,49},{},rgb(0xf1a4a5),rgb(0xe9ddd4)},
        {rgb(0xe68a43),rgb(0x723c2d),rgb(0xd0ef83),rgb(0x371e21),rgb(0x292423),{255,232,180},{86,38,24},{},rgb(0x752940),rgb(0xffead8)},
        {rgb(0x494c59),rgb(0x20202a),rgb(0xbdee76),rgb(0xbfee88),rgb(0x15161a),{205,216,238},{27,27,37},rgb(0x101016),rgb(0xec969e),rgb(0xd8dbe4)}
    };
    static_assert(std::size(colors)==coatCount);
    return colors[std::clamp(int(coat),0,coatCount-1)];
}
static Path contour(Canvas& c,const std::vector<std::vector<double>>& loops){
    c.begin();
    for(auto& l:loops){
        auto n=l.size(); if(n<4)continue;
        auto mid=[&](size_t i){auto j=(i+2)%n;return Point{(l[i]+l[j])*.5,(l[i+1]+l[j+1])*.5};};
        c.move(mid(n-2));
        for(size_t i=0;i<n;i+=2)c.quad({l[i],l[i+1]},mid(i));
        c.close();
    }
    return c.finish();
}
static void platform(Canvas& c,int active){
    c.ellipse({},66,66*sinElev,rgba(.878,.878,.867));
    const double dirs[]={-3,4,3,-2,2,-1,0,1};
    for(int i=0;i<8;i++){
        double a=dirs[i]*pi/4,r=i==active?5.2:2.6;
        c.ellipse({sin(a)*59.4,cos(a)*59.4*sinElev},r,r*sinElev,i==active?rgba(.914,.710,.227):rgba(.741,.741,.729));
    }
}
static void shadow(Canvas& c,RigWorkspace& w,const CatPose& p,bool hi){
    double alpha=std::clamp(p.shadow.alpha,0.,1.)*.16;
    if(alpha<=.002)return;
    auto saved=c.transform();c.transform(Matrix::Scale(1,float(sinElev))*saved);
    int layers=hi?11:8;
    double s=p.shadow.scale;
    constexpr int n=RigWorkspace::numDirs;
    for(int e=0;e<w.count;e++){
        double gx=p.root.x+(w.shX[e]-p.root.x)*s,gz=p.root.z+(w.shZ[e]-p.root.z)*s;
        double xx=w.shXX[e]*s*s,xz=w.shXZ[e]*s*s,zz=w.shZZ[e]*s*s;
        for(int k=0;k<n;k+=4){
            double dx=w.cosDir[k],dy=w.sinDir[k],tx=xx*dx+xz*dy,ty=xz*dx+zz*dy;
            double m=sqrt(std::max(1e-12,tx*dx+ty*dy));int i=e*n+k;
            w.supX[i]=gx+tx/m;w.supY[i]=gz+ty/m;w.supD[i]=gx*dx+gz*dy+m;w.supAux[i]=m*.95;
        }
    }
    auto black=rgb(0,1-pow(1-alpha,1./layers));
    for(int layer=0;layer<layers;layer++){
        double spread=-4.5+9.*layer/(layers-1);
        c.begin();
        for(auto sp:w.spans){
            int stride=sp.part>=7&&sp.b>sp.a?sp.b-sp.a:(sp.part==5&&sp.a!=sp.b?2:1);
            for(int t=sp.a;t<std::max(sp.b,sp.a+1);t+=stride){
                int u=std::min(t+stride,sp.b);
                double e1=spread*(.55+std::max(0.,w.wy[t])/38),e2=spread*(.55+std::max(0.,w.wy[u])/38);
                if(e1 < -w.shMinR[t] && e2 < -w.shMinR[u])continue;
                for(int q=0;q<n;q+=4){
                    int a=t*n+q,b=u*n+q;
                    double d1=std::max(e1,-w.supAux[a]),d2=std::max(e2,-w.supAux[b]);
                    bool first=w.supD[a]+d1>=w.supD[b]+d2;
                    int i=first?a:b;double d=first?d1:d2;
                    Point pt{w.supX[i]+w.cosDir[q]*d,w.supY[i]+w.sinDir[q]*d};
                    if(q)c.line(pt);else c.move(pt);
                }
                c.close();
            }
        }
        c.fill(black);
    }
    c.transform(saved);
}
static double smooth(double a,double b,double x){double f=std::clamp((x-a)/(b-a),0.,1.);return f*f*(3-2*f);}
void drawDepthRim(Canvas& c,RigWorkspace& w,const SolvedCatRig& r,Color color,double scale){
    double width=std::max(.85,1/scale),step=w.gridStep;
    c.begin();
    for(auto sp:w.spans){
        int k=sp.rim;if(!k)continue;
        int mask=(1<<sp.part)|(k==1?0:k==2?(1<<7)|(1<<8):1<<6);
        double lo=k==3?5:k==2?.8:.6,hi=k==3?14:k==2?5:3.6;
        auto tip=CatRigSolver::projectRigYDown(sp.part==7?r.earL.tip:r.earR.tip);
        for(auto& l:w.marchingSquares(w.partSDF[sp.part],0,3,w.partBounds(sp.part))){
            int m=int(l.size()/2);if(m<6)continue;
            std::vector<double> weight(m),tmp(m);Points normal(m);
            for(int q=0;q<m;q++){
                int a=(q-2+m)%m*2,b=(q+2)%m*2;
                double tx=l[b]-l[a],ty=l[b+1]-l[a+1],len=std::max(1e-6,hypot(tx,ty));
                normal[q]={ty/len,-tx/len};double x=l[2*q],y=l[2*q+1],z=0,sum=0;
                for(int i=sp.a;i<=sp.b;i++){
                    double dx=x-w.cx[i],dy=y-w.cy[i],d=sqrt(dx*dx+dy*dy)-w.approxR[i];
                    if(d>12)continue;
                    double wt=d>0?exp(-d/1.5):1;
                    z+=wt*(w.cz[i]+w.dzx[i]*dx+w.dzy[i]*dy);sum+=wt;
                }
                if(sum<1e-9)continue;
                z/=sum;double bg=w.depthAt(x+normal[q].x*.6,y+normal[q].y*.6,mask);
                if(bg<=-1e8||bg>=z+.4)continue;
                int col=std::clamp(int(round((x-w.gridX0)/step)),0,w.gridW-1);
                int row=std::clamp(int(round((y-w.gridY0)/step)),0,w.gridH-1);
                weight[q]=smooth(lo,hi,z-bg)*smooth(.8,2.6,-w.mergedSDF[row*w.gridW+col]);
                if(k==3)weight[q]*=1-smooth(7,15,hypot(x-tip.x,y-tip.y));
            }
            if(*std::max_element(weight.begin(),weight.end())<=0)continue;
            // Close, open and then twice box-filter the cyclic visibility signal.
            int rad=std::max(1,int(round(2.6/step)));
            for(int op:{1,-1,-1,1,0,0}){
                for(int p=0;p<m;p++){
                    double v=op?weight[p]:0;
                    for(int u=-rad;u<=rad;u++){
                        double val=weight[(p+u+(rad/m+1)*m)%m];
                        v=op==1?std::max(v,val):op==-1?std::min(v,val):v+val;
                    }
                    tmp[p]=op?v:v/(2*rad+1);
                }
                weight.swap(tmp);
            }
            int start=0;while(start<m&&weight[start]>.04)++start;
            for(int q=0;q<m;){
                if(weight[(start+q)%m]<=.04){q++;continue;}
                int end=q;double arc=0,peak=0;
                while(end<m&&weight[(start+end)%m]>.04){
                    int i=(start+end++)%m,j=(i+1)%m;
                    arc+=hypot(l[j*2]-l[i*2],l[j*2+1]-l[i*2+1]);peak=std::max(peak,weight[i]);
                }
                if(arc>9&&peak>.45){
                    for(int u=q;u<end;u++){
                        int i=(start+u)%m;Point p{l[2*i],l[2*i+1]};if(u==q)c.move(p);else c.line(p);
                    }
                    for(int u=end-1;u>=q;--u){
                        int i=(start+u)%m;double t=weight[i]*width;
                        c.line({l[2*i]-normal[i].x*t,l[2*i+1]-normal[i].y*t});
                    }
                    c.close();
                }
                q=end;
            }
        }
    }
    c.fill(color);
}
void drawCat(ID2D1RenderTarget* target,D2D1_RECT_F rect,const CatPose& raw,double yaw,double ppu,const RenderOptions& opt){
    if(ppu<=0)return;
    Canvas c(target);auto pose=raw;pose.root.yaw+=yaw;
    auto pal=palette(opt.coat);double s=CatProjection::rigScale(ppu);
    double x=(rect.left+rect.right)*.5,y=(rect.top+rect.bottom)*.5+ppu*CatProjection::renderAnchorYFactor;
    auto base=c.transform();double eff=s*std::max(1.,hypot(base._11,base._12));
    bool hi=eff>3;int step=hi?1:2;
    c.transform(Matrix::Scale(float(s),float(s))*Matrix::Translation(float(x),float(y))*base);
    Bounds bounds{(rect.left-x)/s,(rect.top-y)/s,(rect.right-x)/s,(rect.bottom-y)/s};
    if(opt.showPlatform)platform(c,opt.platformActiveDirection);
    auto rig=CatRigSolver::solve(pose,opt.coat);
    static thread_local auto scratch=std::make_unique<RigWorkspace>();auto& w=*scratch;
    w.buildEllipsoids(rig,pose,false);
    if(opt.showShadow)shadow(c,w,pose,hi);
    drawFX(c,rig,pose,false,bounds);
    if(hi)w.buildEllipsoids(rig,pose,true);
    w.projectSupports(step);w.evaluateSDF(eff,step,rig,pose);
    if(opt.stickerOutlineScale>.01)c.fill(contour(c,w.marchingSquares(w.mergedSDF,float(outline*opt.stickerOutlineScale),6)),pal.sticker);
    auto fur=contour(c,w.marchingSquares(w.mergedSDF,0,1));
    const bool patterned=opt.coat==CatCoat::tuxedo || opt.coat>=CatCoat::ragdoll;
    if(!patterned || !fillPattern(target,fur,w,rig,pal.fur,opt.coat,eff))c.fill(fur,pal.fur);
    if(pal.stripe){
        c.clip(fur);drawMarkings(c,w,rig,pose,pal,opt.coat,hi);c.unclip();
    }
    drawFace(c,w,rig,pose,pal,eff,hi);
    drawDepthRim(c,w,rig,pal.rim,eff);
    drawFX(c,rig,pose,true,bounds);
    if(opt.showBones)drawBones(c,rig,s);
}
}
