using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Net;
using System.Net.Sockets;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;

namespace XyraL.LinkApp
{
    /// <summary>A problem the person can do something about. The message is shown as it is.</summary>
    public class UserError : Exception { public UserError(string m) : base(m) { } }

    /// <summary>The PS5 could not be reached, or went away halfway. Trying again later can help.</summary>
    public class LinkError : UserError { public LinkError(string m) : base(m) { } }

    public static class Net
    {
        /// <summary>Connects within the time given, or throws a UserError.</summary>
        public static async Task<TcpClient> Connect(string host, int port, int ms, CancellationToken ct, string whenRefused = null)
        {
            var c = new TcpClient { NoDelay = true };
            try
            {
                var t = c.ConnectAsync(IPAddress.Parse(host), port);
                var done = await Task.WhenAny(t, Task.Delay(ms, ct)).ConfigureAwait(false);
                if (done != t)
                {
                    _ = t.ContinueWith(x => { var _ = x.Exception; }, TaskScheduler.Default);
                    ct.ThrowIfCancellationRequested();
                    throw new LinkError($"The PS5 at {host} did not answer. Check that it is on, and on the same network as this PC.");
                }
                await t.ConfigureAwait(false);
                return c;
            }
            catch (SocketException)
            {
                c.Dispose();
                throw new LinkError(whenRefused ?? $"Nothing is listening on port {port} of {host}.");
            }
            catch { c.Dispose(); throw; }
        }

        public static async Task<bool> IsOpen(string host, int port, int ms, CancellationToken ct = default)
        {
            try { using (await Connect(host, port, ms, ct).ConfigureAwait(false)) return true; }
            catch (UserError) { return false; }
        }

        /// <summary>Only plain IPv4 addresses are taken, so nothing typed or stored can become a host name lookup.</summary>
        public static string CheckIp(string ip)
        {
            ip = (ip ?? "").Trim();
            if (!Regex.IsMatch(ip, @"^\d{1,3}(\.\d{1,3}){3}$") || ip.Split('.').Any(x => int.Parse(x) > 255))
                throw new UserError("That is not an IP address. It looks like 192.168.1.50, and the PS5 shows it under Settings, Network, Connection Status.");
            var n = ip.Split('.').Select(int.Parse).ToArray();
            // Home networks, this PC, and private tunnels. A typing mistake must not send a payload to a stranger.
            if (!(n[0] == 10 || n[0] == 127 || n[0] == 192 && n[1] == 168 || n[0] == 172 && n[1] >= 16 && n[1] < 32 || n[0] == 169 && n[1] == 254 || n[0] == 100 && n[1] >= 64 && n[1] < 128))
                throw new UserError("That address is on the internet, not on your home network. The PS5 shows its own under Settings, Network, Connection Status.");
            return string.Join(".", n);
        }
    }
}
