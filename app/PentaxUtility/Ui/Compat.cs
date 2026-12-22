// A few controls the Windows app's screens use that Avalonia doesn't have by
// the same name: a spinning ring, an icon, a number box with spin buttons
// and a row of radio buttons. They keep the WinUI names and members the
// screens use, so the screens' code stays close to the Windows app's.

using Avalonia;
using Avalonia.Controls;
using Avalonia.Controls.Shapes;
using Avalonia.Media;
using Avalonia.Threading;
using Avalonia.VisualTree;

namespace PentaxUtility.Ui;

/// WinUI's ProgressRing: a turning arc.
public sealed class ProgressRing : Arc
{
    private readonly RotateTransform _turn = new();
    private readonly DispatcherTimer _timer = new() { Interval = TimeSpan.FromMilliseconds(33) };

    public ProgressRing()
    {
        Width = 16;
        Height = 16;
        StartAngle = 0;
        SweepAngle = 270;
        StrokeThickness = 2;
        Stroke = U.Accent;
        RenderTransform = _turn;
        RenderTransformOrigin = RelativePoint.Center;
        _timer.Tick += (_, _) => _turn.Angle = (_turn.Angle + 12) % 360;
        AttachedToVisualTree += (_, _) => Sync();
        DetachedFromVisualTree += (_, _) => _timer.Stop();
        PropertyChanged += (_, e) => { if (e.Property == IsVisibleProperty) Sync(); };
    }

    public bool IsActive { get => IsVisible; set => IsVisible = value; }

    private void Sync()
    {
        if (IsVisible && this.GetVisualRoot() != null) _timer.Start(); else _timer.Stop();
    }
}

/// WinUI's FontIcon with a Segoe Fluent glyph, drawn as the nearest symbol
/// from the system's fonts.
public sealed class FontIcon : TextBlock
{
    public FontIcon()
    {
        FontSize = 14;
        VerticalAlignment = Avalonia.Layout.VerticalAlignment.Center;
    }

    public string Glyph { set => Text = Icons.For(value); }
}

public static class Icons
{
    /// Segoe Fluent Icons codes used by the Windows screens, and the symbol shown for each.
    public static string For(string glyph) => glyph switch
    {
        "\uE839" => "⏚",   // plug: Tether
        "\uE714" => "◉",   // video: Live View
        "\uE946" => "ⓘ",   // info: Camera Info
        "\uE91F" => "◌",   // dotted circle: Hot Pixel Check
        "\uE9CA" => "☁",   // cloud: Sensor Dust Check
        "\uE95E" => "♥",   // health: Camera Health Log
        "\uE734" => "★",   // star: Star Focus Meter
        "\uE8B2" => "▤",   // film: Film Scanning
        "\uE7B7" => "◎",   // target: AF Fine-Tune Helper
        "\uE722" => "⊙",   // camera: Lens Test and the shoot buttons
        "\uE81E" => "≣",   // stack: Focus Stacking
        "\uF0E2" => "▦",   // grid: Pixel Shift
        "\uE7BA" => "⚠",   // warning
        "\uE711" => "✕",   // close
        "\uE72C" => "⟳",   // refresh
        "\uE74D" => "🗑",   // delete
        "\uE8B7" => "🗀",   // folder
        "\uE71E" => "🔍",  // zoom
        "\uE7AD" => "↻",   // rotate
        "\uE8AB" => "⇋",   // flip
        _ => "•",
    };
}

public enum NumberBoxSpinButtonPlacementMode { Hidden, Compact, Inline }

/// WinUI's NumberBox: a number with spin buttons, whose Value is a double.
public sealed class NumberBox : NumericUpDown
{
    public NumberBox()
    {
        MinWidth = 0;
        FormatString = "0.##";
        ParsingNumberStyle = System.Globalization.NumberStyles.Float;
    }

    protected override Type StyleKeyOverride => typeof(NumericUpDown);

    public new double Value
    {
        get => base.Value is decimal d ? (double)d : double.NaN;
        set
        {
            if (double.IsNaN(value) || double.IsInfinity(value)) { base.Value = null; return; }
            var d = (decimal)value;
            if (base.Value != d) base.Value = d;
        }
    }

    public new double Minimum { get => (double)base.Minimum; set => base.Minimum = (decimal)value; }
    public new double Maximum { get => (double)base.Maximum; set => base.Maximum = (decimal)value; }
    public double SmallChange { get => (double)Increment; set => Increment = (decimal)value; }
    public double LargeChange { get; set; }
    public NumberBoxSpinButtonPlacementMode SpinButtonPlacementMode { get; set; }
    public string? Header { get; set; }
}

/// WinUI's RadioButtons: one choice from a short list, laid out in a row.
public sealed class RadioButtons : StackPanel
{
    private static int _groups;
    private readonly string _group = "radio" + Interlocked.Increment(ref _groups);
    private readonly List<RadioButton> _buttons = new();
    private int _selected = -1;
    private bool _setting;

    public event EventHandler? SelectionChanged;

    public RadioButtons()
    {
        Orientation = Avalonia.Layout.Orientation.Horizontal;
        Spacing = 12;
    }

    public int MaxColumns { get; set; }
    public object? Header { get; set; }

    public IEnumerable<string>? ItemsSource
    {
        set
        {
            Children.Clear();
            _buttons.Clear();
            foreach (var label in value ?? Array.Empty<string>())
            {
                var index = _buttons.Count;
                var b = new RadioButton { Content = label, GroupName = _group, MinWidth = 0 };
                b.IsCheckedChanged += (_, _) =>
                {
                    if (_setting || b.IsChecked != true) return;
                    _selected = index;
                    SelectionChanged?.Invoke(this, EventArgs.Empty);
                };
                _buttons.Add(b);
                Children.Add(b);
            }
            SelectedIndex = _selected;
        }
    }

    public int SelectedIndex
    {
        get => _selected;
        set
        {
            _selected = value;
            _setting = true;
            for (int i = 0; i < _buttons.Count; i++) _buttons[i].IsChecked = i == value;
            _setting = false;
        }
    }
}
