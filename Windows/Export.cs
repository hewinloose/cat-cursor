using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;

namespace CatCursor
{
    static class Export
    {
        public static void Sheet(string path)
        {
            using (var image = new Bitmap(1080, 600))
            using (var g = Graphics.FromImage(image))
            using (var font = new Font("Microsoft YaHei UI", 14, FontStyle.Bold, GraphicsUnit.Pixel))
            using (var center = new StringFormat { Alignment=StringAlignment.Center })
            {
                g.Clear(Color.FromArgb(229,228,223));
                for (int i=0;i<18;i++)
                {
                    int x=i%6*180, y=i/6*200;
                    g.FillRectangle(Brushes.WhiteSmoke,x+4,y+4,172,192);
                    var state = g.Save();
                    g.TranslateTransform(x+90, y+138); g.ScaleTransform(1.19f,1.19f);
                    new CatArt(g,i%5).Draw(i==17 ? Clip.Idle : (Clip)i,i==12 ? .63 : .39,Motion.Perch,.8,i==17);
                    g.Restore(state);
                    g.DrawString(i==17 ? "骨架" : Motion.Names[i],font,Brushes.Black,x+90,y+161,center);
                }
                image.Save(path,ImageFormat.Png);
            }
        }
        public static void IconFile(string path)
        {
            using (var image = new Bitmap(256,256))
            using (var g = Graphics.FromImage(image))
            using (var png = new MemoryStream())
            using (var writer = new BinaryWriter(File.Create(path)))
            {
                g.TranslateTransform(128,315); g.ScaleTransform(5.1f,5.1f);
                new CatArt(g,0).Draw(Clip.Idle,0,0,0);
                image.Save(png,ImageFormat.Png);
                writer.Write((short)0); writer.Write((short)1); writer.Write((short)1);
                writer.Write(0); writer.Write((short)1); writer.Write((short)32);
                writer.Write((int)png.Length); writer.Write(22); writer.Write(png.ToArray());
            }
        }
#if EXPORT_ICON
        static void Main(string[] args) { IconFile(args[0]); if (args.Length>1) Sheet(args[1]); }
#endif
    }
}
