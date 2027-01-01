using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;
using Newtonsoft.Json;
using Newtonsoft.Json.Linq;

namespace XyraL.LinkApp
{
    /// <summary>What the page can ask the program to do.</summary>
    public class Bridge : IDisposable
    {
        readonly MainForm _form; readonly Dictionary<string, Func<JObject, Task<object>>> _do; Host _host; JObject _set; string _file; bool _mayClose; readonly CancellationTokenSource _end = new CancellationTokenSource();
        static string SetFile => Path.Combine(Program.Home, "settings.json");
        static int N(JToken t, int least, int most) => Math.Max(least, Math.Min(most, (int?)t ?? least));
        static Dictionary<string, int> Rules(JToken t) => (t as JObject)?.Properties().Where(p => p.Value.Type == JTokenType.Integer).ToDictionary(p => p.Name, p => N(p.Value, 0, 10000)) ?? new Dictionary<string, int>();
        Host Server => _host ?? (_host = new Host(Emit));

        public Bridge(MainForm form)
        {
            _form = form;
            try { _set = JObject.Parse(File.ReadAllText(SetFile)); } catch (Exception e) when (e is IOException || e is JsonException) { _set = new JObject(); }
            _do = new Dictionary<string, Func<JObject, Task<object>>>
            {
                ["init"] = a => R(new { version = Program.Version, settings = _set, server = Server.Now(), firewall = Firewall.State() }),
                ["settings"] = a => { _set = (JObject)a["settings"]; var t = SetFile + ".tmp"; File.WriteAllText(t, _set.ToString()); if (File.Exists(SetFile)) File.Replace(t, SetFile, null); else File.Move(t, SetFile); return R(true); },
                ["window"] = a =>
                {
                    switch ((string)a["do"]) { case "min": _form.WindowState = FormWindowState.Minimized; break; case "max": _form.WindowState = _form.WindowState == FormWindowState.Maximized ? FormWindowState.Normal : FormWindowState.Maximized; break; case "close": _form.BeginInvoke((Action)_form.Close); break; case "end": _mayClose = true; _form.BeginInvoke((Action)_form.Close); break; }
                    return R(true);
                },
                ["url"] = a => { MainForm.Open((string)a["url"]); return R(true); },
                ["copy"] = a => { if (Program.TestHome != null) { File.WriteAllText(Path.Combine(Program.Home, "copied.txt"), (string)a["text"]); return R(true); } try { Clipboard.SetText((string)a["text"]); } catch (System.Runtime.InteropServices.ExternalException) { throw new UserError("Another program holds the clipboard. Try again."); } return R(true); },
                // the server
                ["start"] = a => { Server.Set(Rules(a["rules"])); Server.Admins((string)a["admin"]); Server.Start((string)a["name"], (string)a["password"], N(a["players"], 1, 32), N(a["practice"], 0, 16), (bool?)a["pvp"] ?? true); if ((bool?)a["open"] == true) Server.Open(); return R(Server.Now()); },
                ["open"] = a => { Server.Open(); return R(Server.Now()); },
                ["password"] = a => R(Server.MakePassword()),
                ["code"] = a => { string ip; try { ip = Vps.CheckIp((string)a["address"]).ToString(); } catch (UserError) { return R(null); } return R(Server.Code(ip, (string)a["password"])); },
                ["tunnel"] = async a => { var to = await Tunnel.Find((string)a["address"]); var there = await Ps5.Ask(to.Address, to.Port, _end.Token); return new { address = to.ToString(), code = Server.Code(to.ToString(), (string)a["password"]), works = there != null }; },
                ["stop"] = a => { Server.Stop(); return R(Server.Now()); },
                ["say"] = a => { Server.Say((string)a["text"]); return R(true); },
                ["kick"] = a => { Server.Kick((int)a["n"]); return R(true); },
                ["ban"] = a => { Server.Ban((int)a["n"]); return R(true); },
                ["forgive"] = a => { Server.Forgive(); return R(true); },
                ["pvp"] = a => { Server.Pvp((bool)a["on"]); return R(true); },
                ["rules"] = a => { Server.Set(Rules(a["rules"])); return R(true); },
                ["admins"] = a => { Server.Admins((string)a["password"]); return R(true); },
                ["command"] = a => { Server.Command((string)a["what"], (int?)a["n"] ?? -1, (bool?)a["on"] ?? false, (string)a["text"]); return R(true); },
                ["practice"] = a => { Server.Practice(N(a["n"], 0, 16)); return R(true); },
                ["firewall"] = async a => new { done = await Firewall.Allow(), state = Firewall.State() },
                // the PS5
                ["find"] = async a => await Discovery.Find(new[] { Ps5.LoaderPort, 2121 }, _end.Token),
                ["pick"] = a =>
                {
                    var f = Program.TestHome != null ? Environment.GetEnvironmentVariable("LINK_FILE") : null;
                    if (f == null) using (var d = new OpenFileDialog { Filter = "PS5 files|*.elf;*.bin|All files|*.*" }) { if (d.ShowDialog(_form) != DialogResult.OK) return R(null); f = d.FileName; }
                    _file = f; return R(new { name = Path.GetFileName(f), hasLink = Ps5.PlaceOf(File.ReadAllBytes(f)) >= 0 });
                },
                ["send"] = async a =>
                {
                    var ip = Net.CheckIp((string)a["ip"]); string to = null, password = "";
                    if ((string)a["join"] == "here") { to = Ps5.OwnAddressFor(ip); password = (string)a["password"]; }
                    if ((string)a["join"] == "vps") { to = Vps.CheckIp((string)a["address"]).ToString(); password = (string)a["password"]; }
                    if ((string)a["join"] == "code") Server.ReadCode((string)a["code"], out to, out password);
                    if ((bool?)a["own"] == true && _file == null) throw new UserError("Pick the file first.");
                    var b = Ps5.Payload((bool?)a["own"] == true ? _file : null, to, password); await Ps5.Send(ip, b, _end.Token); return true;
                },
                ["saveElf"] = a =>
                {
                    using (var d = new SaveFileDialog { Filter = "PS5 file|*.elf", FileName = "LINK.elf" }) { if (d.ShowDialog(_form) != DialogResult.OK) return R(false); File.WriteAllBytes(d.FileName, Ps5.Payload(null, null, "")); return R(true); }
                },
                // the one on the internet
                ["vps"] = a =>
                {
                    var folder = Program.TestHome != null ? Path.Combine(Program.Home, "out") : null;
                    if (folder == null) using (var d = new FolderBrowserDialog { Description = "Where should the folder \"link-server\" go?", ShowNewFolderButton = true }) { if (d.ShowDialog(_form) != DialogResult.OK) return R(null); folder = d.SelectedPath; }
                    return R(Vps.Save(folder, (string)a["name"], (string)a["password"], N(a["players"], 1, 32), (bool?)a["pvp"] ?? true, (string)a["admin"], Host.Lines(Rules(a["rules"]))));
                },
                ["ask"] = async a => await Ps5.Ask(Vps.CheckIp((string)a["address"]), Host.Port, _end.Token),
                ["folder"] = a => { var f = (string)a["path"]; if (Program.TestHome == null && Directory.Exists(f)) Process.Start(new ProcessStartInfo(f) { UseShellExecute = true, Verb = "open" }); return R(true); },
            };
        }

        static Task<object> R(object o) => Task.FromResult(o);
        public void Emit(string ev, object data) => _form.Post(JsonConvert.SerializeObject(new { ev, data }));

        /// <summary>Asks on the page first while others play.</summary>
        public bool MayClose() { if (_mayClose || _host == null || _host.Players == 0) return true; Emit("closing", _host.Players); return false; }

        public async void Handle(string json)
        {
            var m = JsonConvert.DeserializeObject<JObject>(json, new JsonSerializerSettings { DateParseHandling = DateParseHandling.None }); var id = (int)m["id"];
            try
            {
                if (!_do.TryGetValue((string)m["cmd"], out var f)) throw new UserError("This program doesn't know that.");
                _form.Post(JsonConvert.SerializeObject(new { id, ok = true, data = await f((JObject)m["args"]) }));
            }
            catch (OperationCanceledException) { }
            catch (Exception e) { _form.Post(JsonConvert.SerializeObject(new { id, ok = false, error = e is UserError ? e.Message : "Something went wrong: " + e.Message })); }
        }
        public void Dispose() { _end.Cancel(); _host?.Dispose(); }
    }
}
