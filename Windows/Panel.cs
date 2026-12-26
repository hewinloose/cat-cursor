using System;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Windows.Forms;

namespace CatCursor
{
    sealed class ControlPanel : Form
    {
        sealed class Stage : Panel { public Stage() { DoubleBuffered=true; } }
        static readonly Color Paper = Color.FromArgb(248,248,245), Ink = Color.FromArgb(33,33,36), Gold = Color.FromArgb(255,197,67);
        readonly Preferences prefs;
        readonly Action changed;
        readonly Timer timer = new Timer { Interval=32 };
        readonly Stage stage = new Stage { BackColor=Color.FromArgb(232,231,225),Cursor=Cursors.SizeWE };
        readonly TrackBar timeline = new TrackBar { Minimum=0,Maximum=1000,TickStyle=TickStyle.None,AutoSize=false,Height=25 };
        readonly Stopwatch watch = Stopwatch.StartNew();
        double phase, yaw=Motion.Perch, last, clock;
        bool playing=true;
        int drag;
        public ControlPanel(Preferences settings, Action save, Action<Clip> demo, Icon icon)
        {
            prefs=settings; changed=save;
            SuspendLayout();
            Text="Cat Cursor  ·  设置与动作"; Icon=icon;
            StartPosition=FormStartPosition.CenterScreen; FormBorderStyle=FormBorderStyle.FixedSingle; MaximizeBox=false;
            AutoScaleMode=AutoScaleMode.Dpi; AutoScaleDimensions=new SizeF(96,96);
            ClientSize=new Size(662,466); Font=new Font("Microsoft YaHei UI",9f); BackColor=Paper; ForeColor=Ink;
            LabelAt("Cat Cursor",24,15,252,40,18,true);
            LabelAt("桌面伴侣",26,61,200,26,10,true);
            LabelAt("毛色",26,95,60); Pick(CatArt.Coats,prefs.Coat,108,92,194,i=>{ prefs.Coat=i; stage.Invalidate(); changed(); });
            Slider("大小",prefs.Size,60,160,134,i=>prefs.Size=i);
            LabelAt("跟随方式",26,180,80); Pick(new[]{"对准光标","在旁陪伴"},prefs.Companion?1:0,108,177,194,i=>{prefs.Companion=i==1;changed();});
            LabelAt("目标点",26,218,80); Pick(new[]{"关闭","黑白圆点","红色激光"},prefs.Dot,108,215,194,i=>{prefs.Dot=i;changed();});
            LabelAt("声音与互动",26,260,225,26,10,true);
            Slider("音量",prefs.Volume,0,100,296,i=>prefs.Volume=i);
            Check("猫咪音效",prefs.Audio,26,337,b=>{prefs.Audio=b;changed();});
            Check("音量联动",prefs.ReactToVolume,167,337,b=>{prefs.ReactToVolume=b;changed();});
            Check("晃动逗猫",prefs.Shake,26,369,b=>{prefs.Shake=b;changed();});
            Check("滚轮翻滚",prefs.Wheel,167,369,b=>{prefs.Wheel=b;changed();});
            Check("闲置入睡",prefs.Rest,26,401,b=>{prefs.Rest=b;changed();});
            LabelAt("动作预览",338,23,125,26,11,true);
            var bones=Check("显示骨架",false,535,23,b=>stage.Invalidate());
            stage.SetBounds(338,64,298,226); Controls.Add(stage);
            var clips=Pick(Motion.Names,0,338,307,172,i=>{phase=0; timeline.Value=0; stage.Invalidate();});
            var rates=Pick(new[]{"0.25 ×","0.5 ×","1 ×"},2,522,307,114,null);
            var play=ButtonAt("暂停",338,383,80,36,Color.White);
            play.Click+=delegate { playing=!playing; play.Text=playing?"暂停":"播放"; };
            var reset=ButtonAt("归位",426,383,72,36,Color.White);
            reset.Click+=delegate { yaw=Motion.Perch; stage.Invalidate(); };
            var run=ButtonAt("在桌面播放",506,383,130,36,Gold);
            run.Click+=delegate { demo((Clip)clips.SelectedIndex); };
            timeline.SetBounds(332,348,309,28); Controls.Add(timeline);
            timeline.Scroll+=delegate { phase=timeline.Value/1000.0; playing=false; play.Text="播放"; stage.Invalidate(); };
            stage.MouseDown+=(s,e)=>{drag=e.X;stage.Capture=true;};
            stage.MouseMove+=(s,e)=>{ if (stage.Capture) { yaw+=(e.X-drag)*.019; drag=e.X; stage.Invalidate(); } };
            stage.MouseUp+=delegate { stage.Capture=false; };
            stage.Paint+=(s,e)=>{
                var g=e.Graphics;
                float scale=stage.Width/298f;
                g.ScaleTransform(scale,scale);
                g.SmoothingMode=SmoothingMode.AntiAlias;
                using (var pen=new Pen(Color.FromArgb(205,203,195),1))
                {
                    g.DrawEllipse(pen,47,143,204,50);g.DrawEllipse(pen,71,149,156,38);
                }
                g.TranslateTransform(149,168);g.ScaleTransform(1.52f,1.52f);
                new CatArt(g,prefs.Coat).Draw((Clip)clips.SelectedIndex,phase,yaw,clock,bones.Checked);
            };
            LabelAt("左右拖动旋转  ·  拖动进度条定格",338,427,302,24,8,false).ForeColor=Color.DimGray;
            timer.Tick+=delegate {
                double now=watch.Elapsed.TotalSeconds, dt=Math.Min(.08,now-last);last=now;
                if (playing)
                {
                    clock+=dt*Math.Pow(2,rates.SelectedIndex-2);
                    phase=(phase+dt*Math.Pow(2,rates.SelectedIndex-2)/Motion.Duration[clips.SelectedIndex])%1;
                    timeline.Value=(int)(phase*1000);
                    stage.Invalidate();
                }
            };
            ResumeLayout(true);
            timer.Start(); FormClosed+=delegate { timer.Dispose(); };
        }
        Label LabelAt(string caption,int x,int y,int width,int height=22,float size=9,bool bold=false)
        {
            var label=new Label {Text=caption,Font=new Font(Font.FontFamily,size,bold?FontStyle.Bold:FontStyle.Regular),TextAlign=ContentAlignment.MiddleLeft};
            label.SetBounds(x,y,width,height); Controls.Add(label);return label;
        }
        ComboBox Pick(string[] options,int index,int x,int y,int width,Action<int> update)
        {
            var box=new ComboBox {DropDownStyle=ComboBoxStyle.DropDownList,FlatStyle=FlatStyle.Flat,BackColor=Color.White};
            box.Items.AddRange(options);box.SelectedIndex=index; box.SetBounds(x,y,width,28);
            if (update!=null) box.SelectedIndexChanged+=delegate{update(box.SelectedIndex);};
            Controls.Add(box);return box;
        }
        CheckBox Check(string caption,bool value,int x,int y,Action<bool> update)
        {
            var check=new CheckBox {Text=caption,Checked=value,AutoSize=true,Location=new Point(x,y)};
            check.CheckedChanged+=delegate{update(check.Checked);}; Controls.Add(check);return check;
        }
        Button ButtonAt(string caption,int x,int y,int w,int h,Color color)
        {
            var button=new Button {Text=caption,BackColor=color,FlatStyle=FlatStyle.Flat,Cursor=Cursors.Hand};
            button.FlatAppearance.BorderSize=0;button.SetBounds(x,y,w,h);Controls.Add(button);return button;
        }
        void Slider(string caption,int value,int min,int max,int y,Action<int> update)
        {
            LabelAt(caption,26,y,65);var label=LabelAt(value+"%",259,y,52);
            var slider=new TrackBar { Minimum=min,Maximum=max,Value=value,TickStyle=TickStyle.None,AutoSize=false };
            slider.SetBounds(97,y,157,30); Controls.Add(slider);
            slider.Scroll+=delegate {label.Text=slider.Value+"%";update(slider.Value);changed();};
        }
    }
}
