using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

namespace XyraL.LinkApp
{
    /// <summary>The server. It is the same code as the one for Linux, in a DLL, and runs on a thread of its own here.</summary>
    public sealed class Host : IDisposable
    {
        public const int NormalPort = 38600; public static readonly int Port = Program.Port("LINK_PORT", NormalPort);

        [StructLayout(LayoutKind.Sequential)]
        struct Options { [MarshalAs(UnmanagedType.ByValArray, SizeConst = 24)] public byte[] Name; [MarshalAs(UnmanagedType.ByValArray, SizeConst = 32)] public byte[] Password; public int Port, Players, Practice, IsPvp, IsLocal; }
        [StructLayout(LayoutKind.Sequential)]
        struct PlayerNow { public int IsHere, IsPractice, IsLeader, Ping, Level, IsSilent; [MarshalAs(UnmanagedType.ByValArray, SizeConst = 24)] public byte[] Name, Menu, Address; }
        [StructLayout(LayoutKind.Sequential)]
        struct Event { public int Kind, Player, Reason; [MarshalAs(UnmanagedType.ByValArray, SizeConst = 24)] public byte[] Name; [MarshalAs(UnmanagedType.ByValArray, SizeConst = 128)] public byte[] Text; }

        [StructLayout(LayoutKind.Sequential)]
        struct Rule { [MarshalAs(UnmanagedType.ByValArray, SizeConst = 16)] public byte[] Key, Text; public int Value, Least, Most, Normal; }

        const string Dll = "link-host.dll"; const CallingConvention C = CallingConvention.Cdecl;
        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)] static extern IntPtr LoadLibrary(string file);
        [DllImport(Dll, CallingConvention = C)] static extern int link_start(ref Options options);
        [DllImport(Dll, CallingConvention = C)] static extern void link_stop();
        [DllImport(Dll, CallingConvention = C)] static extern void link_step();
        [DllImport(Dll, CallingConvention = C)] static extern int link_next(out Event e);
        [DllImport(Dll, CallingConvention = C)] static extern int link_get(int number, out PlayerNow p);
        [DllImport(Dll, CallingConvention = C)] static extern int link_address(byte[] text);
        [DllImport(Dll, CallingConvention = C)] static extern void link_say(byte[] text);
        [DllImport(Dll, CallingConvention = C)] static extern void link_kick(int number);
        [DllImport(Dll, CallingConvention = C)] static extern void link_ban(int number);
        [DllImport(Dll, CallingConvention = C)] static extern void link_forgive();
        [DllImport(Dll, CallingConvention = C)] static extern int link_bans();
        [DllImport(Dll, CallingConvention = C)] static extern void link_set_pvp(int on);
        [DllImport(Dll, CallingConvention = C)] static extern int link_get_pvp();
        [DllImport(Dll, CallingConvention = C)] static extern void link_set_practice(int count);
        [DllImport(Dll, CallingConvention = C)] static extern int link_get_rule(int rule, out Rule r);
        [DllImport(Dll, CallingConvention = C)] static extern int link_set_rule(byte[] key, byte[] text);
        [DllImport(Dll, CallingConvention = C)] static extern void link_set_admin_password(byte[] password);
        [DllImport(Dll, CallingConvention = C)] static extern void link_command(int command, int player, int number, byte[] text);
        [DllImport(Dll, CallingConvention = C)] static extern void link_open(byte[] router);
        [DllImport(Dll, CallingConvention = C)] static extern int link_get_way(byte[] code);
        [DllImport(Dll, CallingConvention = C)] static extern int link_write_code(byte[] address, byte[] password, byte[] code);
        [DllImport(Dll, CallingConvention = C)] static extern int link_read_code(byte[] code, byte[] address, byte[] password);
        [DllImport(Dll, CallingConvention = C)] static extern int link_make_password(byte[] password);

        // So that Windows wakes the thread on time, also while the window is minimized, and the PC does not fall asleep.
        [DllImport("winmm.dll")] static extern uint timeBeginPeriod(uint ms);
        [DllImport("winmm.dll")] static extern uint timeEndPeriod(uint ms);
        [DllImport("kernel32.dll")] static extern uint SetThreadExecutionState(uint flags);
        [StructLayout(LayoutKind.Sequential)] struct Throttling { public uint Version, Control, State; }
        [DllImport("kernel32.dll")] static extern bool SetProcessInformation(IntPtr process, int what, ref Throttling value, int size);
        [DllImport("kernel32.dll")] static extern IntPtr GetCurrentProcess();

        readonly Action<string, object> _emit; readonly object _lock = new object(); Thread _thread; volatile bool _runs; string _name = ""; int _most, _practice, _count;
        public Host(Action<string, object> emit) { _emit = emit; if (LoadLibrary(Program.OnDisk(Dll)) == IntPtr.Zero) throw new UserError("Windows did not load the server part of LINK (" + Marshal.GetLastWin32Error() + "). Download the program again."); }

        public bool Runs => _runs; public int Players => _runs ? _count : 0;

        /// <summary>The PS5 only takes plain letters, so é becomes e and everything else a question mark.</summary>
        public static byte[] Plain(string text, int room)
        {
            var b = new byte[room]; var n = 0;
            foreach (var c in (text ?? "").Trim().Normalize(NormalizationForm.FormD))
            {
                if (CharUnicodeInfo.GetUnicodeCategory(c) == UnicodeCategory.NonSpacingMark) continue;
                if (n == room - 1) break;
                b[n++] = c >= 32 && c < 127 ? (byte)c : (byte)'?';
            }
            return b;
        }
        static string Text(byte[] b) { var n = Array.IndexOf(b, (byte)0); return Encoding.ASCII.GetString(b, 0, n < 0 ? b.Length : n); }

        static readonly string[] Ways = { "none", "asking", "open", "none", "network", "answer", "refused", "shared" };
        /// <summary>A test never gets to the router of this home.</summary>
        static byte[] Router => Program.TestHome == null ? null : Plain(Environment.GetEnvironmentVariable("LINK_ROUTER") ?? "127.0.0.1:9", 24);

        /// <summary>Asks the router to let friends from anywhere in. They need the friend code.</summary>
        public void Open() { lock (_lock) link_open(Router); }
        public string MakePassword() { var b = new byte[32]; if (link_make_password(b) == 0) throw new UserError("Windows gave no random numbers."); return Text(b); }
        const int CodeRoom = 32;
        /// <summary>The friend code for a server on the internet, or for a tunnel to this one with its port.</summary>
        public string Code(string address, string password) { var b = new byte[CodeRoom]; return link_write_code(Plain(address, 24), Plain(password, 32), b) == 0 ? null : Text(b); }
        public void ReadCode(string code, out string address, out string password)
        {
            byte[] a = new byte[24], p = new byte[32]; if (link_read_code(Plain(code, 40), a, p) == 0) throw new UserError("Something in that friend code is mistyped. Check each letter.");
            address = Text(a); password = Text(p);
        }

        public void Start(string name, string password, int players, int practice, bool pvp)
        {
            var o = new Options { Name = Plain(string.IsNullOrWhiteSpace(name) ? "LINK" : name, 24), Password = Plain(password, 32), Port = Port, Players = players, Practice = practice, IsPvp = pvp ? 1 : 0, IsLocal = Program.TestHome != null ? 1 : 0 };
            int r; lock (_lock) r = link_start(ref o);
            if (r == 1) throw new UserError($"Something else uses port {Port}. Is a LINK server running already, maybe in another window?");
            if (r == 3) return;
            if (r != 0) throw new UserError("The server could not start (" + r + ").");
            _name = Text(o.Name); _most = players; _practice = practice; _count = 0; _runs = true;
            var t = new Throttling { Version = 1, Control = 5, State = 0 }; try { SetProcessInformation(GetCurrentProcess(), 4, ref t, Marshal.SizeOf(t)); } catch (EntryPointNotFoundException) { }
            _thread = new Thread(Loop) { IsBackground = true, Priority = ThreadPriority.AboveNormal, Name = "LINK server" }; _thread.Start();
        }

        void Loop()
        {
            timeBeginPeriod(1); SetThreadExecutionState(0x80000001); var shown = 0;
            try
            {
                while (_runs)
                {
                    List<object> news = null;
                    lock (_lock) { link_step(); while (link_next(out var e) != 0) (news = news ?? new List<object>()).Add(new { kind = e.Kind, player = e.Player, reason = e.Reason, name = Text(e.Name), text = Text(e.Text) }); }
                    if (news != null) _emit("news", news);
                    if (news != null || Environment.TickCount - shown > 1000) { shown = Environment.TickCount; _emit("server", Now()); }
                    Thread.Sleep(5);
                }
            }
            finally { SetThreadExecutionState(0x80000000); timeEndPeriod(1); }
        }

        public object Now()
        {
            lock (_lock)
            {
                var b = new byte[24]; var address = Program.TestHome != null ? "127.0.0.1" : link_address(b) != 0 ? Text(b) : null;
                if (address != null && address.EndsWith(":" + NormalPort)) address = address.Substring(0, address.IndexOf(':'));
                if (!_runs) return new { runs = false, address, bans = link_bans() };
                var all = new List<object>(); var real = 0; for (int i = 0; i < 32; i++) if (link_get(i, out var p) != 0) { real += p.IsPractice == 0 ? 1 : 0; all.Add(new { n = i, name = Text(p.Name), menu = Text(p.Menu), address = Text(p.Address), ping = p.Ping, practice = p.IsPractice != 0, leader = p.IsLeader != 0, admin = p.Level > 0, silent = p.IsSilent != 0 }); }
                var c = new byte[CodeRoom]; var way = Ways[link_get_way(c)]; _count = real; return new { runs = true, name = _name, address, way, code = Text(c), players = all, most = _most, practice = _practice, pvp = link_get_pvp() != 0, rules = Rules(), bans = link_bans() };
            }
        }

        public void Stop()
        {
            if (!_runs) return; _runs = false; _thread.Join(3000); lock (_lock) link_stop(); _emit("server", Now());
            var c = new byte[CodeRoom]; for (int i = 0; i < 200; i++) { lock (_lock) { if (link_get_way(c) != 3) break; link_step(); } Thread.Sleep(10); } // the router closes its door again
        }
        public void Say(string text) { lock (_lock) link_say(Plain(text, 128)); }
        public void Kick(int n) { lock (_lock) link_kick(n); }
        public void Ban(int n) { lock (_lock) link_ban(n); }
        public void Forgive() { lock (_lock) link_forgive(); _emit("server", Now()); }
        public void Pvp(bool on) { lock (_lock) link_set_pvp(on ? 1 : 0); }

        static Dictionary<string, int> Rules() { var all = new Dictionary<string, int>(); for (int i = 0; link_get_rule(i, out var r) != 0; i++) all[Text(r.Key)] = r.Value; return all; }
        /// <summary>What counts for everybody, by the names that the server has for it. Those it doesn't know are left out.</summary>
        public void Set(IDictionary<string, int> rules) { lock (_lock) foreach (var r in rules) link_set_rule(Plain(r.Key, 16), Plain(r.Value.ToString(CultureInfo.InvariantCulture), 16)); }
        public void Admins(string password) { lock (_lock) link_set_admin_password(Plain(password, 32)); }
        static readonly Dictionary<string, int> Commands = new Dictionary<string, int> { ["silence"] = 6, ["freeze"] = 8, ["heal"] = 9, ["announce"] = 10, ["admin"] = 11 };
        /// <summary>To one player, or to all of them with -1.</summary>
        public void Command(string what, int player, bool on, string text) { lock (_lock) link_command(Commands[what], player, on ? 1 : 0, Plain(text, 128)); }
        /// <summary>The same rules as lines for the file of a Linux server.</summary>
        public static string Lines(IDictionary<string, int> rules) { var b = new StringBuilder(); for (int i = 0; link_get_rule(i, out var r) != 0; i++) if (rules.TryGetValue(Text(r.Key), out var v) && v != r.Normal) b.Append(Text(r.Key)).Append('=').Append(Math.Max(r.Least, Math.Min(r.Most, v)).ToString(CultureInfo.InvariantCulture)).Append('\n'); return b.ToString(); }
        public void Practice(int n) { lock (_lock) { _practice = n; link_set_practice(n); } }
        public void Dispose() => Stop();
    }
}
