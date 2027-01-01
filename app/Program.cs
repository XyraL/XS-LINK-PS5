using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Security.Cryptography;
using System.Windows.Forms;

namespace XyraL.LinkApp
{
    static class Program
    {
        public static readonly string Version = Assembly.GetExecutingAssembly().GetName().Version.ToString(2);
        /// <summary>Only the tests set LINK_HOME. They get a folder, ports and a window of their own, and stay on this PC.</summary>
        public static readonly string TestHome = Environment.GetEnvironmentVariable("LINK_HOME");
        public static readonly string Home = TestHome ?? Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "XyraL LINK");
        public static int Port(string name, int normal) => TestHome != null && int.TryParse(Environment.GetEnvironmentVariable(name), out var p) ? p : normal;

        [STAThread]
        static void Main()
        {
            AppDomain.CurrentDomain.AssemblyResolve += (s, e) => { var b = Resource("lib/" + new AssemblyName(e.Name).Name + ".dll"); return b == null ? null : Assembly.Load(b); };
            Run();
        }

        [MethodImpl(MethodImplOptions.NoInlining)]
        static void Run()
        {
            Application.EnableVisualStyles(); Application.SetCompatibleTextRenderingDefault(false);
            Directory.CreateDirectory(Home); Application.Run(new MainForm());
        }

        /// <summary>A file of ours on the disk, for Windows to load. Each version has a folder of its own, as an older one may still run.</summary>
        public static string OnDisk(string name)
        {
            var want = Resource("lib/" + name); string id; using (var h = SHA256.Create()) id = BitConverter.ToString(h.ComputeHash(want), 0, 6).Replace("-", "");
            var dir = Path.Combine(Home, "runtime", id); Directory.CreateDirectory(dir); var file = Path.Combine(dir, name);
            if (!File.Exists(file) || !File.ReadAllBytes(file).SequenceEqual(want)) File.WriteAllBytes(file, want);
            return file;
        }

        public static byte[] Resource(string name)
        {
            using (var s = Assembly.GetExecutingAssembly().GetManifestResourceStream(name))
            {
                if (s == null) return null;
                var m = new MemoryStream(); s.CopyTo(m); return m.ToArray();
            }
        }
    }
}
