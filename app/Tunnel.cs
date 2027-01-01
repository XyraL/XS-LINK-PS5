using System.Linq;
using System.Net;
using System.Net.Sockets;
using System.Threading.Tasks;

namespace XyraL.LinkApp
{
    /// <summary>A tunnel such as one of playit.gg, which brings friends to this PC without the router. People install and run it themselves.</summary>
    public static class Tunnel
    {
        /// <summary>Takes name.tun.ply.gg:41234 or 203.0.113.25:41234, as the PS5 only knows numbers.</summary>
        public static async Task<IPEndPoint> Find(string text)
        {
            text = (text ?? "").Trim(); var i = text.IndexOf("://"); if (i >= 0) text = text.Substring(i + 3);
            var part = text.TrimEnd('/').Split(':');
            if (text == "") throw new UserError("Paste the address of your tunnel first. playit shows it.");
            if (part.Length != 2 || !ushort.TryParse(part[1].Trim(), out var port) || port == 0 || part[0].Trim() == "") throw new UserError("Copy the whole address from playit, with the number after the colon. It looks like name.tun.ply.gg:41234.");
            var name = part[0].Trim(); if (name.All(c => c == '.' || c >= '0' && c <= '9')) return new IPEndPoint(Vps.CheckIp(name), port);
            try { var ip = (await Dns.GetHostAddressesAsync(name).ConfigureAwait(false)).FirstOrDefault(a => a.AddressFamily == AddressFamily.InterNetwork); if (ip != null) return new IPEndPoint(ip, port); }
            catch (System.Exception e) when (e is SocketException || e is System.ArgumentException) { }
            throw new UserError("That name was not found. Copy the address from playit once more, and check that this PC has internet.");
        }
    }
}
