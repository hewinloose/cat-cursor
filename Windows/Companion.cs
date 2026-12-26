using System;
using System.Drawing;
using System.IO;
using System.Xml.Serialization;

namespace CatCursor
{
    enum Clip { Idle, Walk, Run, Sit, Loading, LieDown, Sleep, WakeUp, LeftPaw, RightPaw, BothPaws, Drag, Spin, Purr, Stretch, Meow, Roll }

    public class Preferences
    {
        public int Coat = 0, Size = 100, Dot = 1, Volume = 65;
        public bool Companion, Audio = true, Shake = true, Wheel = true, ReactToVolume = true, Rest = true;
        public static readonly string Folder = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "CatCursor");
        static readonly string FileName = Path.Combine(Folder, "settings.xml");
        public static Preferences Load()
        {
            try
            {
                using (var input = File.OpenRead(FileName))
                {
                    var p = (Preferences)new XmlSerializer(typeof(Preferences)).Deserialize(input);
                    if (p == null) return new Preferences();
                    p.Coat = Math.Max(0, Math.Min(4, p.Coat));
                    p.Size = Math.Max(60, Math.Min(160, p.Size));
                    p.Dot = Math.Max(0, Math.Min(2, p.Dot));
                    p.Volume = Math.Max(0, Math.Min(100, p.Volume));
                    return p;
                }
            }
            catch (IOException) { }
            catch (InvalidOperationException) { }
            catch (UnauthorizedAccessException) { }
            return new Preferences();
        }
        public bool Save()
        {
            try
            {
                Directory.CreateDirectory(Folder);
                var temp = FileName + ".new";
                using (var output = File.Create(temp)) new XmlSerializer(typeof(Preferences)).Serialize(output, this);
                if (File.Exists(FileName)) File.Replace(temp, FileName, null);
                else File.Move(temp, FileName);
                return true;
            }
            catch (IOException) { }
            catch (InvalidOperationException) { }
            catch (UnauthorizedAccessException) { }
            return false;
        }
    }

    static class Motion
    {
        public const double Tau = 2 * Math.PI, Perch = -Math.PI / 4;
        public static readonly double[] Duration = { 4, .72, .44, 4, 3.2, 2.1, 3.6, 2.8, .42, .42, .52, .72, 3.6, 2.6, 2.8, 1.1, .64 };
        public static readonly string[] Names = { "待机", "散步", "奔跑", "坐下", "加载中", "趴下", "睡觉", "睡醒", "左爪", "右爪", "双爪", "拖拽", "转晕倒地", "呼噜转身", "伸懒腰", "喵叫", "翻滚" };
        public static double Clamp(double x, double min, double max) { return Math.Max(min, Math.Min(max, x)); }
        public static double Smooth(double a, double b, double x)
        {
            double t = Clamp((x - a) / (b - a), 0, 1);
            return t * t * (3 - 2 * t);
        }
        public static double Delta(double angle) { return Math.IEEERemainder(angle, Tau); }
        public static double Length(double x, double y) { return Math.Sqrt(x * x + y * y); }
    }

    // Screen coordinates are physical pixels. X/Y track the projected ground origin, not the head.
    sealed class Companion
    {
        readonly Preferences prefs;
        Point last, sleepAnchor, pressedAt, turn;
        double idle, age, cooldown, sinceTurn, tease, scrollHold, spinSpeed, rollAngle, speed;
        double dragSpeed, voiceTime = 2;
        public double VoicePhase { get { return voiceTime / Motion.Duration[(int)Clip.Meow]; } }
        int direction, reversals;
        bool held, sprint, manual, rolling;
        Clip? pending;
        double rushTime;
        public double X, Y, Yaw = Motion.Perch, Gaze, Lean, Sit, Drowsy;
        public Clip Current { get; private set; }
        public double Phase { get; private set; }
        public Action<string> Sound = delegate { };
        public Companion(Preferences settings, Point cursor)
        {
            prefs = settings;
            last = sleepAnchor = turn = cursor;
            X = cursor.X; Y = cursor.Y;
        }
        void Change(Clip clip, bool restart = false)
        {
            if (!restart && Current == clip) return;
            if (Current == Clip.Drag && clip != Clip.Drag) Sound("drop");
            Current = clip;
            age = Phase = 0;
            switch (clip)
            {
                case Clip.LeftPaw: case Clip.RightPaw: Sound("pat"); break;
                case Clip.BothPaws: Sound("pats"); break;
                case Clip.Spin: Sound("fall"); break;
                case Clip.Purr: Sound("purr"); break;
                case Clip.Meow: Sound("meow"); break;
                case Clip.WakeUp: Sound("mew"); break;
                case Clip.Drag: dragSpeed = 0; Sound("rub"); break;
            }
        }
        void Interrupt()
        {
            manual = rolling = false;
            pending = null;
            tease = idle = scrollHold = 0;
        }
        public void Play(Clip clip)
        {
            Interrupt();
            held = false;
            manual = true;
            sleepAnchor = last;
            Change(clip, true);
        }
        public void VolumeChanged()
        {
            if (!prefs.ReactToVolume || Current == Clip.Meow || VoicePhase < 1) return;
            if (held || manual || rolling || pending.HasValue || tease > 0)
            {
                // Keep the current interaction alive; layer the vocal expression over its pose.
                voiceTime = 0;
                Sound("meow");
            }
            else Play(Clip.Meow);
        }
        public void Click(Clip paw, Point p, double scale)
        {
            Interrupt();
            if (paw == Clip.LeftPaw) { held = true; pressedAt = p; }
            if (Motion.Length(p.X - X, p.Y - Y) > 85 * scale)
            {
                pending = paw; rushTime = 0; Change(Clip.Run);
            }
            else Change(paw, true);
        }
        public void Release()
        {
            held = false;
            if (!manual && Current == Clip.Drag) Change(Clip.Idle);
        }
        public void Scroll(int delta)
        {
            if (!prefs.Wheel || held || delta == 0) return;
            if (!rolling) { Interrupt(); rollAngle = spinSpeed = 0; Change(Clip.Roll, true); rolling = true; }
            spinSpeed = Motion.Clamp(spinSpeed + Math.Sign(delta) * 1.8, -3.3, 3.3);
            scrollHold = .16;
        }
        // Count reversals only after real travel; tiny tremors and normal turns don't trigger a gesture.
        void Gesture(Point p, double dt, double scale)
        {
            cooldown -= dt; sinceTurn += dt;
            if (!prefs.Shake || cooldown > 0 || held || manual || rolling || pending.HasValue) return;
            if (sinceTurn > .42) { reversals = direction = 0; turn = last; sinceTurn = 0; }
            int dx = p.X - last.X;
            if (Math.Abs(dx) < 2 * scale) return;
            int dir = Math.Sign(dx);
            if (direction == 0) direction = dir;
            double span = Math.Abs(last.X - turn.X) / scale;
            if (dir == direction || span < 12) return;
            direction = dir; turn = last;
            double rate = span / Math.Max(.03, sinceTurn);
            sinceTurn = 0;
            if (++reversals < 3) return;
            if (span > 125 && rate > 1050) { Play(Clip.Spin); cooldown = 4; }
            else if (span < 95) { Play(Clip.Purr); cooldown = 3; }
            else tease = .32;
            if (manual) reversals = 0;
        }
        public void Step(Point p, double scale, double dpi, double dt, Rectangle screen)
        {
            dt = Motion.Clamp(dt, .001, .08);
            voiceTime += dt;
            bool asleep = Current == Clip.Sleep || Current == Clip.LieDown;
            if (asleep && Motion.Length(p.X - sleepAnchor.X, p.Y - sleepAnchor.Y) < 8.5 * dpi) p = sleepAnchor;
            double travel = Motion.Length(p.X - last.X, p.Y - last.Y) / dpi;
            if (Current == Clip.Drag && held && !manual)
            {
                dragSpeed += (travel / dt - dragSpeed) * (1 - Math.Exp(-14 * dt));
                age += dt * (travel > .35 ? Motion.Clamp(dragSpeed / 260, .75, 2) : .18);
            }
            else age += dt;
            idle = travel > 0 ? 0 : idle + dt;
            if (asleep && (travel > 0 || (!manual && !prefs.Rest)))
            {
                manual = false; Change(Clip.WakeUp);
            }
            Gesture(p, dt, dpi);
            last = p;
            if (held && Motion.Length(p.X - pressedAt.X, p.Y - pressedAt.Y) > 6 * scale && Current != Clip.Drag)
            {
                Interrupt(); Change(Clip.Drag);
            }
            if (rolling)
            {
                scrollHold -= dt;
                if (scrollHold > 0) rollAngle += spinSpeed * dt;
                else
                {
                    if (scrollHold + dt > 0) rollAngle = Math.IEEERemainder(rollAngle, 1);
                    spinSpeed += (-150 * rollAngle - 21 * spinSpeed) * dt;
                    rollAngle += spinSpeed * dt;
                    if (scrollHold < -.52 || !prefs.Wheel) { rolling = false; Change(Clip.Idle); }
                }
            }
            double dx = p.X - X, dy = p.Y - Y;
            double distance = Motion.Length(dx, dy) / scale;
            bool resting = idle > .28 && !pending.HasValue && !held;
            double goal = resting ? Motion.Perch : Yaw;
            if (!resting && distance > 38) goal = Math.Atan2(dx, dy / .55);
            if (Current == Clip.Meow) goal = -.19;
            double turnBy = Motion.Delta(goal - Yaw) * (1 - Math.Exp(-dt * (resting ? 6 : 16)));
            Yaw = Motion.Delta(Yaw + turnBy);
            Lean += (Motion.Clamp(turnBy / dt * .018, -.26, .26) - Lean) * (1 - Math.Exp(-dt * 10));
            Gaze += (Motion.Clamp(dx / (100 * scale), -.8, .8) * (tease > 0 ? 1.5 : .22) - Gaze) * (1 - Math.Exp(-dt * 12));
            double reach = held && Current == Clip.Drag ? 44 : 33;
            double tx = p.X + scale * ((prefs.Companion ? 45 : 0) - reach * Math.Sin(Yaw));
            double ty = p.Y + scale * ((prefs.Companion ? 32 : 0) - reach * .375 * Math.Cos(Yaw));
            tx = Motion.Clamp(tx, screen.Left + 31 * scale, screen.Right - 31 * scale);
            ty = Motion.Clamp(ty, screen.Top + 82 * scale, screen.Bottom - 16 * scale);
            if (!prefs.Shake) tease = 0;
            if (tease > 0 && idle >= tease) { tease = 0; pending = Clip.BothPaws; rushTime = 0; }
            double gain = pending.HasValue ? 24 : Current == Clip.Drag ? 32 : resting ? 10 : 8;
            double k = tease > 0 ? 0 : 1 - Math.Exp(-dt * gain);
            double gap = Motion.Length(tx - X, ty - Y) / scale;
            X += (tx - X) * k; Y += (ty - Y) * k;
            speed += (gap * k / dt - speed) * (1 - Math.Exp(-dt * 13));
            sprint = speed > (sprint ? 290 : 470);
            if (pending.HasValue && (gap < 18 || (rushTime += dt) > .32))
            {
                Change(pending.Value, true); pending = null;
            }
            bool action = manual || Current == Clip.WakeUp || (Current >= Clip.LeftPaw && Current <= Clip.BothPaws);
            bool locked = (action && age < Motion.Duration[(int)Current]) || rolling || (held && Current == Clip.Drag) || pending.HasValue;
            if (Current == Clip.Sleep && (prefs.Rest || manual)) locked = true;
            if (Current == Clip.LieDown && age >= Motion.Duration[(int)Clip.LieDown]) { Change(Clip.Sleep); locked = true; }
            else if (Current == Clip.LieDown) locked = true;
            if (!locked)
            {
                if (manual) { manual = false; idle = 0; }
                if (tease > 0) Change(Clip.Idle);
                else if (speed > 19 && idle < .95) Change(sprint ? Clip.Run : Clip.Walk);
                else if (prefs.Rest && idle >= 3.6 && !held) { sleepAnchor = p; Change(Clip.LieDown); }
                else if (prefs.Rest && idle >= 1 && !held) Change(Clip.Sit);
                else Change(Clip.Idle);
            }
            double sitGoal = Current == Clip.Sit || Current == Clip.Loading ? 1 : 0;
            Sit += (sitGoal - Sit) * (1 - Math.Exp(-dt * 11));
            Drowsy = !manual && Current == Clip.Sit ? Motion.Smooth(2.35, 2.75, idle) : 0;
            Phase = rolling ? rollAngle - Math.Floor(rollAngle) : (age / Motion.Duration[(int)Current]) % 1;
        }
    }
}
