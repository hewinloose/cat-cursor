using System;
using System.ComponentModel;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using System.Windows.Forms;

namespace CatCursor
{
    // A small per-pixel alpha window, never activated, never hit-tested, never on the taskbar.
    sealed class Layer : Form
    {
        [StructLayout(LayoutKind.Sequential, Pack=1)]
        struct Blend { public byte Op, Flags, Alpha, Format; }
        [DllImport("user32.dll", SetLastError=true)]
        static extern bool UpdateLayeredWindow(IntPtr hwnd, IntPtr dst, ref Point location, ref Size size, IntPtr src, ref Point source, int key, ref Blend blend, int flags);
        [DllImport("gdi32.dll")] static extern IntPtr CreateCompatibleDC(IntPtr hdc);
        [DllImport("gdi32.dll")] static extern IntPtr SelectObject(IntPtr hdc, IntPtr obj);
        [DllImport("gdi32.dll")] static extern bool DeleteObject(IntPtr obj);
        [DllImport("gdi32.dll")] static extern bool DeleteDC(IntPtr hdc);
        [DllImport("user32.dll")] static extern IntPtr MonitorFromPoint(Point point, uint flags);
        [DllImport("shcore.dll")] static extern int GetDpiForMonitor(IntPtr monitor, int type, out uint dx, out uint dy);
        public static float Scale(Point p)
        {
            uint x,y;
            return GetDpiForMonitor(MonitorFromPoint(p,2),0,out x,out y)==0 ? x/96f : 1f;
        }
        protected override bool ShowWithoutActivation { get { return true; } }
        protected override CreateParams CreateParams
        {
            get
            {
                var cp = base.CreateParams;
                cp.ExStyle |= 0x80000 | 0x20 | 0x80 | 0x8000000; // layered, transparent, toolwindow, noactivate
                return cp;
            }
        }
        Bitmap bitmap;
        readonly IntPtr dc = CreateCompatibleDC(IntPtr.Zero);
        public Layer()
        {
            FormBorderStyle = FormBorderStyle.None; ShowInTaskbar = false; TopMost = true;
            AutoScaleMode = AutoScaleMode.None; StartPosition = FormStartPosition.Manual;
        }
        public void PaintAt(Point origin, float scale, int width, int height, int anchor, Action<Graphics> draw)
        {
            var size = new Size((int)Math.Ceiling(width*scale),(int)Math.Ceiling(height*scale));
            if (bitmap == null || bitmap.Size != size)
            {
                if (bitmap!=null) bitmap.Dispose();
                bitmap = new Bitmap(size.Width,size.Height,PixelFormat.Format32bppPArgb);
            }
            int y = (int)Math.Round(anchor*scale);
            using (var g=Graphics.FromImage(bitmap))
            {
                g.Clear(Color.Transparent);
                g.TranslateTransform(size.Width/2,y); g.ScaleTransform(scale,scale);
                draw(g);
            }
            var location = new Point(origin.X-size.Width/2,origin.Y-y);
            var source = Point.Empty;
            var blend = new Blend { Alpha=255, Format=1 };
            IntPtr handle = bitmap.GetHbitmap(Color.FromArgb(0));
            IntPtr previous = SelectObject(dc,handle);
            try
            {
                if (!UpdateLayeredWindow(Handle,IntPtr.Zero,ref location,ref size,dc,ref source,0,ref blend,2))
                    throw new Win32Exception(Marshal.GetLastWin32Error());
                if (!Visible) Show();
            }
            finally { SelectObject(dc,previous); DeleteObject(handle); }
        }
        protected override void Dispose(bool disposing)
        {
            if (disposing && !IsDisposed) { if (bitmap!=null) bitmap.Dispose(); DeleteDC(dc); }
            base.Dispose(disposing);
        }
    }

    // Only register the mouse usage. Raw Input leaves normal application messages untouched.
    sealed class Input : NativeWindow, IDisposable
    {
        [StructLayout(LayoutKind.Sequential)]
        struct Device { public ushort Page, Usage; public uint Flags; public IntPtr Target; }
        [DllImport("user32.dll")] static extern bool RegisterRawInputDevices(ref Device device, uint count, uint size);
        [DllImport("user32.dll")] static extern uint GetRawInputData(IntPtr raw, uint command, IntPtr data, ref uint length, uint header);
        [DllImport("user32.dll")] static extern bool RegisterHotKey(IntPtr hwnd,int id,uint mods,uint key);
        [DllImport("user32.dll")] static extern bool UnregisterHotKey(IntPtr hwnd,int id);
        readonly IntPtr buffer = Marshal.AllocHGlobal(128);
        public Action Toggle = delegate {};
        public Action<int,int> Mouse = delegate {};
        public readonly bool Hotkey, Registered;
        public Input()
        {
            CreateHandle(new CreateParams { Caption="CatCursorInput",Parent=new IntPtr(-3) });
            var device = new Device { Page=1,Usage=2,Flags=0x100,Target=Handle };
            Registered = RegisterRawInputDevices(ref device,1,(uint)Marshal.SizeOf(device));
            Hotkey = RegisterHotKey(Handle,1,0x4003,0x50); // Ctrl+Alt+P, no repeat
        }
        protected override void WndProc(ref Message m)
        {
            if (m.Msg==0x312) Toggle();
            if (m.Msg==0xff)
            {
                int header = 8+2*IntPtr.Size;
                uint len=128;
                // RAWMOUSE.usButtonFlags and usButtonData follow the aligned usFlags field.
                uint read = GetRawInputData(m.LParam,0x10000003,buffer,ref len,(uint)header);
                if (read!=uint.MaxValue && read>=header+8 && Marshal.ReadInt32(buffer)==0)
                {
                    int flags=Marshal.ReadInt16(buffer,header+4);
                    if (flags!=0) Mouse(flags,Marshal.ReadInt16(buffer,header+6));
                }
            }
            base.WndProc(ref m);
        }
        public void Dispose()
        {
            if (Hotkey) UnregisterHotKey(Handle,1);
            if (Registered)
            {
                var device = new Device { Page=1,Usage=2,Flags=1 };
                RegisterRawInputDevices(ref device,1,(uint)Marshal.SizeOf(device));
            }
            DestroyHandle(); Marshal.FreeHGlobal(buffer);
        }
    }
}
