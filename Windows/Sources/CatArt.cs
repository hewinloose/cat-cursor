using System;
using System.Drawing;
using System.Drawing.Drawing2D;

namespace CatCursor
{
    // Rig coordinates: Y up, Z forward. Project to the same 22-degree camera as the Swift version.
    sealed class CatArt
    {
        public static readonly string[] Coats = { "黑猫", "橘猫", "礼服", "雪白", "虎斑" };
        static readonly int[] Fur = { 0x050505, 0xEE8E35, 0x101116, 0xF7F5F0, 0x888D96 };
        static readonly int[] Iris = { 0xEAB73C, 0xFFF3D6, 0xEAB73C, 0x3685B9, 0xFAF6E6 };
        static readonly int[] Rim = { 0x414141, 0xB4520F, 0x4D505C, 0xCBC7BE, 0x5E636C };
        static readonly int[] Lid = { 0xEAB73C, 0x4A1F06, 0xEAB73C, 0x3D3A35, 0x2A2D33 };
        static Color RGB(int rgb) { return Color.FromArgb(rgb | unchecked((int)0xff000000)); }
        static readonly Color Gold = RGB(0xFFBE35), Ink = RGB(0x17171B);
        readonly Graphics g;
        readonly int coat;
        readonly Color fur, rim, eye, lid, edge;
        readonly bool striped;
        readonly PointF[] feet = new PointF[4], knees = new PointF[4], roots = new PointF[4], tail = new PointF[13];
        PointF hip, chest, head;
        double yaw, face, tilt, lie, sit, stretch, paw, q, time, drowsy, blink, spin, mouth;
        Clip clip;
        bool outline;
        const double Tau = Motion.Tau;
        static double Sin(double x) { return Math.Sin(x * Tau); }
        static double Cos(double x) { return Math.Cos(x * Tau); }
        static double S(double a, double b, double x) { return Motion.Smooth(a, b, x); }
        static PointF P(double x, double y) { return new PointF((float)x, (float)y); }
        static PointF Mix(PointF a, PointF b, double t) { return P(a.X + t * (b.X - a.X), a.Y + t * (b.Y - a.Y)); }
        PointF Project(double x, double y, double z)
        {
            return P(x * Math.Cos(yaw) + z * Math.Sin(yaw), .374607 * (z * Math.Cos(yaw) - x * Math.Sin(yaw)) - .927184 * y);
        }
        public CatArt(Graphics graphics, int palette)
        {
            g = graphics; coat = palette;
            fur = RGB(Fur[coat]); rim = RGB(Rim[coat]); eye = RGB(Iris[coat]); lid = RGB(Lid[coat]);
            edge = RGB(coat == 3 ? 0xD2CFC9 : 0xFAFAF7); striped = coat == 1 || coat == 4;
        }
        void Oval(Color color, PointF center, double rx, double ry)
        {
            using (var brush = new SolidBrush(color))
                g.FillEllipse(brush, (float)(center.X - rx), (float)(center.Y - ry), (float)(rx * 2), (float)(ry * 2));
        }
        void Stroke(Color color, double w, params PointF[] points)
        {
            using (var pen = new Pen(color, (float)w) { StartCap = LineCap.Round, EndCap = LineCap.Round, LineJoin = LineJoin.Round })
            {
                if (points.Length == 2) g.DrawLine(pen, points[0], points[1]);
                else g.DrawCurve(pen, points, .45f);
            }
        }
        void Text(string text, double x, double y, double size, Color color, double angle)
        {
            var state = g.Save();
            g.TranslateTransform((float)x, (float)y); g.RotateTransform((float)angle);
            using (var path = new GraphicsPath())
            using (var pen = new Pen(Color.White, 3) { LineJoin = LineJoin.Round })
            using (var brush = new SolidBrush(color))
            {
                path.AddString(text, FontFamily.GenericSansSerif, (int)FontStyle.Bold, (float)size, PointF.Empty, StringFormat.GenericTypographic);
                g.DrawPath(pen, path); g.FillPath(brush, path);
            }
            g.Restore(state);
        }
        bool Striking(int i)
        {
            return i < 2 && (clip == Clip.BothPaws || (i == 0 && clip == Clip.LeftPaw) || (i == 1 && clip == Clip.RightPaw));
        }
        void Pose(double heading, double gaze, double lean)
        {
            bool run = clip == Clip.Run, gait = run || clip == Clip.Walk;
            spin = clip == Clip.Spin ? S(.35, .48, q) * S(.99, .78, q) : 0;
            lie = clip == Clip.Sleep ? 1 : clip == Clip.LieDown ? S(.08, .83, q) : clip == Clip.WakeUp ? S(.36, 0, q) : spin;
            if (clip == Clip.LieDown) sit = 1 - lie;
            stretch = clip == Clip.Stretch ? S(0, .32, q) * S(1, .65, q) : clip == Clip.WakeUp ? S(.24, .46, q) * S(.93, .67, q) : clip == Clip.Drag ? .84 + .1 * Sin(q) : 0;
            paw = S(.03, .32, q) * S(.84, .43, q);
            mouth = clip == Clip.Meow ? S(.04, .2, q) * S(.83, .6, q) : 0;
            yaw = heading + (clip == Clip.Spin ? 3 * Tau * S(0, .48, q) : clip == Clip.Purr ? Tau * S(.13, .87, q) : 0);
            double sway = Sin(time * .45), bob = run ? 4 * Cos(2*q) : gait ? 1.6 * Cos(2*q) : 1.05 * sway;
            double ripple = clip == Clip.Purr ? 1.3 * Sin(17*q) : 0;
            double pelvisY = 28 - sit*14 - lie*16 + bob*.7 + stretch*6;
            double chestY = 29.5 + sit*3 - lie*17 + bob - stretch*17;
            double headY = 49 + 9*sit - 34*lie + bob - 22*stretch - 4*drowsy + 3*mouth;
            double headZ = 22 - 11*sit + 9*stretch + (run ? 5 + 4*Cos(q-.36) : 0);
            double torsoShift = run ? 4*Cos(q-.36) : 0;
            hip = Project(6*lie, pelvisY, -16.5 + 10*sit - torsoShift);
            chest = Project(lean * 10, chestY, 14 - 10*sit - 9*lie + torsoShift);
            head = Project(lean * 22 + ripple + 3*lie, headY, headZ);
            face = yaw + .46*sit + .86*lie + gaze + .08*sway + (clip == Clip.WakeUp ? .34*Sin(7*q)*stretch : 0);
            tilt = -9*sit - 13*lie + 3*sway + 43*lean + 55*spin + (clip == Clip.Purr ? 12*Sin(2*q) : 0);
            blink = (1 - lie) * (1 - drowsy*.76) * (1 - S(.037, .008, Math.Abs((time/3.6)%1-.65)));
            for (int i = 0; i < 4; i++)
            {
                bool front = i < 2;
                int side = i%2 == 0 ? 1 : -1;
                double offset = run ? (front ? (side > 0 ? .51 : .43) : (side > 0 ? 0 : .07)) : (front ? .25 : 0) + (side < 0 ? .5 : 0);
                double phase = (q + 1 - offset) % 1;
                double duty = run ? .27 : .62;
                double swing = Math.Max(0, (phase - duty) / (1 - duty));
                double stride = gait ? (run ? 100 : 40) * duty * (phase < duty ? .5 - phase/duty : S(0, 1, swing) - .5) : 0;
                double lift = gait ? (run ? 13 : 10)*Math.Sin(Math.PI*swing) : 0;
                double z = front ? 18 + 24*stretch : -17 + 24*sit + 15*lie;
                if (Striking(i)) { z += 22*paw; lift += 21*S(0, .21, q)*S(.4, .22, q); }
                feet[i] = Project(side*(front ? 8 : 10 + 5*sit), 4 + lift, z + stride);
                roots[i] = Project(side*8, front ? chestY : pelvisY, front ? 13 - 9*sit : -16 + 10*sit);
                PointF mid = Mix(roots[i], feet[i], .56);
                knees[i] = P(mid.X + Math.Sin(yaw)*(front ? -1 : 1)*(4 + lift*.46), mid.Y - lift*.37);
            }
            tail[0] = hip;
            double down = Math.Max(sit, lie);
            // Lower the raised tail behind the body as it turns towards the camera.
            // Otherwise the foreshortened tail projects straight through the ear gap.
            double curl = run ? 0 : S(.78, .98, Math.Cos(yaw)) * (1-down);
            for (int i = 1; i <= 12; i++)
            {
                double u = i / 12.0;
                double arch = run ? 18*u + 4*Sin(q+u)*u : 51*u + 2.5*Sin(u*.5);
                double wave = (6*Sin(time*.51-u*.45) + 2*Sin(q))*u*u;
                arch -= curl * 40*u;
                double y = (pelvisY + arch)*(1-down) + down*(4 + (pelvisY-4)*Math.Exp(-6*u) + 1.7*Sin(u + time*.35));
                double z = -16 - (run ? 48*u : 20*Math.Sin(2.55*u));
                tail[i] = Project(wave + down*29*(1-Math.Cos(2.65*u))*.5, y, z*(1-down) + down*(-7 - 28*Math.Sin(2.75*u)));
            }
            if (clip == Clip.Roll)
            {
                hip = Project(0,37,-9); chest = Project(0,28,3); head = Project(0,22,14);
                face = yaw + .4; tilt = -12; blink = 0;
                for (int i=0;i<4;i++)
                {
                    roots[i] = hip;
                    feet[i] = knees[i] = Project(i%2==0 ? 9 : -9,28,9);
                }
                for (int i=0;i<=12;i++) tail[i]=Project(0,34+14*Cos(i/16.0),-4+16*Sin(i/16.0));
            }
        }
        Color BodyColor { get { return outline ? edge : fur; } }
        double Pad { get { return outline ? 5.8 : 0; } }
        void Tail()
        {
            for (int i = 1; i <= 12; i++)
            {
                double w = 9 - .45*i;
                Stroke(BodyColor, w + Pad, tail[i-1], tail[i]);
                if (!outline && striped && i%3 == 0) Stroke(rim, w+.15, Mix(tail[i-1], tail[i], .55), tail[i]);
            }
        }
        void Leg(int i)
        {
            double r = i < 2 ? 11 : 14;
            Stroke(BodyColor, r + Pad, roots[i], knees[i], feet[i]);
            if (!outline && coat == 2) Stroke(Color.WhiteSmoke, r-1, Mix(knees[i], feet[i], .78), feet[i]);
            if (!outline && (Striking(i) || stretch > .2)) Stroke(rim, 1.1, P(feet[i].X-3,feet[i].Y+3), P(feet[i].X,feet[i].Y+4));
        }
        void Body()
        {
            Stroke(BodyColor, 29 + Pad + sit*3, hip, chest);
            Stroke(BodyColor, 23 + Pad, chest, head);
            if (outline) return;
            if (coat == 2 && Math.Cos(yaw) > 0) Stroke(Color.WhiteSmoke, 13, Mix(chest, head, .6), P(chest.X, chest.Y+5));
            if (striped)
            {
                for (int i = 0; i < 3; i++)
                {
                    PointF p = Mix(hip, chest, .13 + .28*i);
                    double side = Math.Sign(Math.Sin(yaw));
                    Stroke(rim, 2.8, P(p.X, p.Y-13), P(p.X-side*4, p.Y-8), P(p.X-side*5, p.Y-.6));
                }
            }
        }
        // Project a stack of ear cross-sections in head space, as in CatRigSolver.earSlice.
        // Only the last slice joins the skull. Including the whole skull in the ear
        // hull would draw a straight tangent from each tip across the forehead.
        const int Directions = 64;
        static readonly PointF[] normals = UnitCircle();
        static PointF[] UnitCircle()
        {
            var points = new PointF[Directions];
            for (int i=0; i<Directions; i++) points[i]=P(Cos((double)i/Directions),Sin((double)i/Directions));
            return points;
        }
        static double EarCurve(double depth, double radius, double power)
        {
            return 1 + radius * Math.Pow(1 - Math.Pow(1 - depth/34, power), .86);
        }
        struct Slice
        {
            public double X,Y,XX,XY,YY;
            public void AddAxis(double x,double y) { XX+=x*x; XY+=x*y; YY+=y*y; }
        }
        readonly PointF[][] contours = {new PointF[Directions], new PointF[Directions],
                                       new PointF[Directions], new PointF[Directions]};
        double skullWidth, skullHeight;
        void ProjectEars()
        {
            const double size=.8, up=.927184, depth=.374607, deg=Math.PI/180;
            double c=Math.Cos(face), s=Math.Sin(face);
            skullWidth = size * Motion.Length(26*c,21.5*s);
            skullHeight = size * Motion.Length(20*up,depth*Motion.Length(26*s,21.5*c));
            var slices = new Slice[9];
            var skull = new Slice { XX=skullWidth*skullWidth, YY=skullHeight*skullHeight };
            for (int ear=0;ear<2;ear++)
            {
                int side=ear*2-1;
                double pitch=8*lie+12*stretch, splay=5*lie+6*stretch;
                if (clip==Clip.Run) { pitch=18+7*Cos(q-.62); splay=6; }
                if (clip==Clip.Walk) pitch=5+3*Cos(2*q-.45);
                if (clip==Clip.Idle && side==1)
                {
                    double twitch=S(.022,0,Math.Abs(q-.545))+.7*S(.022,0,Math.Abs(q-.6));
                    pitch+=14*twitch; splay+=24*twitch;
                }
                if (clip==Clip.Sit && side==-1)
                {
                    double twitch=S(.025,0,Math.Abs(q-.7));
                    pitch+=12*twitch; splay+=22*twitch;
                }
                for (int j=0;j<slices.Length;j++)
                {
                    double u=(double)j/(slices.Length-1), d=25*(.4*u+.6*u*u);
                    double outer=EarCurve(d,10.4,1.9), inner=EarCurve(d,12.5,1.6);
                    double k=S(34,10,d)*deg, a=-pitch*k, b=-side*splay*k;
                    double ca=Math.Cos(a), sa=Math.Sin(a), cb=Math.Cos(b), sb=Math.Sin(b);
                    double x=side*(.5+(outer-inner)*.5), y=28-d, z=-.5+.06*d;
                    double v=y*ca-z*sa;
                    z=-2+y*sa+z*ca; y=13+x*sb+v*cb; x=side*15+x*cb-v*sb;
                    var slice=new Slice { X=size*(x*c+z*s), Y=size*(depth*(z*c-x*s)-up*y) };
                    // Project the three semi-axes of the oriented ellipsoid into its 2D covariance.
                    double w=size*(outer+inner)*.5, h=size*(1+.03*d), t=size*EarCurve(d,9.5,1.5);
                    double vy=depth*s*sb-up*cb, vz=depth*c;
                    slice.AddAxis(w*c*cb,w*(-depth*s*cb-up*sb));
                    slice.AddAxis(h*(-c*sb*ca+s*sa),h*(vy*ca+vz*sa));
                    slice.AddAxis(t*(c*sb*sa+s*ca),t*(-vy*sa+vz*ca));
                    slices[j]=slice;
                }
                for (int i=0;i<Directions;i++)
                {
                    double nx=normals[i].X, ny=normals[i].Y, best=double.NegativeInfinity;
                    double skullRadius=Math.Sqrt(skull.XX*nx*nx+skull.YY*ny*ny);
                    PointF root=P(skull.XX*nx/skullRadius,skull.YY*ny/skullRadius);
                    for (int j=0;j<slices.Length;j++)
                    {
                        var slice=slices[j];
                        double dx=slice.XX*nx+slice.XY*ny, dy=slice.XY*nx+slice.YY*ny;
                        double radius=Math.Sqrt(nx*dx+ny*dy), support=slice.X*nx+slice.Y*ny+radius;
                        if (j==slices.Length-1 && support>skullRadius)
                            root=P(slice.X+dx/radius,slice.Y+dy/radius);
                        if (support<=best) continue;
                        best=support;
                        contours[ear][i]=P(slice.X+dx/radius,slice.Y+dy/radius);
                    }
                    contours[ear+2][i]=root;
                }
            }
        }
        public void DrawIcon()
        {
            g.SmoothingMode=SmoothingMode.AntiAlias;
            blink=1; ProjectEars();
            outline=true; Head(); outline=false; Head();
        }
        void Head()
        {
            var state = g.Save(); g.TranslateTransform(head.X, head.Y); g.RotateTransform((float)tilt);
            double look = Math.Sin(face);
            using (var brush = new SolidBrush(BodyColor))
            using (var pen = new Pen(edge,5.8f) { LineJoin=LineJoin.Round })
                foreach (var contour in contours)
                {
                    if (outline) g.DrawPolygon(pen,contour);
                    g.FillPolygon(brush,contour);
                }
            g.ScaleTransform((float)(skullWidth/20.8),(float)(skullHeight/17.6));
            if (!outline)
            {
                Stroke(rim, 1, P(-12,13.6), P(-5,16.7), P(3,17.2), P(10,15.1));
                if (striped)
                    for (int i = -1; i <= 1; i++) Stroke(rim, 2.5, P(i*5+look*6,-14), P(i*4+look*10,-8+2*(1-Math.Abs(i))));
                if (coat == 2 && Math.Cos(face) > .25) Oval(Color.WhiteSmoke, P(look*11,12), 5.5, 4.2);
                for (int side = -1; side <= 1; side += 2)
                {
                    double az = face + side*.485, visible = Math.Cos(az);
                    if (visible <= .06) continue;
                    double x = 19.2*Math.Sin(az), y = 1 + 4*visible + 1.6*drowsy;
                    double w = 4.8*Math.Sqrt(visible);
                    if (spin > .18)
                    {
                        Stroke(lid, 1.7, P(x-w,y-3),P(x+w,y+3)); Stroke(lid, 1.7, P(x+w,y-3),P(x-w,y+3));
                    }
                    else if (blink < .3 || clip == Clip.Purr || stretch > .7)
                        Stroke(lid, 1.9, P(x-w,y), P(x,y+(clip == Clip.Purr || stretch > .7 ? -2.4 : 2.2)), P(x+w,y));
                    else
                    {
                        Oval(eye, P(x,y), w, 4.8*blink);
                        Oval(Ink, P(x+.2*look,y+.15), w*.65, 3.3*blink);
                        if (coat == 3) Oval(Color.White, P(x-.7,y-1.3), .9, .9);
                    }
                }
                if (mouth > .05)
                {
                    Oval(RGB(0x93283C), P(14*look,11), 4.6*mouth, 5.4*mouth);
                    Oval(RGB(0xFF8F97), P(14*look,11+mouth*3), 3*mouth, 2*mouth);
                }
                if (clip == Clip.Loading)
                    for (int i=0;i<9;i++)
                    {
                        double a = q*4 + i/9.0;
                        Stroke(Color.FromArgb(45+i*25,coat == 3 ? Ink : Color.White), 1.7, P(4*Cos(a), -7+4*Sin(a)), P(6*Cos(a), -7+6*Sin(a)));
                    }
            }
            g.Restore(state);
        }
        void Effects()
        {
            if (clip == Clip.Sleep)
                for (int i = 0; i < 3; i++)
                {
                    double u = (q+i/3.0)%1;
                    Text("Z", head.X+17+12*u, head.Y-22-32*u, 9+7*u, Ink, -9+12*Sin(u));
                }
            if (clip == Clip.Purr)
                for (int i = 0; i < 3; i++)
                {
                    double u = (2*q+i/3.0)%1;
                    Text("♥", head.X+23*Sin(u+i*.27),head.Y-28-31*u,14+5*u,Gold,-15);
                }
            if (spin > .1)
                for (int i=0;i<4;i++)
                {
                    double a = 4*q+i*.25;
                    Text("★",head.X-7+27*Cos(a),head.Y-40+7*Sin(a),16,Gold,12*Sin(a));
                }
            for (int i=0;i<2;i++) if (Striking(i) && q > .3 && q < .68)
                for (int j=0;j<5;j++)
                {
                    double a = j*.2, r = 8 + (q-.3)*13;
                    Stroke(Gold, 2.5, P(feet[i].X+r*Cos(a),feet[i].Y+r*Sin(a)),P(feet[i].X+(r+4)*Cos(a),feet[i].Y+(r+4)*Sin(a)));
                }
        }
        void Skeleton()
        {
            Stroke(Color.Cyan, 1.9, tail); Stroke(Gold, 2, hip, chest, head);
            for (int i=0;i<4;i++)
            {
                Color c = i < 2 ? Color.DeepPink : Color.LimeGreen;
                Stroke(c, 1.8, roots[i], knees[i], feet[i]);
                Oval(Color.White,knees[i],2,2); Oval(c,feet[i],2.4,2.4);
            }
            Oval(Gold, head, 3, 3); Oval(Color.White, chest, 2.4, 2.4);
        }
        public void Draw(Clip animation, double phase, double angle, double clock, bool bones = false, double sitting = -1, double sleepy = 0, double gaze = 0, double lean = 0, double voicePhase = 1)
        {
            clip = animation; q = phase; time = clock; drowsy = sleepy;
            sit = sitting < 0 ? (clip == Clip.Sit || clip == Clip.Loading ? 1 : 0) : sitting;
            Pose(angle, gaze, lean);
            ProjectEars();
            if (voicePhase < 1) mouth = Math.Max(mouth, S(.04,.2,voicePhase) * S(.83,.6,voicePhase));
            var state = g.Save();
            g.SmoothingMode = SmoothingMode.AntiAlias;
            for (int i=0;i<4;i++) Oval(Color.FromArgb(13,Color.Black),P(0,0), 23+i*3, 5+i*1.7);
            if (clip == Clip.Roll)
            {
                g.TranslateTransform(0,-26); g.RotateTransform((float)(360*q)); g.ScaleTransform(.82f,.72f); g.TranslateTransform(0,35);
            }
            // Silhouette pass first: overlapping joints never get an interior white seam.
            for (int pass=0;pass<2;pass++)
            {
                outline = pass == 0;
                bool front = Math.Cos(yaw) >= 0;
                if (front) Tail();
                Leg(front ? 2 : 0); Leg(front ? 3 : 1);
                Body(); Leg(front ? 0 : 2); Leg(front ? 1 : 3);
                if (!front) Tail();
                Head();
            }
            if (bones) Skeleton();
            Effects();
            g.Restore(state);
            if (mouth > .1) Text("MEOW!", head.X-18, head.Y-49+Sin(q*14), 14 + 4*mouth, Ink, -9);
        }
    }
}
