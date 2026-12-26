using System;
using System.Drawing;
using System.Drawing.Imaging;

namespace CatCursor
{
    // Build with CatArt.cs and Companion.cs. Sample the filled silhouette, not the sticker border.
    static class EarProjection
    {
        const int Scale = 6;
        static int failures;
        static void Check(Bitmap image, int degrees, double x, double y)
        {
            // Expected tip centers in rig units, from Swift's neutral earSlice at depth 0,
            // headScale 0.8 and 22 degree elevation. The rounded cap extends another 0.8.
            int px = 180 + (int)Math.Round(x * Scale);
            int top = 0;
            for (; top < image.Height; top++)
            {
                Color c = image.GetPixel(px,top);
                if (c.A > 200 && c.R < 64) break;
            }
            double error = (top-240.0)/Scale - (y-.8);
            if (Math.Abs(error) > 1.25)
            {
                Console.Error.WriteLine("{0} degrees: ear at x={1} is {2:+0.0;-0.0} units off vertically", degrees,x,error);
                failures++;
            }
        }
        static void CheckGap(Bitmap image, int degrees)
        {
            // Scan above the forehead, below the ear tips, for a tail crossing the gap.
            for (int x=168;x<=192;x++)
            for (int y=240-Scale*28;y<=240-Scale*19;y++)
            {
                var pixel=image.GetPixel(x,y);
                if (pixel.A>200 && pixel.R<64)
                {
                    Console.Error.WriteLine("Unexpected silhouette between the ears at {0} degrees",degrees);
                    failures++; return;
                }
            }
        }
        static int Main(string[] args)
        {
            using (var sheet = new Bitmap(5*360,380))
            using (var canvas = Graphics.FromImage(sheet))
            {
                canvas.Clear(Color.FromArgb(227,226,220));
                int[] views={-90,-45,0,45,90,-24,-18,-12,-6,6,12,18,24};
                for (int i=0;i<views.Length;i++)
                using (var image = new Bitmap(360,380))
                {
                    int degrees=views[i];
                    double yaw=degrees*Math.PI/180;
                    using (var g=Graphics.FromImage(image))
                    {
                        double headY=.374607*22*Math.Cos(yaw)-.927184*49;
                        g.TranslateTransform((float)(180-Scale*22*Math.Sin(yaw)),(float)(240-Scale*headY));
                        g.ScaleTransform(Scale,Scale);
                        new CatArt(g,0).Draw(Clip.Idle,0,yaw,0);
                    }
                    int sign=Math.Sign(degrees);
                    if (degrees==0)
                    {
                        Check(image,0,-12.4,-31.16); Check(image,0,12.4,-31.16);
                        CheckGap(image,0);
                    }
                    else if (Math.Abs(degrees)==45) { Check(image,degrees,sign*7.35,-34.23); Check(image,degrees,-sign*10.18,-27.66); }
                    else if (Math.Abs(degrees)==90) Check(image,degrees,-sign*2,-35.06);
                    else CheckGap(image,degrees);
                    if (i<5) canvas.DrawImageUnscaled(image,i*360,0);
                }
                if (args.Length>0) sheet.Save(args[0],ImageFormat.Png);
            }
            Console.WriteLine("Ear projections and frontal silhouette: {0}/17 passed",17-failures);
            return failures==0 ? 0 : 1;
        }
    }
}
