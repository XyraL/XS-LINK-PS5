using System;
using System.ComponentModel;
using System.Diagnostics;
using System.Linq;
using System.Threading.Tasks;
using System.Windows.Forms;
using Microsoft.Win32;

namespace XyraL.LinkApp
{
    /// <summary>Whether Windows lets others reach the server. Changing it takes the user's click, and then the question of Windows.</summary>
    public static class Firewall
    {
        static string Me => Application.ExecutablePath;

        /// <summary>"open", "blocked" or "unknown". It only reads.</summary>
        public static string State()
        {
            if (Program.TestHome != null) return Environment.GetEnvironmentVariable("LINK_FIREWALL") ?? "open";
            try
            {
                using (var k = Registry.LocalMachine.OpenSubKey(@"SYSTEM\CurrentControlSet\Services\SharedAccess\Parameters\FirewallPolicy\FirewallRules"))
                {
                    var mine = k.GetValueNames().Select(n => (k.GetValue(n) as string ?? "").Split('|')).Where(r => r.Contains("Active=TRUE") && r.Contains("Dir=In") && !r.Contains("Protocol=6") && r.Any(x => x.StartsWith("App=", StringComparison.OrdinalIgnoreCase) && string.Equals(Environment.ExpandEnvironmentVariables(x.Substring(4)), Me, StringComparison.OrdinalIgnoreCase))).ToList();
                    return mine.Any(r => r.Contains("Action=Block")) ? "blocked" : mine.Any(r => r.Contains("Action=Allow")) ? "open" : "unknown";
                }
            }
            catch (Exception) { return "unknown"; }
        }

        /// <summary>One rule for this program and this port, in place of those that Windows made for it.</summary>
        public static async Task<bool> Allow()
        {
            if (Program.TestHome != null) return true;
            if (Me.IndexOfAny(new[] { '"', '%', '&', '^', '!' }) >= 0) throw new UserError("The path of this program has a special letter in it. Move LINK.exe into another folder first.");
            var n = "netsh advfirewall firewall "; var line = $"/c \"{n}delete rule name=all dir=in program=\"{Me}\" & {n}add rule name=\"LINK server\" dir=in action=allow program=\"{Me}\" protocol=udp localport={Host.Port} profile=any\"";
            try
            {
                using (var p = Process.Start(new ProcessStartInfo(Environment.ExpandEnvironmentVariables(@"%SystemRoot%\System32\cmd.exe"), line) { Verb = "runas", UseShellExecute = true, WindowStyle = ProcessWindowStyle.Hidden }))
                    await Task.Run(() => p.WaitForExit(20000));
            }
            catch (Win32Exception) { return false; } // said no
            return State() == "open";
        }
    }
}
