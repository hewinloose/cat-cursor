#include "../App/DesktopInput.h"
#include "../App/PreviewTimeline.h"
#include "../Core/CatStateMachine.h"
#include "../Graphics/RigWorkspace.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <memory>
using namespace cat;
using C=CatClip;
constexpr double dt=1./60;
static bool near(double a,double b){return std::abs(a-b)<1e-6;}
static bool has(const CatFrameSnapshot& snap,CatSoundCue::Kind cue){
    return std::any_of(snap.soundCues.begin(),snap.soundCues.end(),[cue](auto c){return c.kind==cue;});
}
static void checkPreviewTimeline(){
    PreviewTimeline preview;
    preview.advance(C::idle,dt);
    assert(preview.frame(C::idle)==0);
    assert(near(preview.progress(C::idle),1./240));

    PreviewTimeline paw;
    paw.advance(C::leftPaw,.42);
    assert(paw.frame(C::leftPaw)==15&&near(paw.progress(C::leftPaw),1));
    paw.advance(C::leftPaw,.59);
    assert(near(paw.progress(C::leftPaw),1));
    paw.advance(C::leftPaw,.031);
    assert(near(paw.progress(C::leftPaw),.05)&&paw.frame(C::leftPaw)==1);

    assert(near(PreviewTimeline::frameProgress(C::walk,15),15./16));
    assert(near(PreviewTimeline::frameProgress(C::leftPaw,15),1));
    for(int i=0;i<=int(C::roll);++i){
        const C clip=C(i);
        for(int f=0;f<frameCount(clip);++f){
            preview.seek(clip,f);
            assert(preview.frame(clip)==f);
            assert(near(preview.progress(clip),PreviewTimeline::frameProgress(clip,f)));
        }
    }
    preview.seek(C::idle,31);
    preview.advance(C::idle,.125);
    assert(preview.frame(C::idle)==0&&near(preview.progress(C::idle),0));
}
static void checkYarnPaws(){
    for(double scale:{27.6,46.,73.6})for(int hz:{30,60,120}){
        CatStateMachine cat({}, {}, scale);
        cat.setYarnTarget(Point{300,150});
        const double step=1./hz;
        auto f=cat.tick(step);
        for(int i=0;i<2*hz&&f.clip!=C::sit;i++)f=cat.tick(step);
        assert(f.clip==C::sit);
        for(int i=0;i<hz/3;i++)cat.tick(step); // Let the sit transition finish.
        int taps=0,lastTap=0,side=0;
        bool extended=false;
        double beforeTap=0,rollAtHalfSecond=0,rollAtOneSecond=0;
        for(int i=0;i<7*hz;i++){
            f=cat.tick(step);
            assert(f.clip==C::sit&&near(f.pose.pelvis.y,14));
            const bool left=f.pose.legFL.z>27,right=f.pose.legFR.z>27;
            assert(!(left&&right));
            if((left||right)&&!extended){
                const int paw=left?1:-1;
                const double gap=(i-lastTap)*step;
                if(taps%2)assert(paw==side&&gap>.20&&gap<.40);
                else if(taps)assert(paw==-side&&gap>1.8&&gap<2.6);
                beforeTap=f.yarnOffsetX;
                side=paw;
                lastTap=i;
                ++taps;
            }
            if(extended&&!left&&!right)assert(side*(beforeTap-f.yarnOffsetX)>.003*scale);
            extended=left||right;
            if(extended){
                auto rig=CatRigSolver::solve(f.pose);
                auto paw=CatProjection::screenOffsetFromCenter(left?rig.legFL.foot:rig.legFR.foot,f.yaw,scale);
                assert(std::hypot(paw.x-f.yarnOffsetX,f.position.y+paw.y-150)<.31*scale);
            }
            if(taps&&taps%2==0){
                const int elapsed=i-lastTap;
                if(elapsed>=hz/3&&elapsed<=hz*3/2)
                    assert(f.pose.legFL.z<22&&f.pose.legFR.z<22);
                // Compare equal half-second intervals after both paws have withdrawn.
                const double roll=-side*f.yarnOffsetX;
                if(elapsed==hz/2)rollAtHalfSecond=roll;
                if(elapsed==hz)rollAtOneSecond=roll;
                if(elapsed==hz*3/2){
                    const double early=rollAtOneSecond-rollAtHalfSecond;
                    const double late=roll-rollAtOneSecond;
                    assert(early>late&&late>.005*scale);
                }
            }
        }
        assert(taps==6);
        cat.setYarnTarget(Point{300,150},true);
        assert(cat.tick(step).yarnOffsetX==0);
    }
}
static void checkYarnChase(){
    CatStateMachine cat({0,0},{},46);
    cat.triggerManualClip(C::sleep);
    const Point ball{900,-500};
    cat.setYarnTarget(ball);
    auto f=cat.tick(dt);
    assert(f.clip==C::run&&f.position.x>0&&f.position.x<100);
    for(int i=0;i<180;i++)f=cat.tick(dt);
    assert(f.clip==C::sit&&near(f.position.x,900)&&f.position.y>-500&&f.position.y<-450);
    auto seated=f.position;
    for(int i=0;i<600;i++){
        cat.updatePointerTarget({i%2?0.:600.,120});
        f=cat.tick(dt);
        assert(f.clip==C::sit&&f.position==seated&&f.soundCues.empty());
    }
    cat.setYarnTarget(Point{-250,200});
    f=cat.tick(dt);
    assert(f.clip==C::run&&f.position.x<900&&f.position.x>800);
    for(int i=0;i<180;i++)f=cat.tick(dt);
    assert(f.clip==C::sit&&near(f.position.x,-250));
    cat.updatePointerTarget({600,120});
    cat.setYarnTarget(std::nullopt);
    for(int i=0;i<120;i++)f=cat.tick(dt);
    assert(f.position.x>500&&f.clip!=C::spinAndFall);
}
static CatFrameSnapshot shakePointer(CatStateMachine& cat,DesktopDemo* demo=nullptr){
    CatFrameSnapshot frame;
    for(int i=0;i<6;i++){
        cat.updatePointerTarget({i%2?160.:480.,350});
        frame=cat.tick(dt);
        if(demo)demo->apply(frame,dt);
    }
    return frame;
}
static void checkYarnCooldowns(){
    // Switching modes must neither clear a fresh cooldown nor freeze an old one.
    for(int frames:{6,600}){
        CatStateMachine volume,wheel,shake({320,350});
        volume.handleVolumeChange(.4f,false);
        wheel.handleScroll(0,1);
        assert(has(volume.tick(dt),CatSoundCue::meow));
        assert(has(wheel.tick(dt),CatSoundCue::rollWhoosh));
        assert(has(shakePointer(shake),CatSoundCue::spinDizzy));
        for(auto cat:{&volume,&wheel,&shake}){
            cat->setYarnTarget(Point{300,150});
            for(int i=0;i<frames;++i)cat->tick(dt);
            cat->setYarnTarget(std::nullopt);
        }
        volume.handleVolumeChange(.8f,false);
        wheel.handleScroll(0,1);
        const auto voice=volume.tick(dt),roll=wheel.tick(dt),spin=shakePointer(shake);
        const bool ready=frames==600;
        assert((voice.clip==C::meow)==ready&&has(voice,CatSoundCue::meow)==ready);
        assert(roll.clip==C::roll&&has(roll,CatSoundCue::rollWhoosh)==ready);
        assert((spin.clip==C::spinAndFall)==ready&&has(spin,CatSoundCue::spinDizzy)==ready);
    }
}
static void checkDesktopInput(){
    CatStateMachine crossing({100,100});
    crossing.position={0,140};
    crossing.rebaseScreen({100,100},.5);
    assert(near((crossing.position.x-100)*2,-100)&&near((crossing.position.y-100)*2,40));
    crossing.rebaseScreen({100,100},2);
    assert(near(crossing.position.x,0)&&near(crossing.position.y,140));
    crossing.tick(dt);assert(near(crossing.smoothedPointerSpeed,0));
    WheelInput wheel;CatStateMachine fine,normal;
    wheel.apply(fine,5,false);assert(fine.tick(dt).clip==C::roll&&fine.rollAngle>0);
    wheel.apply(fine,-1,true);wheel.apply(fine,-1,true);
    for(int i=0;i<6;i++)fine.tick(dt);
    assert(fine.rollAngularVelocity<0||near(fine.rollAngle,0));
    wheel.apply(normal,-120,false);assert(near(normal.rollAngularVelocity,-6.8));
    CatStateMachine tap({200,200});tap.handleLeftClick();tap.handleLeftUp();
    auto strike=tap.tick(dt);tap.updatePointerTarget({800,200});auto after=tap.tick(dt);
    assert(after.clip==C::leftPaw&&after.position.x-strike.position.x<30);
    CatStateMachine dizzy;dizzy.triggerManualClip(C::spinAndFall);
    wheel.apply(dizzy,1,false);
    assert(dizzy.tick(dt).clip==C::spinAndFall);
    dizzy.triggerManualClip(C::idle);
    assert(dizzy.tick(dt).clip==C::idle);
    wheel.apply(dizzy,0,false);assert(dizzy.currentClip==C::idle);
    for(bool allowDrag:{false,true}){
        CatStateMachine cat({200,200});LeftButtonInput left;
        left.press(cat,{200,200},allowDrag);
        assert(cat.tick(dt).clip==C::leftPaw);
        left.move(cat,{225,200});
        assert(cat.tick(dt).clip==(allowDrag?C::drag:C::leftPaw));
        left.release(cat);assert(!cat.isDragging);
    }
    SandboxVolumeInput slider;
    CatStateMachine volume;
    int notifications=0;
    for(int i=0;i<=52;i++){
        const float level=.65f+i/184.f;
        if(slider.update(level)){
            notifications++;
            volume.handleVolumeChange(level,false);
        }
        volume.tick(.01);
    }
    assert(notifications>=4&&notifications<=6&&volume.currentClip==C::meow);
    assert(!slider.update(.93f)&&slider.update(.15f));
    assert(slider.update(1.f));
    assert(!slider.update(.95f)&&slider.update(.949f));
    CatStateMachine shake({320,350});DesktopDemo preview;preview.start(shake,C::idle);
    const auto visible=shakePointer(shake,&preview);
    assert(!preview.active()&&visible.clip==C::spinAndFall&&has(visible,CatSoundCue::spinDizzy));
    for(C clip:{C::idle,C::walk,C::run,C::sit,C::loading,C::drag,C::sleep}){
        CatStateMachine brain;brain.config.idleSleepEnabled=false;
        DesktopDemo demo{};demo.start(brain,clip);
        for(int i=0;i<300&&demo.active();i++){
            auto frame=brain.tick(dt);demo.apply(frame,dt);
            assert(frame.clip==clip&&!brain.isDragging&&frame.progress>=0&&frame.progress<1);
        }
        assert(!demo.active()&&demo.elapsed>=duration(clip)&&demo.elapsed<duration(clip)+dt+1e-8);
        assert(brain.tick(dt).clip==C::idle);
    }
}
static void checkWheelTurns(){
    // A fresh detent during landing must always advance a full turn.
    for(int hz:{30,60,120})for(int direction:{-1,1}){
        CatStateMachine cat;
        for(int turn=0;turn<32;++turn){
            const double start=cat.rollAngle;
            cat.handleScroll(0,direction);
            for(int frame=0;frame<hz;++frame){
                const auto f=cat.tick(1./hz);
                assert(f.clip==C::roll);
                if(cat.rollAngularVelocity==0)break;
            }
            assert(cat.rollAngularVelocity==0&&near(direction*(cat.rollAngle-start),2*pi));
        }
    }
    for(int hz:{30,60,120})for(int delta:{120,-120,1,-1,2,-5,60,-119}){
        WheelInput wheel;CatStateMachine cat;
        wheel.apply(cat,delta,delta==60);
        double angle=0,travel=0,pitch=0,visible=0;int frames=0;
        for(int i=0;i<hz;i++){
            auto f=cat.tick(1./hz);
            if(f.clip!=C::roll)break;
            double step=CatStateMachine::shortestAngleDelta(angle,f.progress*2*pi)*(delta>0?1:-1);
            assert(step>=-1e-6&&step<=32./hz);
            const double rotation=CatStateMachine::shortestAngleDelta(pitch,f.pose.root.pitch)*(delta>0?1:-1);
            assert(rotation>=-1e-6&&rotation<40./hz);
            visible+=rotation;pitch=f.pose.root.pitch;
            angle=f.progress*2*pi;travel+=step;frames++;
        }
        assert(near(travel,2*pi)&&near(visible,2*pi)&&near(cat.rollCurl,0));
        assert(frames>=.38*hz&&frames<=.55*hz);
    }
    CatStateMachine continuous;
    double pitch=0,turns=0;
    for(int i=0;i<120;i++){
        if(i<60)continuous.handleScroll(0,1,true);
        auto f=continuous.tick(dt);
        if(i<60)assert(f.clip==C::roll);
        double step=CatStateMachine::shortestAngleDelta(pitch,f.pose.root.pitch);
        if(f.clip==C::roll){assert(step>=-1e-6&&step<.7);turns+=step;}
        pitch=f.pose.root.pitch;
    }
    assert(turns>3*2*pi&&continuous.currentClip!=C::roll);
    // A detent every 200 ms should keep turning, not uncurl on alternate inputs.
    for(int hz:{30,60,120}){
        CatStateMachine paced;
        for(int i=0;i<2*hz;i++){
            if(i%(hz/5)==0)paced.handleScroll(0,1);
            auto f=paced.tick(1./hz);
            assert(f.clip==C::roll&&paced.rollAngularVelocity>0);
        }
        for(int i=0;i<hz;i++)paced.tick(1./hz);
        assert(paced.currentClip!=C::roll&&near(paced.rollCurl,0));
    }
}
static void checkPawPriority(){
    for(C clip:{C::leftPaw,C::rightPaw,C::bothPaws})for(bool late:{false,true}){
        CatStateMachine cat;WheelInput wheel;
        if(clip==C::leftPaw){cat.handleLeftClick();cat.handleLeftUp();}
        else if(clip==C::rightPaw)cat.handleRightClick();
        else cat.handleMiddleClick();
        const int end=clip==C::bothPaws?27:22;
        for(int i=0;i<end-1;i++){
            if(i==(late?end-6:6))wheel.apply(cat,-120,false);
            auto f=cat.tick(dt);assert(f.clip==clip&&!has(f,CatSoundCue::rollWhoosh));
        }
        bool rolled=false;
        for(int i=0;i<44;i++){
            auto f=cat.tick(dt);rolled|=f.clip==C::roll;
            if(i>=2)assert(f.clip!=clip);
        }
        assert(rolled==late&&cat.currentClip!=C::roll);
    }
}
static void checkShakeThresholds(){
    struct Trace { double width,period; C expected; };
    constexpr Trace traces[]={
        {35,.28,C::purrAndTurn},{70,.39,C::purrAndTurn},{70,.19,C::purrAndTurn},
        {120,.30,C::purrAndTurn},{150,.30,C::purrAndTurn},{160,.30,C::purrAndTurn},
        {110,.19,C::spinAndFall},{170,.30,C::spinAndFall},{180,.30,C::spinAndFall},
        {210,.30,C::spinAndFall},{320,.23,C::spinAndFall}
    };
    for(int hz:{30,60,120})for(auto trace:traces){
        CatStateMachine cat({400,300});
        for(int i=0;i<hz;i++)cat.tick(1./hz);
        for(int i=0;i<.82*hz;i++){
            double x=std::round(trace.width*.5*std::sin(i*2*pi/(hz*trace.period)));
            cat.updatePointerTarget({400+x,300});cat.tick(1./hz);
            if(cat.currentClip==C::spinAndFall||cat.currentClip==C::purrAndTurn)break;
        }
        if(cat.currentClip!=trace.expected)std::fprintf(stderr,"Shake: %g px / %g s, %d Hz, clip %d\n",trace.width,trace.period,hz,int(cat.currentClip));
        assert(cat.currentClip==trace.expected);
    }
    // A long approach must not turn two narrow sweeps into a hard shake.
    CatStateMachine approach({100,300});
    for(int i=0;i<60;i++)approach.tick(dt);
    for(int i=1;i<=12;i++){
        approach.updatePointerTarget({100.+25*i,300});approach.tick(dt);
    }
    for(int i=0;i<2;i++)for(double x:{390,380,370,360,370,380,390,400}){
        approach.updatePointerTarget({x,300});assert(approach.tick(dt).clip!=C::spinAndFall);
    }
}
// Match the input traces and tolerances in CatCursorCoreTests.swift.
static void checkGait(){
    auto check=[](C clip,CatPose::LegTarget CatPose::*leg,double swing,double stance){
        auto at=[&](double t){return CatAnimations::evaluate(clip,t).*leg;};
        assert(at(swing+.01).z>at(swing-.01).z);
        assert(at(stance+.01).z<at(stance-.01).z);
        if(clip==C::walk)assert(at(swing-.01).y>4&&std::abs(at(stance-.01).y)<.01);
    };
    double phase=0;
    for(auto leg:{&CatPose::legBL,&CatPose::legFL,&CatPose::legBR,&CatPose::legFR}){
        check(C::walk,leg,fmod(phase+.81,1.),fmod(phase+.31,1.));phase+=.25;
    }
    check(C::run,&CatPose::legFL,.145,.645);
    check(C::drag,&CatPose::legBL,.81,.31);
}
static void checkChaseReversal(){
    for(int hz:{30,60,120})for(double speed:{120.,240.,360.}){
        CatStateMachine cat({300,300},{},46);
        const double step=1./hz;
        for(int i=1;i<=2*hz;i++){
            cat.updatePointerTarget({300+speed*i*step,300});
            cat.tick(step);
        }
        assert(std::sin(cat.yaw)>.5);
        for(int i=1;i<=hz/2;i++){
            cat.updatePointerTarget({300+speed*(2-i*step),300});
            cat.tick(step);
        }
        assert(std::sin(cat.yaw)<-.5);
    }
}
static void checkFinePointerMotion(){
    for(int hz:{30,60,120}){
        const double step=1./hz;
        for(double scale:{27.6,46.,73.6}){
            CatStateMachine cat({300,300},{},scale);
            auto last=cat.tick(step);
            const Point origin=last.position;
            for(int i=0;i<hz;i++){
                const double x=i<hz/2?(i%2?1.:-1.):5*std::sin(i*2*pi*4/hz);
                cat.updatePointerTarget({300+x,300});
                const auto f=cat.tick(step);
                assert(f.clip==C::idle&&f.position==origin&&near(f.yaw,last.yaw));
                assert(std::abs(f.pose.head.yaw-last.pose.head.yaw)<4*deg);
                last=f;
            }
            // The paws stay put, but a small deliberate offset should draw the gaze.
            cat.updatePointerTarget({305,300});
            for(int i=0;i<hz/6;i++)last=cat.tick(step);
            assert(last.position==origin&&last.pose.eyes.lookX>.03&&last.pose.head.yaw>.01);
        }
        CatStateMachine cat({300,300});
        for(int i=1;i<=45;i++){
            cat.updatePointerTarget({300.+i,300});
            cat.tick(step);
        }
        // The body trails the cursor by the paw reach when facing right.
        const auto offset=CatProjection::screenOffsetFromCenter(CatProjection::pawContactAnchor(C::walk),cat.yaw,34);
        assert(cat.currentClip==C::walk&&std::hypot(cat.position.x+offset.x-345,cat.position.y+offset.y-300)<10);
        for(int i=1;i<=hz/2;i++){
            const double before=cat.yaw;
            cat.updatePointerTarget({345.-600*i*step,300});
            const auto f=cat.tick(step);
            assert(std::abs(CatStateMachine::shortestAngleDelta(before,f.yaw))<=17*step+1e-6);
        }
        assert(cat.currentClip==C::run&&cat.yaw<0);
        // High instantaneous speed around the end of a run is not another run.
        for(int i=0;i<2*hz;i++){
            cat.updatePointerTarget({45,300+(i%2?5.:-5.)});
            cat.tick(step);
        }
        assert(cat.isSettledAtCanonicalPerch()&&cat.currentClip==C::idle);
        const Point stopped=cat.position;
        double lastHead=cat.tick(step).pose.head.yaw;
        for(int i=0;i<hz/2;i++){
            cat.updatePointerTarget({45,300+(i%2?5.:-5.)});
            const auto f=cat.tick(step);
            assert(std::abs(f.pose.head.yaw-lastHead)<3*deg);
            lastHead=f.pose.head.yaw;
            assert(f.clip==C::idle&&std::hypot(f.position.x-stopped.x,f.position.y-stopped.y)<.1);
        }
    }
}
static void checkFastFollowAndNoClickSnap(){
    CatStateMachine follow({0,0});
    for(int i=0;i<30;i++){
        follow.updatePointerTarget({1000,0});
        follow.tick(dt);
    }
    assert(1000-follow.position.x<350);

    CatStateMachine click({0,0});
    click.updatePointerTarget({1200,0});
    click.tick(dt);
    click.handleLeftClick({1200,0});
    bool struck=false;
    for(int i=0;i<90&&!struck;i++){
        const Point before=click.position;
        const auto frame=click.tick(dt);
        assert(std::hypot(click.position.x-before.x,click.position.y-before.y)<36);
        struck=frame.clip==C::leftPaw;
    }
    assert(struck);
}

static void checkGestures(){
    for(bool hard:{false,true}){
        CatStateMachine shake({300,300});
        const C expected=hard?C::spinAndFall:C::purrAndTurn;
        for(int i=0;i<24&&shake.currentClip!=expected;i++){
            double offset=(i/(hard?2:4)%2?-1:1)*(hard?140.:32.);
            shake.updatePointerTarget({300+offset,300});shake.tick(dt);
        }
        assert(shake.currentClip==expected);
    }
    CatStateMachine tease({400,300});std::optional<Point> anchor;
    double low=pi,high=-pi;
    for(int i=1;i<=90;i++){
        tease.updatePointerTarget({400+sin(i*dt*2*pi*2.2)*110,300});
        auto frame=tease.tick(dt);
        if(!tease.isFascinatedTracking)continue;
        if(!anchor)anchor=frame.position;
        assert(hypot(frame.position.x-anchor->x,frame.position.y-anchor->y)<6);
        low=std::min(low,frame.pose.head.yaw);high=std::max(high,frame.pose.head.yaw);
    }
    assert(anchor&&high-low>.7);
    tease.updatePointerTarget({510,300});bool pounce=false;
    for(int i=0;i<20&&!pounce;i++)pounce=tease.tick(dt).clip==C::run||tease.isPouncing;
    assert(pounce);
    CatStateMachine far({200,200});far.handleLeftClick({420,200});
    assert(far.tick(dt).clip==C::run);
    for(int i=0;i<30&&far.currentClip!=C::leftPaw;i++)far.tick(dt);
    assert(far.currentClip==C::leftPaw&&hypot(far.position.x-420,far.position.y-200)<45);
}
static void checkDizzyRecovery(){
    for(bool manual:{false,true}){
        CatStateMachine cat({320,350},{},46);
        DesktopDemo demo;
        if(manual)demo.start(cat,C::spinAndFall);
        else shakePointer(cat);
        assert(cat.currentClip==C::spinAndFall);
        const Point start=cat.position;
        const double facing=cat.yaw;
        bool fell=false;
        for(int i=0;i<230&&cat.currentClip==C::spinAndFall;i++){
            cat.updatePointerTarget({i<40&&i%2?100.:850.,350});
            if(i==60){
                cat.handleLeftClick();cat.handleLeftDrag({900,350});cat.handleLeftUp();
                cat.handleRightClick();cat.handleMiddleClick();cat.handleVolumeChange(.8f,false);
                WheelInput wheel;wheel.apply(cat,120,false);
            }
            auto f=cat.tick(dt);
            if(f.clip!=C::spinAndFall){assert(i>=210);break;}
            if(i==60)assert(f.soundCues.empty()&&!cat.isDragging);
            assert(near(f.position.x,start.x)&&near(f.position.y,start.y)&&near(f.yaw,facing));
            fell|=std::abs(f.pose.root.roll)>1;
        }
        assert(fell&&cat.currentClip!=C::spinAndFall);
        for(int i=0;i<90;i++){
            auto before=cat.position;auto f=cat.tick(dt);
            assert(f.clip!=C::spinAndFall&&hypot(f.position.x-before.x,f.position.y-before.y)<36);
        }
        assert(hypot(cat.position.x-850,cat.position.y-350)<55);
    }
}
static void checkPlantedActions(){
    CatStateMachine rub({100,300});
    rub.updatePointerTarget({400,300});
    for(int i=0;i<80;i++)rub.tick(dt);
    // Playground: 120 px peak to peak, one round trip every 300 ms.
    for(int i=1;i<=60&&rub.currentClip!=C::purrAndTurn;i++){
        rub.updatePointerTarget({400+60*sin(2*pi*i/18),300});rub.tick(dt);
    }
    assert(rub.currentClip==C::purrAndTurn);
    // A press during the turn must neither interrupt it nor arm a later drag.
    for(C paw:{C::leftPaw,C::rightPaw,C::bothPaws}){
        auto cat=rub;
        LeftButtonInput left;
        const auto click=[&]{
            if(paw==C::leftPaw)left.press(cat,cat.pointerPosition,true);
            else if(paw==C::rightPaw)cat.handleRightClick();
            else cat.handleMiddleClick();
        };
        const auto start=cat.position;
        const Point target{start.x-15,start.y-30};
        cat.updatePointerTarget(target);
        for(int i=0;i<120;i++){
            if(i==0||i==60||i==119)click();
            const auto frame=cat.tick(dt);
            assert(frame.clip==C::purrAndTurn&&frame.position==start&&!has(frame,CatSoundCue::pawTap));
            assert(!left.down&&!left.canDrag);
        }
        for(int i=0;i<40;i++){
            const auto frame=cat.tick(dt);
            assert(!has(frame,CatSoundCue::pawTap));
        }
        assert(cat.currentClip!=C::purrAndTurn);
        left.move(cat,{target.x+10,target.y});
        assert(!cat.isDragging);
        left.release(cat);
        click();
        const auto frame=cat.tick(dt);
        assert(frame.clip==paw&&has(frame,CatSoundCue::pawTap));
    }
    {
        CatStateMachine cat({400,300});cat.triggerManualClip(C::purrAndTurn);
        for(int i=0;i<30;i++)cat.tick(dt);
        cat.updatePointerTarget({570,300});
        for(int i=0;i<125;i++)assert(cat.tick(dt).clip==C::purrAndTurn);
        for(int i=0;i<3;i++)cat.tick(dt);
        assert(cat.currentClip!=C::purrAndTurn);
    }
    for(auto clip:{C::stretch,C::lieDown}){
        CatStateMachine cat({400,300});cat.triggerManualClip(clip);
        auto start=cat.tick(dt);
        cat.updatePointerTarget({405,300});
        for(int i=0;i<20;i++){
            auto f=cat.tick(dt);
            assert(f.clip==clip&&near(f.position.x,start.position.x)&&near(f.position.y,start.position.y));
        }
        cat.updatePointerTarget({830,300});
        assert(cat.tick(dt).clip==C::run);
    }
}
static void checkRestTiming(){
    for(int hz:{30,60,120}){
        CatStateMachine cat({320,350},{},46);
        auto advance=[&]{return cat.tick(1./hz);};
        for(int i=1;i<=hz/2;i++){
            cat.updatePointerTarget({320.+600.*i/hz,350});advance();
        }
        for(int i=1;i<=4*hz;i++){
            auto f=advance();
            if(i==hz)assert(f.yaw<.85);
            if(i==2*hz)assert(f.clip==C::sit);
            if(i==3*hz)assert(f.clip==C::lieDown);
            if(i==4*hz)assert(f.clip==C::sleep);
        }
    }
}
static void checkLieDown(){
    CatStateMachine standing({200,200}),sitting({200,200});
    standing.tick(dt);standing.triggerManualClip(C::lieDown);
    auto start=standing.tick(dt);assert(start.clip==C::lieDown&&start.progress<.05);
    for(int i=0;i<120;i++)sitting.tick(dt);
    assert(sitting.currentClip==C::sit);sitting.triggerManualClip(C::lieDown);
    auto seated=sitting.tick(dt);
    assert(seated.clip==C::lieDown&&std::abs(seated.progress-CatAnimations::lieDownSeatedProgress)<.02);
    for(int i=0;i<100;i++)assert(sitting.tick(dt).pose.pelvis.y<16);
    assert(sitting.currentClip==C::sleep);
}
static void checkTailShapes(){
    auto pose=CatPose::rest();
    pose.tail.lift=50*deg;
    pose.tail.curlUp=45*deg;
    pose.tail.ground=0;
    const auto shortHair=CatRigSolver::solve(pose);
    const auto longHair=CatRigSolver::solve(pose,CatCoat::ragdoll);
    assert((longHair.tail.back()-shortHair.tail.back()).length()>1);
    for(auto coat:{CatCoat::goldenShaded,CatCoat::silverShaded}){
        const auto medium=CatRigSolver::solve(pose,coat);
        assert((medium.tail.back()-shortHair.tail.back()).length()<1e-6);
        assert(shortHair.tailRadius(6)<medium.tailRadius(6)&&medium.tailRadius(6)<longHair.tailRadius(6));
    }
}
int main(){
    checkPreviewTimeline();
    auto ws=std::make_unique<RigWorkspace>();int frames=0;
    checkTailShapes();
    for(int i=0;i<17;i++){
        C clip=C(i);
        for(int j=0;j<frameCount(clip);j++){
            auto pose=CatAnimations::evaluate(clip,double(j)/(frameCount(clip)-1));
            auto r=CatRigSolver::solve(pose);frames++;
            assert(r.tail.size()==13 && std::isfinite(r.head.length()+r.pelvis.y+pose.root.yaw));
            for(auto pt:r.tail)assert(std::isfinite(pt.length()));
            if(j%6!=0)continue;
            const bool hi=j%12==0;
            const int step=hi?1:2;
            for(auto coat:{CatCoat::black,CatCoat::ragdoll,CatCoat::goldenShaded,CatCoat::silverShaded}){
                const auto rig=coat==CatCoat::black?r:CatRigSolver::solve(pose,coat);
                ws->buildEllipsoids(rig,pose,hi);
                int mask=0;for(auto sp:ws->spans)mask|=1<<sp.part;
                assert(mask==0x1ff&&ws->spans.size()==(coat==CatCoat::black?11u:31u));
                assert(ws->count<=RigWorkspace::maxEllipsoids);
                for(int k=0;k<ws->count;k++)if(ws->part[k]==RigWorkspace::partTail)
                    assert(ws->tailU[k]>=0&&ws->tailU[k]<=1);
                ws->projectSupports(step);ws->evaluateSDF(hi?3.5:46./60,step,rig,pose);
                auto loops=ws->marchingSquares(ws->mergedSDF,0,1);assert(!loops.empty());
                for(auto& loop:loops)for(double v:loop)assert(std::isfinite(v));
            }
        }
    }
    auto r=CatRigSolver::solve(CatPose::rest());
    assert(near(r.head.y,46.55)&&near(r.head.z,20.65));
    assert(near(r.earL.tip.x,12.4)&&near(r.earR.tip.x,-12.4)&&near(r.earL.tip.y,79.35)&&near(r.earL.tip.z,18.65));
    for(int a=-180;a<=180;a+=15){
        CatPose p;p.root.yaw=a*deg;auto rig=CatRigSolver::solve(p);
        for(int side:{1,-1}){
            auto tip=CatRigSolver::projectRigYDown(side>0?rig.earL.tip:rig.earR.tip);
            double x=side*12.4*cos(a*deg)+18.65*sin(a*deg),z=18.65*cos(a*deg)-side*12.4*sin(a*deg);
            assert(near(tip.x,x)&&near(tip.y,z*sin(22*deg)-79.35*cos(22*deg)));
        }
        for(C clip:{C::leftPaw,C::rightPaw,C::bothPaws,C::drag}){
            auto center=CatStateMachine::computeAlignedBodyCenter({500,400},clip,a*deg,46);
            auto offset=CatProjection::screenOffsetFromCenter(CatProjection::pawContactAnchor(clip),a*deg,46);
            assert(near(center.x+offset.x,500)&&near(center.y+offset.y,400));
        }
    }
    assert(near(CatStateMachine::shortestAngleDelta(pi-.1,-pi+.1),.2));
    CatStateMachine move({100,100});
    for(int i=1;i<=18;i++){move.updatePointerTarget({100+i*2.5,100});move.tick(dt);}assert(move.currentClip==C::walk);
    for(int i=1;i<=14;i++){move.updatePointerTarget({145+i*12.,100});move.tick(dt);}assert(move.currentClip==C::run);
    CatStateMachine click;click.handleLeftClick();auto left=click.tick(dt);
    assert(left.clip==C::leftPaw&&has(left,CatSoundCue::pawTap));
    click.handleRightClick();assert(click.tick(dt).clip==C::rightPaw);
    click.handleMiddleClick();assert(click.tick(dt).clip==C::bothPaws);
    CatStateMachine drag({200,200});drag.handleLeftClick();drag.tick(dt);drag.handleLeftDrag({180,200});
    assert(drag.tick(dt).clip==C::drag&&drag.isDragging);drag.handleLeftUp();assert(drag.tick(dt).clip!=C::drag&&!drag.isDragging);
    CatStateMachine volume;volume.handleVolumeChange(.9f,false);auto v=volume.tick(dt);
    assert(v.clip==C::meow&&has(v,CatSoundCue::meow)&&v.soundCues.front().value>1.15);
    CatStateMachine scroll;scroll.handleScroll(0,4);auto up=scroll.tick(dt);
    assert(up.clip==C::roll&&scroll.rollAngularVelocity>0&&has(up,CatSoundCue::rollWhoosh));
    for(int i=0;i<180;i++)scroll.tick(dt);
    assert(scroll.currentClip!=C::roll);
    CatStateMachine pad;pad.handleScroll(0,20,true);pad.tick(dt);assert(pad.rollAngle>0);
    pad.handleScroll(0,-40,true);for(int i=0;i<60;i++)pad.tick(dt);
    assert(pad.currentClip!=C::roll&&near(pad.rollCurl,0));
    CatStateMachine rest({200,200});bool sleepy=false,lie=false;
    for(int i=0;i<210;i++){auto s=rest.tick(1./30);sleepy|=rest.isDrowsySitting;lie|=s.clip==C::lieDown;}
    assert(sleepy&&lie&&rest.currentClip==C::sleep);
    rest.updatePointerTarget({205,200});for(int i=0;i<15;i++)rest.tick(dt);
    assert(rest.currentClip==C::sleep);rest.updatePointerTarget({216,200});auto wake=rest.tick(dt);
    assert(wake.clip==C::wakeUp&&has(wake,CatSoundCue::wakeStretch));
    checkGait();checkGestures();checkLieDown();checkDesktopInput();
    checkChaseReversal();
    checkFinePointerMotion();
    checkFastFollowAndNoClickSnap();
    checkYarnChase();
    checkYarnCooldowns();
    checkYarnPaws();
    checkWheelTurns();checkPawPriority();checkShakeThresholds();
    checkPlantedActions();
    checkRestTiming();
    checkDizzyRecovery();
    printf("OK: 17 clips / %d poses, SDF, 50 ear projections, 100 paw anchors, gait, clicks, fast follow, smooth click pursuit, drag, volume, roll, shake, tease, pounce, lie down, sleep, wake, DPI, fine wheel, desktop demos, planted actions, dizzy recovery and 30/60/120 Hz rest timing\n",frames);
}
