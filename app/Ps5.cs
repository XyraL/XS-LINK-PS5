using System;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Threading;
using System.Threading.Tasks;

namespace XyraL.LinkApp
{
    /// <summary>Sends a file to the ELF loader of the PS5, and asks servers whether they are there.</summary>
    public static class Ps5
    {
        public static readonly int LoaderPort = Program.Port("LINK_LOADER", 9021);
        const string Mark = "XS-LINK-INVITE-1"; const int AddressRoom = 22, PasswordRoom = 32;

        /// <summary>Where the file has room for a game to join, or -1.</summary>
        public static int PlaceOf(byte[] b)
        {
            int at = -1, n = 0;
            for (int i = Array.IndexOf(b, (byte)Mark[0]); i >= 0 && i + Mark.Length + AddressRoom + PasswordRoom <= b.Length; i = Array.IndexOf(b, (byte)Mark[0], i + 1)) { int k = 1; while (k < Mark.Length && b[i + k] == Mark[k]) k++; if (k == Mark.Length) { at = i + k; n++; } }
            return n == 1 ? at : -1;
        }

        public static byte[] Payload(string file, string address, string password)
        {
            byte[] b;
            try { b = file == null ? Program.Resource("LINK.elf") : File.ReadAllBytes(file); } catch (Exception e) when (e is IOException || e is UnauthorizedAccessException) { throw new UserError("That file can not be read. Pick it again."); }
            if (b.Length < 64 || b[0] != 0x7f || b[1] != 'E' || b[2] != 'L' || b[3] != 'F') throw new UserError("That is not an .elf file.");
            if (address == null) return b;
            var at = PlaceOf(b); if (at < 0) throw new UserError("This file has no LINK in it, so it can not join by itself. Vexx has it from version 1.2 on. Pick \"I join in the menu\".");
            Array.Clear(b, at, AddressRoom + PasswordRoom); Encoding.ASCII.GetBytes(address).CopyTo(b, at); Host.Plain(password, PasswordRoom).CopyTo(b, at + AddressRoom); return b;
        }

        /// <summary>The address of this PC as the PS5 sees it. A PC can have several.</summary>
        public static string OwnAddressFor(string ip)
        {
            using (var s = new Socket(AddressFamily.InterNetwork, SocketType.Dgram, ProtocolType.Udp))
            {
                try { s.Connect(IPAddress.Parse(ip), 9); } catch (SocketException) { throw new UserError("This PC has no way to that PS5. Check the network."); }
                return ((IPEndPoint)s.LocalEndPoint).Address + (Host.Port == Host.NormalPort ? "" : ":" + Host.Port);
            }
        }

        public static async Task Send(string ip, byte[] data, CancellationToken ct)
        {
            using (var c = await Net.Connect(ip, LoaderPort, 5000, ct, $"No ELF loader answers on port {LoaderPort}. Jailbreak the PS5 and start your ELF loader, then try again.").ConfigureAwait(false))
            {
                var s = c.GetStream();
                try
                {
                    var w = s.WriteAsync(data, 0, data.Length, ct);
                    if (await Task.WhenAny(w, Task.Delay(30000, ct)).ConfigureAwait(false) != w) throw new UserError("The PS5 stopped taking the file halfway. Try again.");
                    await w.ConfigureAwait(false); c.Client.Shutdown(SocketShutdown.Send); await Task.Delay(1000, ct).ConfigureAwait(false);
                }
                catch (Exception e) when (e is IOException || e is SocketException) { throw new UserError("The PS5 closed the connection before the whole file was there. Try again."); }
            }
        }

        /// <summary>The same question that the menu asks when it looks for games. Null when nobody answers.</summary>
        public static async Task<object> Ask(IPAddress ip, int port, CancellationToken ct)
        {
            var q = new byte[128]; Encoding.ASCII.GetBytes("XLNK").CopyTo(q, 0); q[4] = 1; q[5] = 1; var token = Guid.NewGuid().ToByteArray(); Buffer.BlockCopy(token, 0, q, 6, 4);
            using (var u = new UdpClient(new IPEndPoint(IPAddress.Any, 0)))
            {
                u.Client.IOControl((IOControlCode)(-1744830452), new byte[] { 0 }, null); var r = u.ReceiveAsync();
                for (int i = 0; i < 5; i++)
                {
                    try { await u.SendAsync(q, q.Length, new IPEndPoint(ip, port)).ConfigureAwait(false); } catch (SocketException) { }
                    var end = Task.Delay(600, ct);
                    while (await Task.WhenAny(r, end).ConfigureAwait(false) == r)
                    {
                        UdpReceiveResult p; try { p = await r.ConfigureAwait(false); } catch (SocketException) { r = u.ReceiveAsync(); continue; }
                        var b = p.Buffer; r = u.ReceiveAsync();
                        if (b.Length < 14 || Encoding.ASCII.GetString(b, 0, 4) != "XLNK" || b[4] != 2 || b[6] != token[0] || b[7] != token[1] || b[8] != token[2] || b[9] != token[3] || b.Length < 14 + b[13]) continue;
                        _ = r.ContinueWith(x => { var _ = x.Exception; }, TaskScheduler.Default); return new { password = b[10] != 0, players = (int)b[11], most = (int)b[12], name = Encoding.ASCII.GetString(b, 14, b[13]), other = b[5] != 1 };
                    }
                    ct.ThrowIfCancellationRequested();
                }
                _ = r.ContinueWith(x => { var _ = x.Exception; }, TaskScheduler.Default); return null;
            }
        }
    }
}
