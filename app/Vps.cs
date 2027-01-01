using System;
using System.IO;
using System.Linq;
using System.Net;
using System.Reflection;
using System.Text;
using System.Text.RegularExpressions;

namespace XyraL.LinkApp
{
    /// <summary>A folder with everything that a Linux server needs.</summary>
    public static class Vps
    {
        public static IPAddress CheckIp(string ip)
        {
            ip = (ip ?? "").Trim();
            if (!Regex.IsMatch(ip, @"^\d{1,3}(\.\d{1,3}){3}$") || ip.Split('.').Any(x => int.Parse(x) > 255) || ip.StartsWith("0.")) throw new UserError("That is not an address. It looks like 203.0.113.5, and your host shows it for your server.");
            return IPAddress.Parse(string.Join(".", ip.Split('.').Select(int.Parse)));
        }

        /// <summary>Writes into folder\link-server and returns it. Files of an older version there are replaced.</summary>
        public static string Save(string folder, string name, string password, int players, bool pvp, string admin, string rules)
        {
            var to = Path.Combine(folder, "link-server"); var all = Assembly.GetExecutingAssembly();
            string T(string x, int room) => Encoding.ASCII.GetString(Host.Plain(x, room)).TrimEnd('\0');
            try
            {
                foreach (var r in all.GetManifestResourceNames().Where(n => n.StartsWith("linux/")))
                {
                    var file = Path.Combine(to, r.Substring(6).Replace('/', '\\')); Directory.CreateDirectory(Path.GetDirectoryName(file)); var b = Program.Resource(r);
                    if (!r.EndsWith("/link-server")) b = Encoding.UTF8.GetBytes(Encoding.UTF8.GetString(b).Replace("\r\n", "\n")); // Linux stumbles over the line ends of Windows
                    File.WriteAllBytes(file, b);
                }
                File.WriteAllText(Path.Combine(to, "settings"), $"name={T(string.IsNullOrWhiteSpace(name) ? "LINK" : name, 24)}\npassword={T(password, 32)}\nplayers={players}\npvp={(pvp ? "on" : "off")}\nport={Host.NormalPort}\n{(T(admin, 32).Trim() == "" ? "" : "admin=" + T(admin, 32) + "\n")}{rules}");
            }
            catch (Exception e) when (e is IOException || e is UnauthorizedAccessException) { throw new UserError("The files could not be written there: " + e.Message); }
            return to;
        }
    }
}
