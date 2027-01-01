using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Threading.Tasks;
using System.Windows.Forms;
using Microsoft.Web.WebView2.Core;
using Microsoft.Web.WebView2.WinForms;

namespace XyraL.LinkApp
{
    public class MainForm : Form
    {
        const string Origin = "https://link.app/";
        static readonly Color Dark = Color.FromArgb(7, 10, 24);
        readonly WebView2 _web = new WebView2 { Dock = DockStyle.Fill, DefaultBackgroundColor = Dark };
        readonly Bridge _bridge; CoreWebView2Environment _env; readonly int _debug = Program.Port("LINK_DEBUG", 0);
        protected override bool ShowWithoutActivation => _debug > 0;

        public MainForm()
        {
            Text = "LINK"; BackColor = Dark; Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath);
            AutoScaleMode = AutoScaleMode.None; StartPosition = FormStartPosition.Manual;
            var area = Screen.FromPoint(Cursor.Position).WorkingArea; var k = DeviceDpi / 96f;
            MinimumSize = new Size((int)(940 * k), (int)(640 * k));
            Size = _debug > 0 ? new Size((int)(1180 * k), (int)(800 * k)) : new Size(Math.Min((int)(1180 * k), area.Width - 40), Math.Min((int)(800 * k), area.Height - 40));
            Location = _debug > 0 ? new Point(-20000, 0) : new Point(area.X + (area.Width - Width) / 2, area.Y + (area.Height - Height) / 2);
            if (_debug > 0) ShowInTaskbar = false; // tests run out of sight, so nobody clicks in them by accident
            _bridge = new Bridge(this); Controls.Add(_web);
            Load += async (s, e) => await Start();
            FormClosing += (s, e) => { if (e.CloseReason == CloseReason.UserClosing && !_bridge.MayClose()) e.Cancel = true; };
            FormClosed += (s, e) => _bridge.Dispose();
        }

        async Task Start()
        {
            try
            {
                CoreWebView2Environment.SetLoaderDllFolderPath(Path.GetDirectoryName(Program.OnDisk("WebView2Loader.dll")));
                _env = await CoreWebView2Environment.CreateAsync(null, Path.Combine(Program.Home, "webview"), _debug > 0 ? new CoreWebView2EnvironmentOptions("--remote-debugging-port=" + _debug) : null);
                await _web.EnsureCoreWebView2Async(_env);
            }
            catch (Exception e)
            {
                if (MessageBox.Show(this, "LINK needs the Microsoft Edge WebView2 Runtime, a free part of Windows that is missing on this PC.\n\nOpen Microsoft's download page?\n\n" + e.Message, "LINK", MessageBoxButtons.YesNo, MessageBoxIcon.Information) == DialogResult.Yes)
                    Open("https://developer.microsoft.com/microsoft-edge/webview2/");
                Close(); return;
            }
            var w = _web.CoreWebView2; var s = w.Settings;
            s.IsNonClientRegionSupportEnabled = true; s.IsStatusBarEnabled = false; s.AreBrowserAcceleratorKeysEnabled = false; s.IsGeneralAutofillEnabled = false; s.IsPasswordAutosaveEnabled = false;
            s.AreDefaultContextMenusEnabled = false; s.IsSwipeNavigationEnabled = false; s.AreHostObjectsAllowed = false; s.AreDevToolsEnabled = Program.TestHome != null;
            w.AddWebResourceRequestedFilter("*", CoreWebView2WebResourceContext.All); w.WebResourceRequested += Serve;
            w.NavigationStarting += (o, e) => { if (!e.Uri.StartsWith(Origin)) e.Cancel = true; };
            w.NewWindowRequested += (o, e) => { e.Handled = true; Open(e.Uri); };
            w.PermissionRequested += (o, e) => e.State = CoreWebView2PermissionState.Deny;
            w.WebMessageReceived += (o, e) => { if (e.Source.StartsWith(Origin)) _bridge.Handle(e.WebMessageAsJson); };
            w.Navigate(Origin + "index.html");
        }

        static readonly Dictionary<string, string> Types = new Dictionary<string, string> { [".html"] = "text/html; charset=utf-8", [".css"] = "text/css; charset=utf-8", [".js"] = "text/javascript; charset=utf-8", [".json"] = "application/json", [".woff2"] = "font/woff2", [".png"] = "image/png", [".svg"] = "image/svg+xml", [".txt"] = "text/plain; charset=utf-8" };

        /// <summary>The page only gets files from inside the program. It has no way to the internet.</summary>
        void Serve(object o, CoreWebView2WebResourceRequestedEventArgs e)
        {
            var u = new Uri(e.Request.Uri); if (u.Scheme == "data" || u.Scheme == "blob") return;
            var path = Uri.UnescapeDataString(u.AbsolutePath.TrimStart('/')); var b = u.GetLeftPart(UriPartial.Authority) + "/" == Origin ? Program.Resource("ui/" + path) : null;
            Types.TryGetValue(Path.GetExtension(path), out var type);
            e.Response = b == null ? _env.CreateWebResourceResponse(null, 404, "Not Found", "") : _env.CreateWebResourceResponse(new MemoryStream(b), 200, "OK", "Content-Type: " + (type ?? "application/octet-stream") + "\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n" +
                "Content-Security-Policy: default-src 'none'; script-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' data:; font-src 'self'; connect-src 'self'; base-uri 'none'; form-action 'none'");
        }

        public void Post(string json)
        {
            if (IsDisposed || !IsHandleCreated) return;
            try { BeginInvoke((Action)(() => { if (!IsDisposed) _web.CoreWebView2?.PostWebMessageAsJson(json); })); } catch (InvalidOperationException) { }
        }

        public static void Open(string url) { if (Uri.TryCreate(url, UriKind.Absolute, out var u) && u.Scheme == "https") Process.Start(new ProcessStartInfo(u.AbsoluteUri) { UseShellExecute = true }); }

        // ── a window without a title bar that still snaps, resizes and has its shadow ──
        [StructLayout(LayoutKind.Sequential)] struct RECT { public int L, T, R, B; }
        [DllImport("dwmapi.dll")] static extern int DwmSetWindowAttribute(IntPtr h, int a, ref int v, int s);
        [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr h, IntPtr a, int x, int y, int w, int t, uint f);
        [DllImport("user32.dll")] static extern int GetSystemMetricsForDpi(int i, uint dpi);
        protected override void OnHandleCreated(EventArgs e)
        {
            base.OnHandleCreated(e);
            int dark = 1, edge = 0x00402A1C, square = 2; DwmSetWindowAttribute(Handle, 20, ref dark, 4); DwmSetWindowAttribute(Handle, 34, ref edge, 4); DwmSetWindowAttribute(Handle, 33, ref square, 4);
            SetWindowPos(Handle, IntPtr.Zero, 0, 0, 0, 0, 0x0027);
        }
        protected override void WndProc(ref Message m)
        {
            if (m.Msg == 0x83 && m.WParam != IntPtr.Zero) // WM_NCCALCSIZE: the page draws the title bar
            {
                var top = ((RECT)Marshal.PtrToStructure(m.LParam, typeof(RECT))).T; base.WndProc(ref m);
                var r = (RECT)Marshal.PtrToStructure(m.LParam, typeof(RECT));
                r.T = top + (WindowState == FormWindowState.Maximized ? GetSystemMetricsForDpi(33, (uint)DeviceDpi) + GetSystemMetricsForDpi(92, (uint)DeviceDpi) : 0);
                Marshal.StructureToPtr(r, m.LParam, false); m.Result = IntPtr.Zero; return;
            }
            base.WndProc(ref m);
        }
    }
}
