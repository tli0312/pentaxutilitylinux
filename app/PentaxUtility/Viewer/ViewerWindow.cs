// The viewer window, as the Mac's Viewer/ViewerWindowController.swift and
// ImageCanvasView.swift: shows each new photo in the save folder as soon as it
// has finished copying, full screen on any display if you like. The engine's
// "viewer" part watches the folder and prepares each picture; this window
// draws it, turned by the picture's EXIF orientation.

using System.Diagnostics;
using System.Text.Json;
using Avalonia;
using Avalonia.Animation;
using Avalonia.Controls;
using Avalonia.Controls.Platform;
using Avalonia.Input;
using Avalonia.Layout;
using Avalonia.Media;
using Avalonia.Media.Imaging;
using Avalonia.Platform;
using Avalonia.Threading;
using PentaxUtility.Core;
using PentaxUtility.Ui;

namespace PentaxUtility.Pages;

/// Opens and closes the one viewer window and hands it the engine's state.
public static class ViewerWindow
{
    private static ViewerWin? _window;
    private static JsonElement? _last;

    public static void Open()
    {
        if (_window == null)
        {
            _window = new ViewerWin(_last);
            _window.Closed += (_, _) => { _window = null; };
        }
        _window.ShowAndActivate();
    }

    public static void CloseIfOpen() => _window?.Close();

    public static void OnState(JsonElement s)
    {
        _last = s.Clone();
        _window?.Apply(_last.Value);
    }
}

internal sealed class ViewerWin : Window
{
    private enum Zoom { Fit, Actual }

    private readonly Grid _root = new() { Background = Brushes.Black };
    private readonly Canvas _canvas = new() { Background = Brushes.Black, ClipToBounds = true };
    private readonly Image _image = new() { Stretch = Stretch.Fill };
    private readonly RotateTransform _rotate = new();
    private readonly ScaleTransform _mirror = new();
    private readonly TextBlock _message = new()
    {
        FontSize = 20, Foreground = new SolidColorBrush(Color.FromRgb(184, 184, 184)), TextAlignment = TextAlignment.Center,
        TextWrapping = TextWrapping.Wrap, MaxWidth = 640, HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center,
        Margin = new Thickness(24), IsHitTestVisible = false,
    };
    private readonly Border _infoBox = new()
    {
        Background = new SolidColorBrush(Color.FromArgb(158, 0, 0, 0)), CornerRadius = new CornerRadius(8), Padding = new Thickness(12, 6, 12, 6),
        Margin = new Thickness(16), HorizontalAlignment = HorizontalAlignment.Left, VerticalAlignment = VerticalAlignment.Bottom, Opacity = 0, IsHitTestVisible = false,
    };
    private readonly TextBlock _info = new() { Foreground = Brushes.White, FontSize = 13, FontWeight = FontWeight.Medium, TextTrimming = TextTrimming.CharacterEllipsis, TextWrapping = TextWrapping.NoWrap };
    private readonly ContextMenu _menu = new();

    private JsonElement? _state;
    private Zoom _zoom = Zoom.Fit;
    private Point _offset;
    private Point? _dragFrom;
    private string _shownKey = "", _shownPath = "";
    private bool _shownFull;
    private int _decodedFor, _loadGeneration;
    private int _rotation;
    private bool _mirrored;
    private double _width, _height, _fullWidth, _fullHeight;
    private bool _hasImage, _shownBefore, _pinInfo, _keepAwake = true, _awakeSet, _cursorHidden;
    private int _infoGeneration;
    private int _lastMaxPixel;
    private string _screenKey = "";
    private Process? _inhibitor;

    public ViewerWin(JsonElement? state)
    {
        Title = "Viewer";
        Background = Brushes.Black;
        RequestedThemeVariant = Avalonia.Styling.ThemeVariant.Dark;
        var icon = Path.Combine(AppContext.BaseDirectory, "Assets", "PentaxUtility.png");
        if (File.Exists(icon)) Icon = new WindowIcon(icon);

        _image.RenderTransform = new TransformGroup { Children = { _rotate, _mirror } };
        _image.RenderTransformOrigin = RelativePoint.Center;
        _image.IsVisible = false;
        _canvas.Children.Add(_image);
        _infoBox.Child = _info;
        _root.Children.Add(_canvas);
        _root.Children.Add(_message);
        _root.Children.Add(_infoBox);
        _root.ContextMenu = _menu;
        _menu.Opening += (_, _) => BuildMenu();
        Content = _root;

        _canvas.SizeChanged += (_, _) => Layout();
        KeyDown += OnKey;
        _canvas.PointerPressed += OnPressed;
        _canvas.PointerMoved += OnMoved;
        _canvas.PointerReleased += (_, e) => { _dragFrom = null; e.Pointer.Capture(null); _canvas.Cursor = Cursor.Default; };
        _canvas.PointerWheelChanged += OnWheel;
        _canvas.DoubleTapped += (_, e) => { ToggleZoom(e.GetPosition(_canvas)); e.Handled = true; };
        PositionChanged += (_, _) => ScreenChanged();
        Resized += (_, _) => ScreenChanged();
        PropertyChanged += (_, e) =>
        {
            if (e.Property == WindowStateProperty)
            {
                if (IsFullScreen) HideCursorUntilMoved(); else ShowCursorAgain();
                ScreenChanged();
            }
        };
        Closed += (_, _) =>
        {
            CoreHub.Shared.Send("viewer", "close");
            SetAwake(false);
        };

        if (state is JsonElement s) Apply(s);
    }

    // MARK: Opening and displays

    public void ShowAndActivate()
    {
        var first = !_shownBefore;
        if (first)
        {
            _shownBefore = true;
            MoveTo(InitialScreen());
            Show();
        }
        Activate();
        CoreHub.Shared.Send("viewer", "open");
        UpdateMaxPixel(force: true);
        SetAwake(true);
        if (first && _state is JsonElement s && s.Bool("startInFullScreen") && !IsFullScreen)
            Dispatcher.UIThread.Post(() => SetFullScreen(true));
    }

    private bool IsFullScreen => WindowState == WindowState.FullScreen;

    /// Screens have no lasting id on Linux, so a screen is known by where it sits.
    private static string KeyOf(Screen s) => $"{s.Bounds.X},{s.Bounds.Y},{s.Bounds.Width}x{s.Bounds.Height}";

    private Screen? CurrentScreen => Screens.ScreenFromWindow(this) ?? Screens.Primary;

    private Screen? InitialScreen()
    {
        var saved = LocalPrefs.Get("viewer.display");
        return Screens.All.FirstOrDefault(s => KeyOf(s) == saved) ?? Screens.Primary;
    }

    private void MoveTo(Screen? screen)
    {
        if (screen == null) return;
        var work = screen.WorkingArea;
        int w = (int)Math.Round(work.Width * 0.75), h = (int)Math.Round(work.Height * 0.75);
        Position = new PixelPoint(work.X + (work.Width - w) / 2, work.Y + (work.Height - h) / 2);
        Width = w / screen.Scaling;
        Height = h / screen.Scaling;
    }

    private void SetFullScreen(bool on)
    {
        if (on == IsFullScreen) return;
        WindowState = on ? WindowState.FullScreen : WindowState.Normal;
    }

    private void ShowOn(Screen screen, bool fullScreen)
    {
        var same = CurrentScreen is Screen here && KeyOf(here) == KeyOf(screen);
        if (same)
        {
            if (fullScreen != IsFullScreen) SetFullScreen(fullScreen);
            return;
        }
        // A window moves between screens only when it isn't full screen.
        var wasFull = IsFullScreen;
        if (wasFull) WindowState = WindowState.Normal;
        Dispatcher.UIThread.Post(() =>
        {
            MoveTo(screen);
            if (fullScreen || wasFull && fullScreen) Dispatcher.UIThread.Post(() => SetFullScreen(true), DispatcherPriority.Background);
        }, DispatcherPriority.Background);
    }

    private void ScreenChanged()
    {
        if (CurrentScreen is Screen screen)
        {
            var key = KeyOf(screen);
            if (key != _screenKey)
            {
                _screenKey = key;
                LocalPrefs.Set("viewer.display", key);
            }
        }
        UpdateMaxPixel(force: false);
    }

    /// The longer side of the screen in pixels, the size pictures are prepared at.
    private void UpdateMaxPixel(bool force)
    {
        if (CurrentScreen is not Screen screen) return;
        var max = Math.Min(8192, Math.Max(screen.Bounds.Width, screen.Bounds.Height));
        if (max <= 0 || (!force && max == _lastMaxPixel)) return;
        var changed = _lastMaxPixel != 0 && max != _lastMaxPixel;
        _lastMaxPixel = max;
        CoreHub.Shared.Send("viewer", "setMaxPixel", new { value = max });
        if (changed && _hasImage) CoreHub.Shared.Send("viewer", "reload");
    }

    // MARK: Keeping the display awake

    /// While the viewer is open the screen doesn't blank: GNOME's own
    /// inhibitor where it is installed, systemd's idle lock otherwise. Each
    /// lasts as long as the small program holding it runs.
    private void SetAwake(bool open)
    {
        var want = open && _keepAwake;
        if (want == _awakeSet) return;
        _awakeSet = want;
        if (want)
        {
            _inhibitor = Start("gnome-session-inhibit", "--inhibit", "idle", "--inhibit-only", "--reason", "PentaxUtility viewer is open")
                ?? Start("systemd-inhibit", "--what=idle", "--who=PentaxUtility", "--why=The viewer is open", "--mode=block", "sleep", "infinity");
            if (_inhibitor == null) CoreHub.Shared.Send("session", "record", new { line = "Viewer: couldn't keep the display awake (no gnome-session-inhibit or systemd-inhibit)" });
        }
        else
        {
            try { if (_inhibitor is { HasExited: false }) _inhibitor.Kill(entireProcessTree: true); } catch { }
            _inhibitor = null;
        }
    }

    private static Process? Start(string file, params string[] args)
    {
        try
        {
            var info = new ProcessStartInfo(file) { UseShellExecute = false, RedirectStandardOutput = true, RedirectStandardError = true };
            foreach (var a in args) info.ArgumentList.Add(a);
            var p = Process.Start(info);
            if (p == null) return null;
            if (p.WaitForExit(300)) return null;
            return p;
        }
        catch { return null; }
    }

    // MARK: State from the engine

    public void Apply(JsonElement s)
    {
        var flash = s.Bool("flashInfo");
        _state = s;
        _pinInfo = s.Bool("pinInfo");
        var keepAwake = s.Bool("keepDisplayAwake");
        if (keepAwake != _keepAwake) { _keepAwake = keepAwake; if (_shownBefore && IsVisible) { _awakeSet = !_awakeSet || _awakeSet; SetAwake(false); SetAwake(true); } }

        var image = s.Get("image");
        if (image is JsonElement img && img.ValueKind == JsonValueKind.Object) ShowImage(img);
        else if (s.Int("index") == null || s.Str("message") != null) ClearImage();

        var index = s.Int("index");
        int count = s.Int("count") ?? 0;
        if (index is int i)
        {
            var name = s.Str("name") ?? "";
            Title = $"{name} — {i + 1} of {count}";
            var info = $"{name}     {i + 1} of {count}";
            if (s.Date("arrival") is DateTime arrival) info += $"     {arrival.ToLocalTime():T}";
            if (_zoom == Zoom.Actual) info += "     100%";
            if (s.Bool("isOlder")) info += "     Older photo · End shows the newest";
            _info.Text = info;
            SetMessage(s.Str("message"));
        }
        else
        {
            Title = $"Viewer — {s.Str("folder")}";
            _info.Text = "";
            SetMessage(s.Str("placeholder"));
        }
        UpdateInfo(flash);
        if (flash && IsFullScreen) HideCursorUntilMoved();
    }

    private void SetMessage(string? text)
    {
        _message.Text = text ?? "";
        _message.IsVisible = !string.IsNullOrEmpty(text);
    }

    private void ShowImage(JsonElement img)
    {
        var key = img.Str("key") ?? "";
        var path = img.Str("path") ?? "";
        var full = img.Bool("isFull");
        _rotation = ((img.Int("rotation") ?? 0) % 4 + 4) % 4;
        _mirrored = img.Bool("mirror");
        _width = img.Num("width") ?? 0;
        _height = img.Num("height") ?? 0;
        _fullWidth = img.Num("fullWidth") ?? _width;
        _fullHeight = img.Num("fullHeight") ?? _height;
        // A new photo keeps the zoom, as on the Mac, but starts centred.
        if (key != _shownKey) _offset = default;
        var decode = DecodeSize();
        if (path != _shownPath || full != _shownFull || decode != _decodedFor || key != _shownKey)
        {
            _shownKey = key;
            _shownPath = path;
            _shownFull = full;
            _decodedFor = decode;
            Load(path, decode);
        }
        _hasImage = true;
        _image.IsVisible = true;
        _rotate.Angle = _rotation * 90;
        _mirror.ScaleX = _mirrored ? -1 : 1;
        Layout();
    }

    /// Pictures that the window opens itself (JPEG, PNG, TIFF) are decoded at
    /// screen size to save memory, and at full size at 100%.
    private int DecodeSize()
    {
        if (_zoom == Zoom.Actual) return 0;
        var longer = Math.Max(_width, _height);
        return _lastMaxPixel > 0 && longer > _lastMaxPixel ? _lastMaxPixel : 0;
    }

    /// Decodes off the window's thread, so a large photo doesn't stall it.
    private async void Load(string path, int decode)
    {
        if (!File.Exists(path)) return;
        var generation = ++_loadGeneration;
        // Decode sizes are before the picture is turned.
        var unturnedWide = _rotation % 2 == 1 ? _height >= _width : _width >= _height;
        Bitmap? bitmap = null;
        string? failure = null;
        await Task.Run(() =>
        {
            try
            {
                if (TiffReader.IsTiff(path)) bitmap = TiffReader.Read(path, decode, out failure);
                else
                {
                    using var stream = File.OpenRead(path);
                    bitmap = decode <= 0 ? new Bitmap(stream)
                        : unturnedWide ? Bitmap.DecodeToWidth(stream, decode, BitmapInterpolationMode.HighQuality)
                        : Bitmap.DecodeToHeight(stream, decode, BitmapInterpolationMode.HighQuality);
                }
            }
            catch (Exception e) { failure = e.Message; }
        });
        if (generation != _loadGeneration || _shownPath != path) { bitmap?.Dispose(); return; }
        if (bitmap == null)
        {
            CoreHub.Shared.Send("session", "record", new { line = $"Viewer: couldn't draw {Path.GetFileName(path)}: {failure}" });
            SetMessage($"PentaxUtility can't show {Path.GetFileName(path)}. {failure}");
            return;
        }
        var old = _image.Source as Bitmap;
        _image.Source = bitmap;
        if (!ReferenceEquals(old, bitmap)) old?.Dispose();
    }

    private void ClearImage()
    {
        _hasImage = false;
        _shownKey = _shownPath = "";
        _loadGeneration++;
        var old = _image.Source as Bitmap;
        _image.Source = null;
        old?.Dispose();
        _image.IsVisible = false;
    }

    // MARK: Drawing

    private double RasterScale => RenderScaling;

    /// Lays the picture out: fitted to the window, or one photo pixel per screen pixel.
    private void Layout()
    {
        if (!_hasImage || _fullWidth <= 0 || _fullHeight <= 0) return;
        double bw = _canvas.Bounds.Width, bh = _canvas.Bounds.Height;
        if (bw <= 0 || bh <= 0) return;
        double shownW, shownH;
        if (_zoom == Zoom.Fit)
        {
            var scale = Math.Min(bw / _fullWidth, bh / _fullHeight);
            shownW = _fullWidth * scale;
            shownH = _fullHeight * scale;
            _offset = default;
        }
        else
        {
            shownW = _fullWidth / RasterScale;
            shownH = _fullHeight / RasterScale;
            ClampOffset(shownW, shownH, bw, bh);
        }
        double cx = bw / 2 + _offset.X, cy = bh / 2 + _offset.Y;
        // The element is laid out before turning: a quarter turn swaps its sides.
        double ew = _rotation % 2 == 1 ? shownH : shownW, eh = _rotation % 2 == 1 ? shownW : shownH;
        _image.Width = ew;
        _image.Height = eh;
        Canvas.SetLeft(_image, Math.Round(cx - ew / 2));
        Canvas.SetTop(_image, Math.Round(cy - eh / 2));
    }

    private void ClampOffset(double w, double h, double bw, double bh)
    {
        double maxX = Math.Max(0, (w - bw) / 2), maxY = Math.Max(0, (h - bh) / 2);
        _offset = new Point(Math.Clamp(_offset.X, -maxX, maxX), Math.Clamp(_offset.Y, -maxY, maxY));
    }

    private void SetZoom(Zoom mode, Point? at = null)
    {
        if (mode == _zoom) return;
        if (mode == Zoom.Actual && _hasImage && _fullWidth > 0)
        {
            double bw = _canvas.Bounds.Width, bh = _canvas.Bounds.Height;
            var scale = Math.Min(bw / _fullWidth, bh / _fullHeight);
            double fw = _fullWidth * scale, fh = _fullHeight * scale;
            double fx = (bw - fw) / 2, fy = (bh - fh) / 2;
            if (at is Point p && p.X >= fx && p.X <= fx + fw && p.Y >= fy && p.Y <= fy + fh)
            {
                // Keep the clicked spot under the pointer.
                double u = (p.X - fx) / fw, v = (p.Y - fy) / fh;
                double aw = _fullWidth / RasterScale, ah = _fullHeight / RasterScale;
                _offset = new Point(p.X - u * aw + aw / 2 - bw / 2, p.Y - v * ah + ah / 2 - bh / 2);
            }
            else _offset = default;
        }
        _zoom = mode;
        CoreHub.Shared.Send("viewer", "setZoomActual", new { value = mode == Zoom.Actual });
        var decode = DecodeSize();
        if (decode != _decodedFor && _shownPath != "") { _decodedFor = decode; Load(_shownPath, decode); }
        Layout();
        if (_state is JsonElement s) Apply(s);
    }

    private void ToggleZoom(Point? at) => SetZoom(_zoom == Zoom.Fit ? Zoom.Actual : Zoom.Fit, at);

    // MARK: Info bar

    private void UpdateInfo(bool flash)
    {
        if (_pinInfo) { SetInfoVisible(true, false); return; }
        if (!flash) { if (_info.Text == "") SetInfoVisible(false, false); return; }
        var generation = ++_infoGeneration;
        SetInfoVisible(true, false);
        DispatcherTimer.RunOnce(() => { if (generation == _infoGeneration && !_pinInfo) SetInfoVisible(false, true); }, TimeSpan.FromSeconds(2.5));
    }

    private void SetInfoVisible(bool visible, bool animated)
    {
        var target = visible && _info.Text != "" ? 1.0 : 0.0;
        _infoBox.Transitions = animated
            ? new Transitions { new DoubleTransition { Property = OpacityProperty, Duration = TimeSpan.FromSeconds(target > 0 ? 0.15 : 0.5) } }
            : null;
        _infoBox.Opacity = target;
    }

    // MARK: Pointer and keys

    /// As NSCursor.setHiddenUntilMouseMoves: full screen hides the pointer
    /// until the mouse moves.
    private void HideCursorUntilMoved()
    {
        if (_cursorHidden) return;
        _cursorHidden = true;
        _root.Cursor = new Cursor(StandardCursorType.None);
    }

    private void ShowCursorAgain()
    {
        if (!_cursorHidden) return;
        _cursorHidden = false;
        _root.Cursor = Cursor.Default;
    }

    private void OnPressed(object? sender, PointerPressedEventArgs e)
    {
        Focus();
        var point = e.GetCurrentPoint(_canvas);
        if (!point.Properties.IsLeftButtonPressed) return;
        _dragFrom = point.Position;
        e.Pointer.Capture(_canvas);
    }

    private Point? _lastPointer;

    private void OnMoved(object? sender, PointerEventArgs e)
    {
        var p = e.GetPosition(_canvas);
        // X11 can send a move with no movement when the window changes; only
        // a real move shows the pointer again.
        if (_lastPointer is Point last && (Math.Abs(last.X - p.X) > 0.5 || Math.Abs(last.Y - p.Y) > 0.5)) ShowCursorAgain();
        _lastPointer = p;
        if (_zoom != Zoom.Actual || _dragFrom is not Point from) return;
        _offset = new Point(_offset.X + p.X - from.X, _offset.Y + p.Y - from.Y);
        _dragFrom = p;
        _canvas.Cursor = new Cursor(StandardCursorType.SizeAll);
        Layout();
    }

    private void OnWheel(object? sender, PointerWheelEventArgs e)
    {
        var ctrl = (e.KeyModifiers & KeyModifiers.Control) != 0;
        var delta = e.Delta;
        if (ctrl)
        {
            // Ctrl+wheel and the touchpad's pinch zoom in and out.
            if (delta.Y > 0 && _zoom == Zoom.Fit) SetZoom(Zoom.Actual, e.GetPosition(_canvas));
            else if (delta.Y < 0 && _zoom == Zoom.Actual) SetZoom(Zoom.Fit);
            e.Handled = true;
            return;
        }
        if (_zoom != Zoom.Actual) return;
        const double step = 60;
        _offset = new Point(_offset.X + delta.X * step, _offset.Y + delta.Y * step);
        Layout();
        e.Handled = true;
    }

    private void OnKey(object? sender, KeyEventArgs e)
    {
        if ((e.KeyModifiers & (KeyModifiers.Control | KeyModifiers.Alt | KeyModifiers.Meta)) != 0) return;
        switch (e.Key)
        {
            case Key.Left: Go("previous"); break;
            case Key.Right: Go("next"); break;
            case Key.Home: Go("first"); break;
            case Key.End: case Key.L: Go("newest"); break;
            case Key.Escape: Escape(); break;
            case Key.Space: case Key.Z: ToggleZoom(null); break;
            case Key.F: case Key.F11: SetFullScreen(!IsFullScreen); break;
            case Key.I: TogglePinInfo(); break;
            default: return;
        }
        e.Handled = true;
    }

    private static void Go(string action) => CoreHub.Shared.Send("viewer", action);

    private void Escape()
    {
        if (IsFullScreen) SetFullScreen(false);
        else if (_zoom == Zoom.Actual) SetZoom(Zoom.Fit);
    }

    private void TogglePinInfo()
    {
        _pinInfo = !_pinInfo;
        CoreHub.Shared.Send("viewer", "setPinInfo", new { value = _pinInfo });
        SetInfoVisible(_pinInfo, !_pinInfo);
    }

    // MARK: Menu

    private void BuildMenu()
    {
        _menu.Items.Clear();
        var s = _state;
        int count = s?.Int("count") ?? 0;
        int? index = s?.Int("index");
        var current = s?.Str("currentPath");
        _menu.Items.Add(Item("Previous Photo", () => Go("previous"), count > 0 && (index ?? count) > 0));
        _menu.Items.Add(Item("Next Photo", () => Go("next"), index is int i && i + 1 < count));
        _menu.Items.Add(Item("First Photo", () => Go("first"), count > 0));
        _menu.Items.Add(Item("Newest Photo", () => Go("newest"), count > 0));
        _menu.Items.Add(new Separator());
        _menu.Items.Add(Toggle("Actual Size (100%)", _zoom == Zoom.Actual, () => SetZoom(Zoom.Actual), current != null));
        _menu.Items.Add(Toggle("Fit to Window", _zoom == Zoom.Fit, () => SetZoom(Zoom.Fit), current != null));
        _menu.Items.Add(Toggle("Always Show Info Bar", _pinInfo, TogglePinInfo));
        _menu.Items.Add(Item(IsFullScreen ? "Exit Full Screen" : "Enter Full Screen", () => SetFullScreen(!IsFullScreen)));
        var displays = new MenuItem { Header = "Show on Display" };
        var here = CurrentScreen is Screen c ? KeyOf(c) : "";
        var n = 0;
        foreach (var screen in Screens.All)
        {
            n++;
            var name = string.IsNullOrWhiteSpace(screen.DisplayName) ? $"Display {n}" : screen.DisplayName;
            var label = $"{n}. {name} ({screen.Bounds.Width} × {screen.Bounds.Height})";
            var target = screen;
            displays.Items.Add(Toggle(label, KeyOf(screen) == here, () =>
            {
                LocalPrefs.Set("viewer.display", KeyOf(target));
                ShowOn(target, IsFullScreen);
            }));
        }
        _menu.Items.Add(displays);
        _menu.Items.Add(new Separator());
        _menu.Items.Add(Item("Choose Save Folder…", SessionInfo.ChooseFolder));
        _menu.Items.Add(Item("Open Folder in Files", () => Shell.Open(s?.Str("folder"))));
        _menu.Items.Add(Item("Show Photo in Files", () => Shell.Reveal(current), current != null));
        _menu.Items.Add(new Separator());
        var options = new MenuItem { Header = "Options" };
        options.Items.Add(Toggle("Jump to Each New Photo", s?.Bool("followNewShots") ?? true, () => Set("setFollowNewShots", !(s?.Bool("followNewShots") ?? true))));
        options.Items.Add(Toggle("Open in Full Screen", s?.Bool("startInFullScreen") ?? false, () => Set("setStartInFullScreen", !(s?.Bool("startInFullScreen") ?? false))));
        options.Items.Add(Toggle("Keep Display Awake", _keepAwake, () => Set("setKeepDisplayAwake", !_keepAwake)));
        options.Items.Add(new Separator());
        options.Items.Add(Header("On Opening"));
        var start = s?.Str("startMode") ?? "newest";
        options.Items.Add(Toggle("Show the Newest Photo", start == "newest", () => CoreHub.Shared.Send("viewer", "setStartMode", new { value = "newest" }), radio: true));
        options.Items.Add(Toggle("Wait for the Next Photo", start == "waitForNext", () => CoreHub.Shared.Send("viewer", "setStartMode", new { value = "waitForNext" }), radio: true));
        options.Items.Add(new Separator());
        options.Items.Add(Header("RAW+JPEG Pairs"));
        var pair = s?.Str("pairPreference") ?? "jpeg";
        options.Items.Add(Toggle("Show the JPEG (faster)", pair == "jpeg", () => CoreHub.Shared.Send("viewer", "setPairPreference", new { value = "jpeg" }), radio: true));
        options.Items.Add(Toggle("Show the RAW", pair == "raw", () => CoreHub.Shared.Send("viewer", "setPairPreference", new { value = "raw" }), radio: true));
        _menu.Items.Add(options);
    }

    private static void Set(string action, bool value) => CoreHub.Shared.Send("viewer", action, new { value });

    private static MenuItem Item(string text, Action action, bool enabled = true)
    {
        var item = new MenuItem { Header = text, IsEnabled = enabled };
        item.Click += (_, _) => action();
        return item;
    }

    private static MenuItem Toggle(string text, bool on, Action action, bool enabled = true, bool radio = false)
    {
        var item = new MenuItem
        {
            Header = text, IsChecked = on, IsEnabled = enabled,
            ToggleType = radio ? MenuItemToggleType.Radio : MenuItemToggleType.CheckBox,
        };
        item.Click += (_, _) => action();
        return item;
    }

    private static MenuItem Header(string text) => new() { Header = text, IsEnabled = false, FontSize = 12 };
}
