#include "Canvas.h"
#include "RigWorkspace.h"
#include <algorithm>
namespace cat {
using namespace CatRigSpec;
using CatRigSolver::projectRigYDown;
using std::clamp;
static double smooth(double a,double b,double x){double f=clamp((x-a)/(b-a),0.,1.);return f*f*(3-2*f);}
static double mix(double a,double b,double t){return a+(b-a)*t;}
static double facing(Vec3 n){return n.y*sinElev+n.z*cosElev;}
static Point project(Vec3 p){auto q=projectRigYDown(p);return {q.x,q.y};}
struct Sample{Vec3 p,n,t;};
struct Eval{double k;Sample s;Projected q;int hidden;};
struct BandSection{Vec3 p,t;double hw;};
using BandRuns=std::vector<std::vector<BandSection>>;
// Keep occlusion cuts distinct from back-facing ends: only the former fade to zero.
static void band(BandRuns& runs,const RigWorkspace& w,auto sample,double hw,int steps,double bias,bool taper=true){
    auto eval=[&](double k){auto s=sample(k);auto q=projectRigYDown(s.p);
        return Eval{k,s,q,facing(s.n)<-.12?1:w.depthAt(q.x,q.y,0)>q.depth+bias?2:0};};
    auto bisect=[&](Eval a,Eval b){
        for(int i=0;i<4;i++){auto mid=eval((a.k+b.k)*.5);(mid.hidden?b:a)=mid;}
        return std::pair{a,b.hidden==2};
    };
    std::vector<Eval> run;bool cut=false;
    auto flush=[&](bool endCut){
        if(run.size()<2){run.clear();return;}
        std::vector<double> d(run.size());
        for(size_t i=1;i<run.size();i++)d[i]=d[i-1]+hypot(run[i].q.x-run[i-1].q.x,run[i].q.y-run[i-1].q.y);
        double fade=hw*4,vis=smooth(hw*1.4,fade,d.back());
        if(vis>.05){
            auto& sections=runs.emplace_back();
            sections.reserve(run.size());
            for(size_t i=0;i<run.size();i++){
                auto& p=run[i];double h=hw*vis*(taper?pow(std::max(0.,1-p.k*p.k),.6):1);
                if(taper&&cut)h*=sqrt(std::min(1.,d[i]/fade));
                if(taper&&endCut)h*=sqrt(std::min(1.,(d.back()-d[i])/fade));
                sections.push_back({p.s.p,p.s.t,h});
            }
        }
        run.clear();
    };
    Eval prev{};
    for(int i=0;i<=steps;i++){
        auto cur=eval(2.*i/steps-1);
        if(cur.hidden){
            if(i&&!prev.hidden){auto [edge,end]=bisect(prev,cur);if(edge.k!=prev.k)run.push_back(edge);flush(end);}
        }else{
            if(i&&prev.hidden){auto [edge,start]=bisect(cur,prev);cut=start;if(edge.k!=cur.k)run.push_back(edge);}
            run.push_back(cur);
        }
        prev=cur;
    }
    flush(false);
}
struct Feather { double core,edge; };
static void feather(Color color,Feather f,auto draw){
    // Nested fills share the same visible runs. Composite to target opacities
    // rather than stacking full-strength colors or blurring across a depth cut.
    constexpr double coverage[]={.10,.28,.52,.77,.94,1};
    double prev=0;
    for(size_t i=0;i<std::size(coverage);++i){
        double target=color.a*coverage[i];auto ink=color;
        ink.a=float((target-prev)/(1-prev));
        draw(mix(f.edge,f.core,double(i)/(std::size(coverage)-1)),ink);
        prev=target;
    }
}
static void paintBands(Canvas& c,BandRuns& runs,Color color,Feather f){
    if(runs.empty())return;
    feather(color,f,[&](double width,Color ink){
        c.begin();
        for(auto& run:runs){
            auto trace=[&](int i,int end,int step,double sign){
                auto point=[&](int j){auto& s=run[j];return project(s.p+s.t*(s.hw*width*sign));};
                auto a=point(i);
                if(sign>0)c.move(a);else c.line(a);
                for(i+=step;i!=end;i+=step){
                    auto b=point(i);c.quad(a,{(a.x+b.x)*.5,(a.y+b.y)*.5});a=b;
                }
                c.line(a);
            };
            trace(0,int(run.size()),1,1);trace(int(run.size())-1,-1,-1,-1);c.close();
        }
        c.fill(ink);
    });
    runs.clear();
}
void drawMarkings(Canvas& c,RigWorkspace& w,const SolvedCatRig& r,const CatPose& p,const Palette& pal,CatCoat coat,bool hi){
    auto color=*pal.stripe;
    // Gray blends more broadly; charcoal stripes retain a slightly wider core.
    Feather profile=coat==CatCoat::orange?Feather{.54,1.15}:
        coat==CatCoat::gray?Feather{.47,1.18}:Feather{.60,1.12};
    BandRuns runs;
    auto ring=[](Vec3 ctr,Vec3 t,Vec3 up,double rad,double arc){
        auto v=(up-t*up.dot(t)).normalized({0,1,0}),o=t.cross(v);
        return [=](double k){auto n=v*cos(k*arc)+o*sin(k*arc);return Sample{ctr+n*rad,n,t};};
    };
    auto tangent=[](Vec3 a,Vec3 b,Vec3 c,double u){return (Vec3::bezier(a,b,c,std::min(1.,u+.05))-Vec3::bezier(a,b,c,std::max(0.,u-.05))).normalized();};
    auto radius=[](double a,double b,double c,double t){return (1-t)*(1-t)*a+2*t*(1-t)*b+t*t*c;};
    double up=r.up,scale=clamp(pow(28/std::max(r.spineLen,8.),.25),.93,1.13);
    const double bands[][3]={{-.02,1.5,1.9},{.24,1.95,2.1},{.49,1.5,2.1},{.74,1.95,2.1},{.98,1.45,1.9}};
    for(auto& [u,arc,hw]:bands){
        auto center=Vec3::bezier(r.pelvis,r.mid,r.chest,u),t=tangent(r.pelvis,r.mid,r.chest,clamp(u,0.,1.));
        double rad=radius(mix(14.8,19,up)*scale,mix(14.4,19,up)*scale,mix(14.6,16.4,up)*scale,u);
        band(runs,w,ring(center,t,r.back,rad,arc),hw,hi?28:16,4);
    }
    for(auto& l:{r.legFL,r.legFR,r.legBL,r.legBR}){
        auto a=l.hip.lerped(l.isFront?r.chest:r.pelvis,.22),b=l.knee*1.7-(l.hip+l.paw)*.35;
        for(double u:{.56,.86}){
            double rad=radius(l.isFront?7.4:mix(8.6,12,up),l.isFront?6.4:mix(7.2,9.5,up),5.1,u);
            band(runs,w,ring(Vec3::bezier(a,b,l.paw,u),tangent(a,b,l.paw,u),r.frame.dir({l.side,0,.35}),rad,1.35),1.35,10,2.5);
        }
    }
    for(double u:{2.5,4.7,6.9,9.1}){
        int i=int(u);auto a=r.tail[i],b=r.tail[i+1];
        band(runs,w,ring(a.lerped(b,u-i),(b-a).normalized({0,1,0}),{0,sinElev,cosElev},SolvedCatRig::tailRadius(u),1.75),1.25,10,2,false);
    }
    paintBands(c,runs,color,profile);
    auto tip=projectRigYDown(r.tail.back());
    if(w.depthAt(tip.x,tip.y,1<<RigWorkspace::partTail)<tip.depth+1){
        auto cap=[&](double u,double width,Color ink){
            int i=std::min(tailN-1,int(u));double rad=(SolvedCatRig::tailRadius(u)+.9)*width;
            c.ellipse(project(r.tail[i].lerped(r.tail[i+1],u-i)),rad,rad,ink);
        };
        feather(color,{mix(profile.core,1,.5),1},[&](double width,Color ink){cap(10.9,width,ink);});
        cap(11.4,1,color);cap(12,1,color);
    }
    auto headBand=[&](double a0,double e0,double a1,double e1,double hw,int steps){
        auto point=[&](double u){double a=mix(a0,a1,u),e=mix(e0,e1,u);
            Vec3 v{sin(a),cos(a)*sin(e),cos(a)*cos(e)};
            auto n=(r.headAxisX.normalized()*(v.x/skull.x)+r.headAxisY.normalized()*(v.y/skull.y)+r.headAxisZ.normalized()*(v.z/skull.z)).normalized();
            return std::pair{r.headPoint(skull.x*v.x,skull.y*v.y,skull.z*v.z),n};};
        band(runs,w,[&](double k){double u=(k+1)*.5;auto [pos,n]=point(u);return Sample{pos,n,(point(u+.03).first-pos).cross(n).normalized()};},hw,steps,1.2);
    };
    for(double s:{1.,-1.}){
        headBand(s*.98,.02,s*1.5,-.25,1.25,8);headBand(s*.94,-.42,s*1.42,-.95,1.2,8);headBand(s*.36,1.85,s*.42,2.75,1.5,10);
    }
    headBand(0,1.75,0,2.95,1.7,12);paintBands(c,runs,color,profile);
    color.a=float(1-clamp(p.spinner.alpha,0.,1.));
    if(color.a>.01){headBand(0,.62,0,1.6,1.7,12);for(double s:{1.,-1.})headBand(s*.27,.68,s*.3,1.5,1.5,12);paintBands(c,runs,color,profile);}
}
struct Decal{Point p;double f;bool ok;};
static auto skullDecal(const RigWorkspace& w,const SolvedCatRig& r,double az,double el,double bias=.3){
    auto surface=[](Vec3 p){return p*(1/Vec3{p.x/skull.x,p.y/skull.y,p.z/skull.z}.length());};
    auto normal=[](Vec3 p){return Vec3{p.x/(skull.x*skull.x),p.y/(skull.y*skull.y),p.z/(skull.z*skull.z)};};
    auto origin=surface({sin(az)*cos(el),sin(el),cos(az)*cos(el)}),n=normal(origin).normalized();
    auto u=Vec3{n.z,0,-n.x}.normalized({1,0,0}),v=n.cross(u);
    return [=,&w,&r](double b,double d){
        auto t=surface(origin+u*b+v*d),m=normal(t);
        auto q=projectRigYDown(r.headPoint(t.x,t.y,t.z));
        double f=facing(r.headAxisX*m.x+r.headAxisY*m.y+r.headAxisZ*m.z)/std::max(1e-9,m.length())/headScale;
        return Decal{{q.x,q.y},f,f>.06&&w.depthAt(q.x,q.y,1<<RigWorkspace::partSkull)<q.depth+bias};
    };
}
static void strokeDecal(Canvas& c,const std::vector<Decal>& pts,bool closed,Color color,double width,double minWidth){
    double sum=0;size_t count=0,start=0;
    for(auto& p:pts)if(p.ok){sum+=p.f;count++;}
    if(count<2)return;
    if(closed)while(start<pts.size()&&pts[start].ok)++start;
    c.begin();bool drawing=false;
    for(size_t i=0;i<pts.size();i++){
        auto& p=pts[(start+i)%pts.size()];
        if(p.ok){if(drawing)c.line(p.p);else c.move(p.p);}
        drawing=p.ok;
    }
    if(closed&&count==pts.size())c.close();
    c.stroke(color,std::max(minWidth,width*(.45+.55*clamp(sum/count*1.15,0.,1.))));
}
void drawFace(Canvas& c,const RigWorkspace& w,const SolvedCatRig& r,const CatPose& p,const Palette& pal,double scale,bool hi){
    auto e=p.eyes;double open=clamp(e.open,0.,1.25),happy=clamp(e.happy,0.,1.),dizzy=clamp(e.dizzy,0.,1.);
    for(double s:{1.,-1.}){
        auto decal=skullDecal(w,r,s*eyeAz+clamp(e.lookX,-1.,1.)*.09,eyeEl+clamp(e.lookY,-1.,1.)*.09);
        double vis=smooth(.08,.26,decal(0,0).f);if(vis<=0)continue;
        std::vector<Decal> pts;
        if(dizzy>.5){
            auto ink=pal.lid;ink.a=float(vis);
            int n=hi?44:30;
            for(int i=0;i<=n;i++){
                double u=double(i)/n,a=u*tau*2.15+e.phase*s,rad=(eyeR+.5)*(.06+.94*u);
                pts.push_back(decal(cos(a)*rad*s,sin(a)*rad));
            }
            strokeDecal(c,pts,false,ink,eyeW*.92,.95/scale);continue;
        }
        double radius=eyeR*mix(1,.75,dizzy*2),o=std::min(open,1.);
        double top=o>.12?mix(.3,1,(o-.12)/.88):mix(-.5,.3,o/.12),bottom=mix(-.5,-1,std::min(1.,o/.3));
        double tilt=.16*smooth(0,.3,o)*(1-smooth(.45,.95,o))*(1-happy)*s;
        if(open>1){top=open;bottom=-open;}
        top=mix(top,.62,happy);bottom=mix(bottom,.62,happy);
        double off=mix(mix(1.2,0,o),-2,happy),xs=mix(1,1.04,std::max(happy,1-o));
        int n=hi?40:26;Points pupil;
        for(int i=0;i<n;i++){
            double a=i*tau/n,v=sin(a),x=cos(a);
            auto pt=decal(x*radius*xs,off+radius*((v>0?top*v:-bottom*v)-(v>0?tilt*x*v:0)));
            pts.push_back(pt);if(pt.ok)pupil.push_back(pt.p);
        }
        if(pal.pupil&&top>bottom&&pupil.size()>5){auto col=*pal.pupil;col.a=float(vis);c.polygon(pupil,col);}
        // Keep the colored rim until the gap narrows to two stroke widths.
        double width=eyeW*mix(1,1.12,happy);
        double t=smooth(0,2*width,radius*(top-bottom));
        auto ink=rgba(mix(pal.lid.r,pal.eye.r,t),mix(pal.lid.g,pal.eye.g,t),mix(pal.lid.b,pal.eye.b,t),vis);
        strokeDecal(c,pts,true,ink,width,.95/scale);
    }
    double m=clamp(p.mouth.open,0.,1.15);
    if(m>.03){
        auto decal=skullDecal(w,r,0,-.3,.6);double vis=smooth(.06,.24,decal(0,0).f);
        if(vis>0){
            auto fill=[&](const Points& coords,Color color){Points pts;for(auto pt:coords){auto d=decal(pt.x,pt.y);if(d.ok)pts.push_back(d.p);}color.a=float(vis);c.polygon(pts,color);};
            double b=mix(2.8,8,sqrt(std::min(1.,m))),depth=12.5*m,y=3.2-1.6*m;
            int n=hi?36:22;Points cavity,tongue;
            for(int i=0;i<n;i++){
                double a=i*tau/n,s=sin(a),x=cos(a)*b;
                cavity.push_back({x*(s<0?1-.1*s*s:1),y+s*(s>0?2.2*m:depth)});
                tongue.push_back({x*.62,y-depth*.72+s*depth*(s>0?.26:.2)});
            }
            fill(cavity,pal.mouth);fill(tongue,rgba(.949,.529,.549));
            if(m>.35)for(double s:{1.,-1.})fill({{s*b*.74,3.2-.5*m},{s*b*.34,3.2+.3*m},{s*b*.52,3.2-4.2*m}},rgb(0xffffff));
        }
    }
    double spin=clamp(p.spinner.alpha,0.,1.)*smooth(-.5,-.15,facing(r.headAxisZ));
    if(spin<=.01)return;
    auto decal=skullDecal(w,r,0,spinEl,5);
    for(int i=0;i<8;i++){
        double a=i*tau/8,k=p.spinner.phase-i/8.;
        auto spoke=[&](double x,double y){return decal(-sin(a)*x-cos(a)*y,cos(a)*x-sin(a)*y);};
        auto center=spoke(spinR,0);double v=center.ok?smooth(.16,.42,center.f):0;if(v<.02)continue;
        auto col=pal.spinLight.lerped(pal.spinDark,smooth(.12,.98,k-floor(k)))*(1./255);
        Points pts;
        for(int q=0;q<14;q++){
            double dir=q<7?1:-1,t=(q%7)/6.*pi-pi*.5+(dir<0?pi:0);
            pts.push_back(spoke(spinR+dir*(spokeL-spokeW)*.5+cos(t)*spokeW*.5,sin(t)*spokeW*.5).p);
        }
        c.polygon(pts,rgba(col.x,col.y,col.z,spin*v));
    }
}
}
