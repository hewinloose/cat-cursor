#include "Panel.h"
#include "Audio.h"
#include "DesktopInput.h"
#include "YarnWindow.h"
#include "Update.h"
#include "PreferencesPopup.h"
#include "../Graphics/Bitmap.h"
#include <commctrl.h>
#include <shellapi.h>
#include "MonitorScale.h"
#include <algorithm>
#include <chrono>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <atomic>

namespace cat {
namespace {
constexpr UINT trayEvent=WM_APP+1,openSettings=WM_APP+2,updateReady=WM_APP+3;
constexpr wchar_t hostClass[]=L"CatCursor.Native.Host",layerClass[]=L"CatCursor.Native.Layer";
using Clock=std::chrono::steady_clock;
struct Screen {
    HMONITOR monitor=nullptr;
    double dpi=1;
    // Anchor the new coordinate system at the crossing point to avoid a velocity spike on mixed-DPI desktops.
    Point origin{};
    Point logical(POINT p)const{return {origin.x+p.x/dpi,origin.y-p.y/dpi};}
    POINT physical(Point p)const{return {lround((p.x-origin.x)*dpi),lround((origin.y-p.y)*dpi)};}
    Point pointer(std::optional<POINT> focus={}){
        POINT p{};GetCursorPos(&p);auto m=MonitorFromPoint(focus.value_or(p),MONITOR_DEFAULTTONEAREST);
        if(m!=monitor){
            auto before=logical(p);monitor=m;dpi=monitorScale(m);
            origin={before.x-p.x/dpi,before.y+p.y/dpi};
        }
        return logical(p);
    }
};
class Desktop {
    HINSTANCE instance=GetModuleHandleW(nullptr);
    HWND host=nullptr,overlay=nullptr,dot=nullptr;
    NOTIFYICONDATAW tray{};
    UINT taskbar=RegisterWindowMessageW(L"TaskbarCreated");
    bool paused=false,menuOpen=false,hotkey=false;
    LeftButtonInput left;
    Settings settings=Settings::load();
    YarnWindow yarn{settings};
    int yarnHotkeyId=0;
    Screen screen;
    CatStateMachine brain{screen.pointer(),config(),ppu()};
    WheelInput wheel;
    DesktopDemo demo;
    Point pointer(){
        const double oldDpi=screen.dpi;
        auto p=screen.pointer(yarn.active()?std::optional{yarn.target()}:std::nullopt);
        if(oldDpi!=screen.dpi)brain.rebaseScreen(p,oldDpi/screen.dpi);
        return p;
    }
    Bitmap catImage,dotImage;
    Audio audio;
    std::unique_ptr<PendingUpdate> pendingUpdate;
    std::jthread updateThread;
    std::atomic<bool> updateFinished{false};
    bool manualUpdateCheck=false;
    UpdateCheckResult updateResult=UpdateCheckResult::failed;
    std::unique_ptr<Panel> panel;
    std::unique_ptr<PreferencesPopup> preferences;
    Clock::time_point last{},lastVolume{};
    POINT dotCenter{};
    double dotScale=0;
    int dotStyle=0;
    CatBehaviorConfig config()const{return {settings.reactToVolume,settings.shake,settings.wheel,settings.rest};}
    double ppu()const{return 46.*settings.size/100;}
    void notify(DWORD op){
        lstrcpynW(tray.szTip,paused?L"Cat Cursor · 已暂停":L"Cat Cursor · 单击设置，右键菜单",ARRAYSIZE(tray.szTip));
        Shell_NotifyIconW(op,&tray);
    }
    void release(){left.release(brain);}
    void toggle(){
        paused=!paused;release();notify(NIM_MODIFY);
        if(paused){KillTimer(host,1);ShowWindow(overlay,SW_HIDE);ShowWindow(dot,SW_HIDE);yarn.suspend();audio.stop();}
        else{
            float v=0;bool mute=false;audio.volumeChanged(v,mute);
            last=Clock::now();SetTimer(host,1,16,nullptr);
        }
    }
    void stopYarn(){
        if(!yarn.active())return;
        yarn.stop();
        brain.updatePointer(pointer(),ppu());
        brain.setYarnTarget(std::nullopt);
    }
    void toggleYarn(){
        if(paused)toggle();
        if(yarn.active()){stopYarn();return;}
        release();demo.cancel();
        ShowWindow(dot,SW_HIDE);
        yarn.start();
    }
    void play(CatClip clip){if(paused)toggle();stopYarn();release();demo.start(brain,clip);}
    bool bindYarn(YarnShortcut shortcut){
        if(yarnHotkeyId && settings.yarnShortcut==shortcut)return true;
        if(shortcut==YarnShortcut{MOD_CONTROL|MOD_ALT,'P'})return false;
        // Reserve the new binding before releasing the old one, including on conflicts.
        const int next=yarnHotkeyId==2?3:2;
        if(!RegisterHotKey(host,next,shortcut.modifiers|MOD_NOREPEAT,shortcut.key))return false;
        if(yarnHotkeyId)UnregisterHotKey(host,yarnHotkeyId);
        yarnHotkeyId=next;
        if(settings.yarnShortcut!=shortcut){
            settings.yarnShortcut=shortcut;
            settings.save();
        }
        return true;
    }
    void startUpdateCheck(bool manual=false){
        manualUpdateCheck=manualUpdateCheck||manual;
        if(manual&&preferences)preferences->setUpdateChecking(true);
        if(!settings.autoUpdate&&!manualUpdateCheck){updateThread.request_stop();return;}
        if(updateThread.joinable())return;
        updateThread=std::jthread([this](std::stop_token stop){
            try {
                auto update=std::make_unique<PendingUpdate>();
                updateResult=update->download(stop);
                if(updateResult==UpdateCheckResult::available&&!stop.stop_requested())pendingUpdate=std::move(update);
            } catch(...) { updateResult=UpdateCheckResult::failed; }
            updateFinished.store(true);
            PostMessageW(host,updateReady,0,0);
        });
    }
    void handleUpdate(){
        if(!updateFinished.exchange(false))return;
        updateThread.join();
        auto update=std::move(pendingUpdate);
        const auto result=updateResult;
        const bool manual=std::exchange(manualUpdateCheck,false);
        if(!settings.autoUpdate&&!manual)return;
        if(result==UpdateCheckResult::cancelled){
            if(manual&&preferences)preferences->setUpdateMessage(L"检查已取消。");
            if(settings.autoUpdate)startUpdateCheck();
            return;
        }
        if(result==UpdateCheckResult::upToDate){if(manual&&preferences)preferences->setUpdateMessage(L"当前已是最新版本。");return;}
        if(result==UpdateCheckResult::localNewer){if(manual&&preferences)preferences->setUpdateMessage(L"当前程序版本高于 GitHub 发布版本。");return;}
        if(result!=UpdateCheckResult::available||!update){
            if(manual&&preferences){
                const wchar_t* message=L"更新检查失败，请稍后重试。";
                switch(result){
                case UpdateCheckResult::connectionFailed: message=L"无法连接 GitHub 更新服务器，请检查网络后重试。"; break;
                case UpdateCheckResult::missingManifest: message=L"GitHub 尚未提供更新清单，请稍后重试。"; break;
                case UpdateCheckResult::missingPackage: message=L"GitHub 尚未提供对应的 Windows 更新包，请稍后重试。"; break;
                case UpdateCheckResult::serverRejected: message=L"GitHub 拒绝了更新请求，请稍后重试。"; break;
                case UpdateCheckResult::invalidManifest: message=L"更新信息格式无效，请稍后重试。"; break;
                case UpdateCheckResult::downloadFailed: message=L"更新包下载失败，请检查网络后重试。"; break;
                case UpdateCheckResult::manifestReadFailed: message=L"更新清单读取失败，请稍后重试。"; break;
                case UpdateCheckResult::saveFailed: message=L"更新包保存失败，请检查磁盘空间和权限后重试。"; break;
                case UpdateCheckResult::verificationFailed: message=L"更新包校验失败，已取消安装。请稍后重试。"; break;
                default: break;
                }
                preferences->setUpdateMessage(message);
            }
            return;
        }
        const auto& version=update->package.version;
        const auto message=L"发现 Cat Cursor 新版本 v"+std::wstring(version.begin(),version.end())+L"。现在重启并安装吗？";
        if(preferences)preferences->setUpdateMessage((L"已发现新版本 v"+std::wstring(version.begin(),version.end())).c_str());
        HWND owner=GetActiveWindow();
        const bool confirmed=MessageBoxW(owner,message.c_str(),manual?L"检查更新":L"Cat Cursor 自动更新",MB_YESNO|MB_ICONINFORMATION|MB_DEFBUTTON2)==IDYES;
        const auto installed=update->install(confirmed,manual,settings.autoUpdate);
        if(installed==UpdateInstallResult::installed)PostQuitMessage(0);
        if(installed==UpdateInstallResult::installed)PostQuitMessage(0);
        else if(installed==UpdateInstallResult::failed||installed==UpdateInstallResult::verificationFailed){
            const wchar_t* error=installed==UpdateInstallResult::verificationFailed?L"更新包校验失败，已取消安装。请重新检查更新。":L"安装失败，请从发布页手动更新。";
            MessageBoxW(owner,error,L"Cat Cursor",MB_OK|MB_ICONWARNING);
        }
    }
    void showPreferences(){
        if(!panel)return;
        if(!preferences)preferences=std::make_unique<PreferencesPopup>(settings,panel->hwnd(),[this]{
            settings.save();
            startUpdateCheck();
        },[this]{startUpdateCheck(true);},[this](YarnShortcut shortcut){return bindYarn(shortcut);},[this]{
            ShellExecuteW(preferences->hwnd(),L"open",L"https://github.com/hewinloose/cat-cursor",nullptr,nullptr,SW_SHOWNORMAL);
        });
        preferences->show();
    }
    void showPanel(){
        if(preferences&&IsWindowVisible(preferences->hwnd())){SetForegroundWindow(preferences->hwnd());return;}
        release();
        if(!panel)panel=std::make_unique<Panel>(settings,[this]{
            brain.config=config();if(!settings.audio)audio.stop();settings.save();
            if(yarn.active())yarn.fit();
        },[this](CatClip clip){play(clip);},[this](float level){
            if(paused)toggle();
            stopYarn();
            demo.cancel();
            brain.handleVolumeChange(level,level<=.01f);
        },[this](CatSoundCue cue){
            audio.preview(cue,CatCoat(settings.coat),settings.audio,settings.volume/100.);
        },[this]{showPreferences();});
        panel->show();
    }
    void menu(){
        constexpr int firstCoat=10;
        release();menuOpen=true;HMENU root=CreatePopupMenu(),coats=CreatePopupMenu();
        AppendMenuW(root,MF_STRING,1,L"设置与动作…");
        AppendMenuW(root,MF_STRING,2,paused?(hotkey?L"继续陪伴\tCtrl+Alt+P":L"继续陪伴"):(hotkey?L"暂停陪伴\tCtrl+Alt+P":L"暂停陪伴"));
        std::wstring yarnItem=yarn.active()?L"回到鼠标":L"玩毛线球";
        if(yarnHotkeyId)yarnItem+=L"\t"+settings.yarnShortcut.label();
        AppendMenuW(root,MF_STRING,4,yarnItem.c_str());
        for(int i=0;i<coatCount;++i)
            AppendMenuW(coats,MF_STRING|(i==settings.coat?MF_CHECKED:MF_UNCHECKED),firstCoat+i,kCoatItems[i]);
        AppendMenuW(root,MF_POPUP,reinterpret_cast<UINT_PTR>(coats),L"更改花色");
        AppendMenuW(root,MF_SEPARATOR,0,nullptr);AppendMenuW(root,MF_STRING,3,L"退出 Cat Cursor");
        POINT p{};GetCursorPos(&p);SetForegroundWindow(host);
        int cmd=TrackPopupMenu(root,TPM_RETURNCMD|TPM_RIGHTBUTTON,p.x,p.y,0,host,nullptr);
        DestroyMenu(root);menuOpen=false;PostMessageW(host,WM_NULL,0,0);
        if(cmd==1)showPanel();else if(cmd==2)toggle();else if(cmd==3)PostQuitMessage(0);
        else if(cmd==4)toggleYarn();
        else if(cmd>=firstCoat&&cmd<firstCoat+coatCount&&settings.coat!=cmd-firstCoat){
            settings.coat=cmd-firstCoat;
            settings.save();
            if(panel)panel->syncControls();
        }
    }
    void input(HRAWINPUT handle){
        if(paused||yarn.active())return;
        RAWINPUT raw{};UINT size=sizeof(raw);
        if(GetRawInputData(handle,RID_INPUT,&raw,&size,sizeof(RAWINPUTHEADER))==UINT(-1)||raw.header.dwType!=RIM_TYPEMOUSE)return;
        // Move the marker on input, independently of the cat's animation timer.
        if(settings.dot)pointerDot();
        if(menuOpen)return;
        auto& m=raw.data.mouse;auto flags=m.usButtonFlags;
        if(flags&RI_MOUSE_LEFT_BUTTON_UP)release();
        if(!flags&&!left.down)return;
        auto p=pointer();
        if(flags&(RI_MOUSE_LEFT_BUTTON_DOWN|RI_MOUSE_RIGHT_BUTTON_DOWN|RI_MOUSE_MIDDLE_BUTTON_DOWN|RI_MOUSE_WHEEL|RI_MOUSE_HWHEEL))demo.cancel();
        // Like the Swift local + global monitors, process panel input here exactly once.
        brain.updatePointer(p,ppu());
        if(flags&RI_MOUSE_LEFT_BUTTON_DOWN)left.press(brain,p,!panel||panel->allowsDragAtCursor());
        else if(left.down&&(m.lLastX||m.lLastY))left.move(brain,p);
        if(flags&RI_MOUSE_RIGHT_BUTTON_DOWN)brain.handleRightClick();
        if(flags&RI_MOUSE_MIDDLE_BUTTON_DOWN)brain.handleMiddleClick();
        if(flags&RI_MOUSE_WHEEL)wheel.apply(brain,short(m.usButtonData),false);
        if(flags&RI_MOUSE_HWHEEL)wheel.apply(brain,short(m.usButtonData),true);
    }
    void pointerDot(){
        if(!settings.dot){if(IsWindowVisible(dot))ShowWindow(dot,SW_HIDE);return;}
        POINT center{};
        if(!GetCursorPos(&center))return;
        const int halfSize=int(ceil(17*screen.dpi));
        bool redraw=dotStyle!=settings.dot||dotScale!=screen.dpi;
        if(redraw){
            dotScale=screen.dpi;dotStyle=settings.dot;int size=2*halfSize;
            auto rt=dotImage.begin(size,size);Canvas c(rt);c.transform(D2D1::Matrix3x2F::Scale(float(dotScale),float(dotScale))*D2D1::Matrix3x2F::Translation(size*.5f,size*.5f));
            if(dotStyle==1){
                c.ellipse({0,.8},7.8,7.8,rgb(0,.14));c.ellipse({},5.4,5.4,rgb(0x050505,.98));c.ring({},5.4,5.4,rgb(0xffffff,.98),2.6);
            }else{
                D2D1_GRADIENT_STOP stops[]={{0,rgba(.98,.22,.22,.52)},{2.f/14.5f,rgba(.98,.22,.22,.52)},{1,rgba(.98,.22,.22,0)}};
                ComPtr<ID2D1GradientStopCollection> gradient;ComPtr<ID2D1RadialGradientBrush> glow;
                if(SUCCEEDED(rt->CreateGradientStopCollection(stops,3,&gradient))&&SUCCEEDED(rt->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties({},{},14.5f,14.5f),gradient.Get(),&glow)))
                    rt->FillEllipse(D2D1::Ellipse({},14.5f,14.5f),glow.Get());
                c.ellipse({},5,5,rgba(.96,.19,.22));c.ring({},5,5,rgb(0xffffff,.95),2);c.ellipse({},1.9,1.9,rgba(1,.92,.92,.95));
            }
            dotImage.end();
        }
        if(redraw||!IsWindowVisible(dot)){
            dotImage.present(dot,center);
        }else{
            if(center.x==dotCenter.x&&center.y==dotCenter.y)return;
            // Reuse the layered bitmap; avoid copying pixels on every mouse packet.
            if(!SetWindowPos(dot,nullptr,center.x-halfSize,center.y-halfSize,0,0,
                             SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE))return;
        }
        dotCenter=center;
    }
    void keepLayersOnTop(){
        if(!IsWindowVisible(overlay))return;
        // Only the black-and-white dot sits behind the cat; laser and yarn stay in front.
        const HWND marker=yarn.active()?yarn.hwnd():dot;
        const bool markerInFront=yarn.active()||settings.dot==2;
        HWND front=overlay,back=nullptr;
        if(IsWindowVisible(marker)){
            front=markerInFront?marker:overlay;
            back=markerInFront?overlay:marker;
        }
        if(!GetWindow(front,GW_HWNDPREV)&&(!back||GetWindow(front,GW_HWNDNEXT)==back))return;
        // Shell menus and other topmost windows can move ahead of an already topmost layer.
        constexpr UINT flags=SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE;
        SetWindowPos(front,HWND_TOPMOST,0,0,0,0,flags);
        if(back)SetWindowPos(back,front,0,0,0,0,flags);
    }
    void tick(){
        if(paused)return;
        auto now=Clock::now();double dt=std::chrono::duration<double>(now-last).count();last=now;
        if(yarn.active())yarn.update();
        auto p=pointer();
        if((left.down||brain.isDragging)&&!(GetAsyncKeyState(VK_LBUTTON)&0x8000))release();
        brain.updatePointer(p,ppu());
        if(yarn.active())brain.setYarnTarget(screen.logical(yarn.target()),yarn.dragging());
        if(now-lastVolume>=std::chrono::milliseconds(100)){
            lastVolume=now;float v=0;bool mute=false;
            if(audio.volumeChanged(v,mute)&&settings.reactToVolume&&!yarn.active()){demo.cancel();brain.handleVolumeChange(v,mute);}
            CURSORINFO info{};info.cbSize=sizeof(info);
            brain.setSystemBusy(GetCursorInfo(&info)&&(info.hCursor==LoadCursorW(nullptr,IDC_WAIT)||info.hCursor==LoadCursorW(nullptr,IDC_APPSTARTING)));
        }
        dt=std::clamp(dt,.001,.1);
        auto frame=brain.tick(dt);auto coat=CatCoat(settings.coat);
        demo.apply(frame,dt);
        audio.update(frame.clip,frame.soundCues,coat,settings.audio,settings.volume/100.);
        int size=2*int(ceil(130*std::max(.75,settings.size/100.)*screen.dpi));
        auto rt=catImage.begin(size,size);
        drawCat(rt,D2D1::RectF(0,0,float(size),float(size)),frame.pose,frame.yaw,ppu()*screen.dpi,{coat});
        catImage.end();catImage.present(overlay,screen.physical(frame.position));
        if(yarn.active())yarn.draw(ppu()*screen.dpi,frame.yarnOffsetX*screen.dpi);
        else pointerDot(); // Resample after rendering, also covering non-raw cursor moves.
        keepLayersOnTop();
    }
    static LRESULT CALLBACK proc(HWND wnd,UINT msg,WPARAM wp,LPARAM lp){
        if(msg==WM_NCCREATE)SetWindowLongPtrW(wnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
        auto self=reinterpret_cast<Desktop*>(GetWindowLongPtrW(wnd,GWLP_USERDATA));
        if(self)try{
            if(msg==self->taskbar){self->notify(NIM_ADD);return 0;}
            switch(msg){
            case WM_TIMER:if(wp==1)self->tick();return 0;
            case WM_HOTKEY:
                if(wp==1)self->toggle();
                else if(self->yarnHotkeyId && wp==WPARAM(self->yarnHotkeyId))self->toggleYarn();
                return 0;
            case WM_INPUT:self->input(reinterpret_cast<HRAWINPUT>(lp));break;
            case openSettings:self->showPanel();return 0;
            case updateReady:self->handleUpdate();return 0;
            case trayEvent:
                if(lp==WM_LBUTTONUP)self->showPanel();else if(lp==WM_RBUTTONUP)self->menu();return 0;
            case WM_DISPLAYCHANGE:case WM_SETTINGCHANGE:
                self->screen.monitor=nullptr;
                if(self->yarn.active())self->yarn.fit();
                break;
            case WM_CLOSE:PostQuitMessage(0);return 0;
            }
        }catch(...){PostQuitMessage(1);return 0;}
        return DefWindowProcW(wnd,msg,wp,lp);
    }
public:
    int run(bool settingsOpen){
        WNDCLASSW wc{};wc.hInstance=instance;wc.lpfnWndProc=proc;wc.lpszClassName=hostClass;RegisterClassW(&wc);
        host=CreateWindowExW(WS_EX_TOOLWINDOW,hostClass,L"Cat Cursor",WS_POPUP,0,0,0,0,nullptr,nullptr,instance,this);
        wc.lpfnWndProc=DefWindowProcW;wc.lpszClassName=layerClass;RegisterClassW(&wc);
        auto layer=[&]{return CreateWindowExW(WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE|WS_EX_TOPMOST,
            layerClass,L"",WS_POPUP,0,0,1,1,nullptr,nullptr,instance,nullptr);};
        overlay=layer();dot=layer();if(!host||!overlay||!dot)throw std::runtime_error("Window initialization failed");
        tray.cbSize=sizeof(tray);tray.hWnd=host;tray.uID=1;tray.uFlags=NIF_TIP|NIF_MESSAGE|NIF_ICON;
        tray.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(1));tray.uCallbackMessage=trayEvent;notify(NIM_ADD);
        hotkey=RegisterHotKey(host,1,MOD_CONTROL|MOD_ALT|MOD_NOREPEAT,'P');
        startUpdateCheck();
        bindYarn(settings.yarnShortcut);
        RAWINPUTDEVICE mouse{1,2,RIDEV_INPUTSINK,host};
        if(!RegisterRawInputDevices(&mouse,1,sizeof(mouse)))throw std::runtime_error("Raw Input initialization failed");
        last=Clock::now();SetTimer(host,1,16,nullptr);
        if(settingsOpen)showPanel();
        MSG msg{};while(GetMessageW(&msg,nullptr,0,0)>0){
            if(preferences&&IsWindowVisible(preferences->hwnd())&&IsDialogMessageW(preferences->hwnd(),&msg))continue;
            if(panel&&IsWindowVisible(panel->hwnd())&&IsDialogMessageW(panel->hwnd(),&msg))continue;
            TranslateMessage(&msg);DispatchMessageW(&msg);
        }
        return int(msg.wParam);
    }
    ~Desktop(){
        if(host){
            KillTimer(host,1);UnregisterHotKey(host,1);
            if(yarnHotkeyId)UnregisterHotKey(host,yarnHotkeyId);
            notify(NIM_DELETE);
        }
        updateThread.request_stop();
        if(updateThread.joinable())updateThread.join();
        preferences.reset();panel.reset();if(dot)DestroyWindow(dot);if(overlay)DestroyWindow(overlay);if(host)DestroyWindow(host);
    }
};
static int launch(int argc,wchar_t** argv){
    std::wstring_view cmd=argc>1?argv[1]:L"";
    if(cmd==L"--render-coat-sheet"){
        if(argc!=3)return 2;
        exportCoats(argv[2]);return 0;
    }
    if(cmd==L"--render-qa-sheet"||cmd==L"--render-ear-sheet"){
        if(argc!=3)return 2;
        exportSheet(argv[2],cmd==L"--render-ear-sheet");return 0;
    }
    if(cmd==L"--verify-audio")return Audio().loadedCount()==14?0:3;
    if(cmd==L"--updated"&&argc==3)finishUpdate(argv[2]);
    HANDLE mutex=CreateMutexW(nullptr,FALSE,L"Local\\CatCursor.Windows.Desktop");
    if(!mutex)return 1;
    if(GetLastError()==ERROR_ALREADY_EXISTS){
        HWND existing=FindWindowW(hostClass,nullptr);
        if(existing)PostMessageW(existing,openSettings,0,0);
        else MessageBoxW(nullptr,L"Cat Cursor 已在运行，请通过托盘退出旧版后再启动。",L"Cat Cursor",MB_OK);
        CloseHandle(mutex);return 0;
    }
    int result=Desktop().run(cmd==L"--settings");CloseHandle(mutex);return result;
}
}
}
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int){
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_STANDARD_CLASSES|ICC_BAR_CLASSES};InitCommonControlsEx(&controls);
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 1;
    int argc=0,result=1;auto argv=CommandLineToArgvW(GetCommandLineW(),&argc);
    try{if(argv)result=cat::launch(argc,argv);}catch(const std::exception& e){if(argc<2||std::wstring_view(argv[1])==L"--settings")MessageBoxA(nullptr,e.what(),"Cat Cursor",MB_ICONERROR);}
    LocalFree(argv);CoUninitialize();return result;
}
