using System;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Windows.Forms;
using System.Runtime.InteropServices;

namespace CatCursor
{
    sealed class DesktopApp : ApplicationContext
    {
        readonly Preferences prefs=Preferences.Load();
        readonly Layer cat=new Layer(), dot=new Layer();
        readonly VolumeWatch volume=new VolumeWatch();
        readonly Input input=new Input();
        readonly Sound sound;
        readonly Timer frames=new Timer { Interval=15 }, save=new Timer {Interval=300};
        readonly Stopwatch clock=Stopwatch.StartNew();
        readonly ContextMenuStrip menu=new ContextMenuStrip();
        readonly NotifyIcon tray=new NotifyIcon();
        readonly Icon icon=Icon.ExtractAssociatedIcon(Application.ExecutablePath);
        readonly ToolStripMenuItem pause=new ToolStripMenuItem();
        Companion pet;
        ControlPanel panel;
        double previous, nextVolume;
        bool paused;
        float scale=1;
        Point lastPointer;
        public DesktopApp(bool settings)
        {
            sound=new Sound(prefs);
            Reset();
            input.Toggle=Toggle; input.Mouse=Mouse;
            menu.Items.Add("设置与动作…",null,delegate { Settings(); });
            menu.Items.Add(pause); pause.Click+=delegate { Toggle(); };
            var demo=new ToolStripMenuItem("逗猫");
            foreach (Clip choice in new[]{ Clip.Meow,Clip.Purr,Clip.Spin,Clip.Stretch,Clip.Roll,Clip.Sleep })
            {
                Clip selected=choice;
                demo.DropDownItems.Add(Motion.Names[(int)selected],null,delegate { Play(selected); });
            }
            menu.Items.Add(demo);
            menu.Items.Add(new ToolStripSeparator());
            menu.Items.Add("退出 Cat Cursor",null,delegate { ExitThread(); });
            menu.Opening+=delegate { pet.Release(); };
            tray.Icon=icon; tray.ContextMenuStrip=menu;
            tray.MouseClick+=(s,e)=>{if (e.Button==MouseButtons.Left) Settings();};
            Caption(); tray.Visible=true;
            if (!input.Registered || !input.Hotkey)
                tray.ShowBalloonTip(4500,"Cat Cursor",!input.Registered ? "鼠标事件注册失败，点击和滚轮反应不可用。" : "快捷键已占用，可通过托盘菜单暂停。",ToolTipIcon.Warning);
            save.Tick+=delegate { SaveNow(); };
            frames.Tick+=delegate { Frame(); }; frames.Start();
            if (settings) Settings();
        }
        void Reset() { pet=new Companion(prefs,Cursor.Position) { Sound=sound.Cue }; }
        void Caption()
        {
            pause.Text=(paused ? "继续陪伴" : "暂停陪伴")+(input.Hotkey ? "    Ctrl+Alt+P" : "");
            tray.Text="Cat Cursor  ·  "+(paused ? "已暂停" : "单击设置，右键菜单");
        }
        void Toggle()
        {
            paused=!paused; Caption();
            if (paused) { frames.Stop(); cat.Hide(); dot.Hide(); sound.Stop(); volume.ResetBaseline(); }
            else { Reset(); frames.Start(); }
        }
        void Play(Clip clip) { if (paused) Toggle(); pet.Play(clip); }
        void Settings()
        {
            if (panel==null || panel.IsDisposed)
            {
                panel=new ControlPanel(prefs,delegate {
                    if (!prefs.ReactToVolume) volume.ResetBaseline();
                    sound.Stop(); save.Stop(); save.Start(); dot.Hide();
                },Play,icon);
                panel.Show();
            }
            if (panel.WindowState==FormWindowState.Minimized) panel.WindowState=FormWindowState.Normal;
            panel.Activate();
        }
        void SaveNow()
        {
            save.Stop();
            if (!prefs.Save()) tray.ShowBalloonTip(3500,"Cat Cursor","无法写入设置，本次修改仅在当前运行期间有效。",ToolTipIcon.Warning);
        }
        [DllImport("user32.dll")] static extern IntPtr WindowFromPoint(Point point);
        [DllImport("user32.dll")] static extern IntPtr GetAncestor(IntPtr window, uint flags);
        void Mouse(int buttons,int wheel)
        {
            if (paused) return;
            if ((buttons&2)!=0) pet.Release();
            Point p=Cursor.Position;
            if (menu.Visible || (panel!=null && panel.Visible && GetAncestor(WindowFromPoint(p),2)==panel.Handle)) return;
            if ((buttons&1)!=0) pet.Click(Clip.LeftPaw,p,scale);
            if ((buttons&4)!=0) pet.Click(Clip.RightPaw,p,scale);
            if ((buttons&16)!=0) pet.Click(Clip.BothPaws,p,scale);
            if ((buttons&0xc00)!=0) pet.Scroll(wheel);
        }
        void Frame()
        {
            double now=clock.Elapsed.TotalSeconds, dt=now-previous; previous=now;
            Point p=Cursor.Position;
            float dpi=Layer.Scale(p);
            scale=dpi*prefs.Size/100f*(46f/60f);
            if (prefs.ReactToVolume && now>=nextVolume)
            {
                nextVolume=now+.17;
                if (volume.Changed(now)) pet.VolumeChanged();
            }
            pet.Step(p,scale,dpi,dt,Screen.FromPoint(p).Bounds);
            sound.Update(pet.Current);
            frames.Interval=pet.Current==Clip.Sleep ? 45 : 15;
            var origin=new Point((int)Math.Round(pet.X),(int)Math.Round(pet.Y));
            cat.PaintAt(origin,scale,202,158,126,g=>{
                new CatArt(g,prefs.Coat).Draw(pet.Current,pet.Phase,pet.Yaw,now,false,pet.Sit,pet.Drowsy,pet.Gaze,pet.Lean,pet.VoicePhase);
            });
            if (prefs.Dot==0) dot.Hide();
            else if (!dot.Visible || p!=lastPointer)
            {
                dot.PaintAt(p,dpi,32,32,16,g=>{
                    g.SmoothingMode=SmoothingMode.AntiAlias;
                    if (prefs.Dot==2)
                    {
                        using (var glow=new SolidBrush(Color.FromArgb(35,255,25,39)))
                            for (int r=12;r>4;r-=2) g.FillEllipse(glow,-r,-r,2*r,2*r);
                        g.FillEllipse(Brushes.Red,-4,-4,8,8); g.FillEllipse(Brushes.White,-1.6f,-1.6f,3.2f,3.2f);
                    }
                    else { g.FillEllipse(Brushes.White,-4,-4,8,8); g.FillEllipse(Brushes.Black,-2.6f,-2.6f,5.2f,5.2f); }
                });
            }
            lastPointer=p;
        }
        bool disposed;
        protected override void Dispose(bool disposing)
        {
            if (disposing && !disposed)
            {
                disposed=true;
                if (save.Enabled) SaveNow();
                frames.Dispose(); save.Dispose(); input.Dispose();
                if (panel!=null && !panel.IsDisposed) panel.Close();
                tray.Visible=false; tray.Dispose(); menu.Dispose(); icon.Dispose();
                sound.Dispose(); volume.Dispose(); cat.Dispose(); dot.Dispose();
            }
            base.Dispose(disposing);
        }
    }
    static class Program
    {
        [DllImport("shcore.dll")] static extern int SetProcessDpiAwareness(int value);
        [STAThread]
        static int Main(string[] args)
        {
            SetProcessDpiAwareness(2);
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            if (args.Length==2 && args[0]=="--render-qa-sheet") { Export.Sheet(args[1]); return 0; }
            bool first;
            using (var single=new System.Threading.Mutex(true,@"Local\CatCursor.Windows.Desktop",out first))
            {
                if (!first) { MessageBox.Show("Cat Cursor 已在运行。单击任务栏通知区的猫咪图标打开设置。","Cat Cursor"); return 0; }
                using (var app=new DesktopApp(Array.IndexOf(args,"--settings")>=0)) Application.Run(app);
            }
            return 0;
        }
    }
}
