// The main window: a menu bar, a sidebar of tools and the chosen tool beside
// it, as in the Mac's MainView. The camera connects as soon as the window
// opens, whichever tool is shown.

using System.Text.Json;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Controls.Primitives;
using Avalonia.Input;
using Avalonia.Layout;
using Avalonia.Media;
using Avalonia.Threading;
using PentaxUtility.Core;
using PentaxUtility.Pages;
using PentaxUtility.Ui;

namespace PentaxUtility;

public sealed class MainWindow : Window
{
    private readonly ListBox _list = new() { Width = 230, Background = Brushes.Transparent };
    private readonly ContentControl _content = new()
    {
        HorizontalContentAlignment = HorizontalAlignment.Stretch,
        VerticalContentAlignment = VerticalAlignment.Stretch,
    };
    private readonly Dictionary<Tool, ToolPage> _pages = new();
    private ToolPage? _shown;
    private Tool _selected = Tool.Tether;
    private readonly MenuItem _takePhoto = new() { Header = "Take Photo" };
    private readonly MenuItem _reconnect = new() { Header = "Reconnect" };
    private readonly MenuItem _disconnect = new() { Header = "Disconnect" };
    private readonly MenuItem _discard = new() { Header = "Discard Stuck Photo" };
    private readonly MenuItem _autoRelease = new() { Header = "Release Camera from GNOME Files by Itself", ToggleType = MenuItemToggleType.CheckBox };
    private readonly FilesBanner _filesBanner = new();
    private bool _closing, _canShoot, _hasCamera, _autoReleaseOn;

    public MainWindow()
    {
        Title = "PentaxUtility";
        Width = 1120;
        Height = 860;
        MinWidth = 760;
        MinHeight = 520;
        WindowStartupLocation = WindowStartupLocation.CenterScreen;
        var icon = Path.Combine(AppContext.BaseDirectory, "Assets", "PentaxUtility.png");
        if (File.Exists(icon)) Icon = new WindowIcon(icon);
        Opened += (_, _) => FitScreen();

        var root = new DockPanel();
        var menu = BuildMenu();
        DockPanel.SetDock(menu, Dock.Top);
        root.Children.Add(menu);
        var side = new Border
        {
            Child = _list,
            BorderBrush = U.CardStroke,
            BorderThickness = new Thickness(0, 0, 1, 0),
            Padding = new Thickness(4, 6, 4, 6),
        };
        DockPanel.SetDock(side, Dock.Left);
        root.Children.Add(side);
        var main = new DockPanel();
        DockPanel.SetDock(_filesBanner, Dock.Top);
        main.Children.Add(_filesBanner);
        main.Children.Add(_content);
        root.Children.Add(main);
        Content = root;

        foreach (var (group, tools) in ToolInfo.Groups)
        {
            _list.Items.Add(new ListBoxItem
            {
                Content = U.Text(group, 12, secondary: true, bold: true),
                IsEnabled = false,
                Margin = new Thickness(0, 8, 0, 0),
                MinHeight = 24,
            });
            foreach (var tool in tools)
            {
                _list.Items.Add(new ListBoxItem
                {
                    Content = U.H(10, new FontIcon { Glyph = ToolInfo.Glyph(tool), FontSize = 15 }, U.Text(ToolInfo.Title(tool), wrap: false)),
                    Tag = tool,
                    Padding = new Thickness(10, 7, 10, 7),
                });
            }
        }
        _list.SelectionChanged += (_, _) =>
        {
            if (_list.SelectedItem is ListBoxItem item && item.Tag is Tool tool) Choose(tool);
        };

        CoreHub.Shared.StateChanged += OnState;
        Closing += OnClosing;
    }

    /// As large as the Mac window's tools need, within the screen.
    private void FitScreen()
    {
        var screen = Screens.ScreenFromWindow(this) ?? Screens.Primary;
        if (screen == null) return;
        var work = screen.WorkingArea.Size.ToSize(screen.Scaling);
        double w = Math.Min(1120, work.Width * 0.92), h = Math.Min(860, work.Height * 0.92);
        if (w < Width || h < Height)
        {
            Width = w;
            Height = h;
        }
    }

    public void Started()
    {
        if (CoreHub.Shared.LoadError is string error)
        {
            _content.Content = U.Scroll(U.V(10, U.Title("PentaxUtility couldn't start"), U.Text(error, select: true),
                U.Callout("Reinstall PentaxUtility, or download it again from its GitHub Releases page.")));
            return;
        }
        var saved = LocalPrefs.Get("selectedTool");
        var tool = Enum.TryParse<Tool>(saved, out var t) ? t : Tool.Tether;
        foreach (var item in _list.Items.OfType<ListBoxItem>())
            if (item.Tag is Tool x && x == tool) _list.SelectedItem = item;
        Choose(tool);
        // For the build's own screen check: `--measure <part> <file>` has a
        // tool measure a photo at start, as if it had been dropped on it.
        var args = Environment.GetCommandLineArgs();
        var at = Array.IndexOf(args, "--measure");
        if (at >= 0 && at + 2 < args.Length)
            CoreHub.Shared.Send(args[at + 1], "measure", new { path = args[at + 2] });
        // `--tool <name>` opens a tool, for the build's screenshots.
        var tl = Array.IndexOf(args, "--tool");
        if (tl >= 0 && tl + 1 < args.Length && Enum.TryParse<Tool>(args[tl + 1], out var named))
        {
            foreach (var item in _list.Items.OfType<ListBoxItem>())
                if (item.Tag is Tool x && x == named) _list.SelectedItem = item;
            Choose(named);
        }
        // `--viewer` opens the viewer too.
        if (args.Contains("--viewer")) ViewerWindow.Open();
        // `--scroll <points>` scrolls the tool down after a few seconds.
        var sc = Array.IndexOf(args, "--scroll");
        if (sc >= 0 && sc + 1 < args.Length && double.TryParse(args[sc + 1], out var offset))
            DispatcherTimer.RunOnce(() =>
            {
                if (_shown?.View is ScrollViewer v) v.Offset = new Vector(0, offset);
            }, TimeSpan.FromSeconds(6));
    }

    private void Choose(Tool tool)
    {
        if (_shown != null && tool == _selected) return;
        if (_shown != null) CoreHub.Shared.Send("session", "record", new { line = $"Showing tool: {ToolInfo.Title(tool)}" });
        _shown?.Hidden();
        _selected = tool;
        LocalPrefs.Set("selectedTool", tool.ToString());
        if (!_pages.TryGetValue(tool, out var page))
        {
            page = Make(tool);
            _pages[tool] = page;
        }
        _shown = page;
        _content.Content = page.View;
        page.Refresh();
        page.Shown();
    }

    private static ToolPage Make(Tool tool) => tool switch
    {
        Tool.Tether => new TetherPage(),
        Tool.LiveView => new LiveViewPage(),
        Tool.CameraInfo => new CameraInfoPage(),
        Tool.HotPixels => new HotPixelPage(),
        Tool.DustCheck => new DustCheckPage(),
        Tool.HealthLog => new HealthLogPage(),
        Tool.StarFocus => new StarFocusPage(),
        Tool.FilmScan => new FilmScanPage(),
        Tool.AFFineTune => new FineTunePage(),
        Tool.LensTest => new LensTestPage(),
        Tool.FocusStack => new FocusStackPage(),
        Tool.PixelShift => new PixelShiftPage(),
        _ => new TetherPage(),
    };

    private void OnState(string part, JsonElement state)
    {
        if (part == "session")
        {
            _canShoot = state.Bool("canShoot");
            _hasCamera = state.Bool("hasCamera");
            _takePhoto.IsEnabled = _canShoot;
            _reconnect.IsEnabled = _hasCamera;
            _disconnect.IsEnabled = _hasCamera;
            _discard.IsEnabled = state.Bool("stuckPhoto");
            _autoReleaseOn = state.Get("settings").Bool("releaseFromFilesAutomatically");
            _autoRelease.IsChecked = _autoReleaseOn;
            _filesBanner.Update(state);
        }
        if (_shown != null && (part == "session" || _shown.Parts.Contains(part))) _shown.Update(part, state);
        if (part == "viewer") ViewerWindow.OnState(state);
    }

    private Menu BuildMenu()
    {
        var bar = new Menu();
        var file = new MenuItem { Header = "_File" };
        file.Items.Add(Item("Choose Save Folder…", SessionInfo.ChooseFolder, new KeyGesture(Key.O, KeyModifiers.Control)));
        file.Items.Add(new Separator());
        file.Items.Add(Item("Quit", Close, new KeyGesture(Key.Q, KeyModifiers.Control)));
        bar.Items.Add(file);

        var camera = new MenuItem { Header = "_Camera" };
        Wire(_takePhoto, () => { if (_canShoot) SessionInfo.Send("takePhoto"); }, new KeyGesture(Key.Enter, KeyModifiers.Control));
        camera.Items.Add(_takePhoto);
        camera.Items.Add(new Separator());
        Wire(_reconnect, () => { if (_hasCamera) SessionInfo.Send("reconnect"); }, new KeyGesture(Key.R, KeyModifiers.Control));
        camera.Items.Add(_reconnect);
        Wire(_disconnect, () => SessionInfo.Send("disconnect"));
        camera.Items.Add(_disconnect);
        camera.Items.Add(new Separator());
        camera.Items.Add(Item("Run Camera Check", () => SessionInfo.Send("cameraCheck")));
        Wire(_discard, () => SessionInfo.Send("discardStuckPhoto"));
        camera.Items.Add(_discard);
        camera.Items.Add(new Separator());
        Wire(_autoRelease, () => SessionInfo.Set(new { releaseFromFilesAutomatically = !_autoReleaseOn }));
        camera.Items.Add(_autoRelease);
        camera.Items.Add(new Separator());
        camera.Items.Add(Item("Show Log Files", () => Shell.Reveal(SessionInfo.State.Str("logPath"))));
        bar.Items.Add(camera);

        var window = new MenuItem { Header = "_Window" };
        window.Items.Add(Item("Open Viewer", ViewerWindow.Open, new KeyGesture(Key.T, KeyModifiers.Control | KeyModifiers.Shift)));
        bar.Items.Add(window);

        var help = new MenuItem { Header = "_Help" };
        help.Items.Add(Item("PentaxUtility on GitHub", () => Shell.Open("https://github.com/tli0312/pentaxutilitylinux")));
        help.Items.Add(Item("About PentaxUtility", ShowAbout));
        bar.Items.Add(help);
        return bar;
    }

    private MenuItem Item(string text, Action action, KeyGesture? key = null)
    {
        var item = new MenuItem { Header = text };
        Wire(item, action, key);
        return item;
    }

    /// The shortcut is shown in the menu and kept by the window, so it works
    /// while the menu is closed.
    private void Wire(MenuItem item, Action action, KeyGesture? key = null)
    {
        item.Click += (_, _) => action();
        if (key != null)
        {
            item.InputGesture = key;
            KeyBindings.Add(new KeyBinding { Gesture = key, Command = new RelayCommand(action) });
        }
    }

    private void ShowAbout()
    {
        var dialog = new Window
        {
            Title = "About PentaxUtility",
            Width = 420,
            SizeToContent = SizeToContent.Height,
            CanResize = false,
            WindowStartupLocation = WindowStartupLocation.CenterOwner,
            ShowInTaskbar = false,
        };
        var ok = U.Button("OK", dialog.Close, accent: true);
        ok.HorizontalAlignment = HorizontalAlignment.Right;
        ok.IsDefault = true;
        ok.IsCancel = true;
        dialog.Content = new Border
        {
            Padding = new Thickness(20),
            Child = U.V(8,
                U.Title("PentaxUtility"),
                U.Text($"Version {App.FullVersion} for Linux"),
                U.Callout($"Engine {CoreHub.Shared.EngineVersion}"),
                U.Callout("Tools for Pentax K-1, K-1 Mark II, KP and K-3 Mark III bodies over USB. Free software under the GNU GPL version 3. RAW files are read with LibRaw. Credits and licences are in THIRD-PARTY.md in the app folder."),
                ok),
        };
        dialog.ShowDialog(this);
    }

    private async void OnClosing(object? sender, WindowClosingEventArgs args)
    {
        if (_closing) return;
        args.Cancel = true;
        _closing = true;
        ViewerWindow.CloseIfOpen();
        await Task.Run(() => CoreHub.Shared.Shutdown());
        Close();
    }
}
