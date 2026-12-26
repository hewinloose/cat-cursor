using System;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Windows.Media;

namespace CatCursor
{
    sealed class Sound : IDisposable
    {
        readonly Preferences prefs;
        readonly MediaPlayer shot = new MediaPlayer(), loop = new MediaPlayer();
        readonly string folder = Path.Combine(Preferences.Folder,"Sounds");
        readonly double[] rates = { 1.06,.88,1.04,1.08,.96 };
        int meow, mew;
        string playing;
        bool available;
        public Sound(Preferences p)
        {
            prefs=p;
            try
            {
                Directory.CreateDirectory(folder);
                var assembly=Assembly.GetExecutingAssembly();
                foreach (var file in assembly.GetManifestResourceNames())
                {
                    if (!file.EndsWith(".mp3")) continue;
                    using (var src=assembly.GetManifestResourceStream(file))
                    using (var dest=File.Create(Path.Combine(folder,file))) src.CopyTo(dest);
                }
                loop.MediaEnded += delegate { if (playing!=null) { loop.Position=TimeSpan.Zero; loop.Play(); } };
                available=true;
            }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
        }
        void Start(MediaPlayer player, string name)
        {
            player.Open(new Uri(Path.Combine(folder,name+".mp3")));
            player.Volume = prefs.Volume/100.0;
            player.SpeedRatio = rates[prefs.Coat];
            player.Play();
        }
        public void Cue(string name)
        {
            if (!available || !prefs.Audio || prefs.Volume==0) return;
            if (name=="meow") name += (meow++%4+1).ToString();
            if (name=="mew") name += (mew++%2+1).ToString();
            Start(shot,name);
        }
        public void Update(Clip clip)
        {
            if (!available) return;
            string next = !prefs.Audio || prefs.Volume==0 ? null : clip==Clip.Roll ? "roll" : clip==Clip.Sleep ? "sleep" : null;
            if (next==playing) return;
            loop.Stop(); playing=next;
            if (next!=null) Start(loop,next);
        }
        public void Stop() { shot.Stop(); loop.Stop(); playing=null; }
        public void Dispose() { playing=null; shot.Close(); loop.Close(); }
    }

    // COM vtable order follows mmdeviceapi.h / endpointvolume.h. Only use the read methods.
    [ComImport,Guid("A95664D2-9614-4F35-A746-DE8DB63617E6"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IDevices
    {
        void EnumAudioEndpoints();
        void GetDefaultAudioEndpoint(int flow,int role,out IDevice device);
    }
    [ComImport,Guid("D666063F-1587-4E43-81F1-B948E807363F"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IDevice
    {
        void Activate(ref Guid id,int context,IntPtr args,[MarshalAs(UnmanagedType.Interface)] out IVolume volume);
    }
    [ComImport,Guid("5CDF2C82-841E-4546-9722-0CF74078229A"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IVolume
    {
        void RegisterControlChangeNotify(); void UnregisterControlChangeNotify(); void GetChannelCount();
        void SetMasterVolumeLevel(); void SetMasterVolumeLevelScalar(); void GetMasterVolumeLevel();
        void GetMasterVolumeLevelScalar(out float level);
        void SetChannelVolumeLevel(); void SetChannelVolumeLevelScalar(); void GetChannelVolumeLevel();
        void GetChannelVolumeLevelScalar(); void SetMute(); void GetMute(out int muted);
    }
    sealed class VolumeWatch : IDisposable
    {
        IDevices devices;
        IVolume volume;
        double refresh;
        int previous=-1;
        public void ResetBaseline() { previous=-1; }
        public bool Changed(double now)
        {
            if (volume==null && now<refresh) return false;
            try
            {
                if (now>=refresh)
                {
                    refresh = now+4;
                    if (volume!=null) { Marshal.ReleaseComObject(volume); volume=null; }
                    if (devices==null) devices=(IDevices)Activator.CreateInstance(Type.GetTypeFromCLSID(new Guid("BCDE0395-E52F-467C-8E3D-C4579291692E")));
                    IDevice device;
                    devices.GetDefaultAudioEndpoint(0,0,out device);
                    var id = typeof(IVolume).GUID;
                    try { device.Activate(ref id,23,IntPtr.Zero,out volume); }
                    finally { Marshal.ReleaseComObject(device); }
                }
                float value; int muted;
                volume.GetMasterVolumeLevelScalar(out value); volume.GetMute(out muted);
                int current=(int)Math.Round(value*1000) + (muted!=0 ? 2000 : 0);
                bool changed=previous>=0 && previous!=current;
                previous=current; return changed;
            }
            catch (COMException) { previous=-1; Dispose(); return false; }
        }
        public void Dispose()
        {
            if (volume!=null) Marshal.ReleaseComObject(volume);
            if (devices!=null) Marshal.ReleaseComObject(devices);
            volume=null; devices=null;
        }
    }
}
