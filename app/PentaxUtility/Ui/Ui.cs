// Small helpers for building the interface in code: text, buttons, rows and
// sections in the app's usual look (the Mac app's SwiftUI layouts, drawn
// with Avalonia's Fluent controls, as the Windows app draws them with WinUI's).

using Avalonia;
using Avalonia.Controls;
using Avalonia.Controls.Shapes;
using Avalonia.Layout;
using Avalonia.Media;
using Avalonia.Media.Imaging;
using Avalonia.Styling;

namespace PentaxUtility.Ui;

public static class U
{
    private static bool Dark => Application.Current?.ActualThemeVariant == ThemeVariant.Dark;

    public static IBrush Secondary => Dark ? Rgb(255, 255, 255, 160) : Rgb(0, 0, 0, 150);
    public static IBrush Primary => Dark ? Rgb(255, 255, 255, 230) : Rgb(0, 0, 0, 228);
    public static IBrush Accent => Rgb(0, 120, 212);
    public static IBrush CardBackground => Dark ? Rgb(255, 255, 255, 13) : Rgb(255, 255, 255, 179);
    public static IBrush CardStroke => Dark ? Rgb(255, 255, 255, 26) : Rgb(0, 0, 0, 26);
    public static IBrush SubtleFill => Dark ? Rgb(255, 255, 255, 15) : Rgb(0, 0, 0, 10);

    public static SolidColorBrush Rgb(byte r, byte g, byte b, byte a = 255) => new(Color.FromArgb(a, r, g, b));
    public static readonly SolidColorBrush Green = Rgb(52, 199, 89);
    public static readonly SolidColorBrush Yellow = Rgb(255, 204, 0);
    public static readonly SolidColorBrush Orange = Rgb(255, 149, 0);
    public static readonly SolidColorBrush Red = Rgb(255, 59, 48);
    public static readonly SolidColorBrush Gray = Rgb(142, 142, 147);
    public static readonly SolidColorBrush Blue = Rgb(10, 132, 255);
    public static readonly SolidColorBrush OrangeTint = Rgb(255, 149, 0, 31);

    public static readonly FontFamily Mono = new("DejaVu Sans Mono, Ubuntu Mono, Liberation Mono, monospace");

    public static TextBlock Text(string text = "", double size = 14, bool secondary = false, bool bold = false, bool wrap = true,
        bool mono = false, bool select = false)
    {
        var t = select ? new SelectableTextBlock() : new TextBlock();
        t.Text = text;
        t.FontSize = size;
        t.TextWrapping = wrap ? TextWrapping.Wrap : TextWrapping.NoWrap;
        if (!wrap) t.TextTrimming = TextTrimming.CharacterEllipsis;
        if (secondary) t.Foreground = Secondary;
        if (bold) t.FontWeight = FontWeight.SemiBold;
        if (mono) t.FontFamily = Mono;
        return t;
    }

    public static TextBlock Title(string text) => Text(text, 20, bold: true);
    public static TextBlock Heading(string text) => Text(text, 15, bold: true);
    public static TextBlock Callout(string text = "") => Text(text, 13, secondary: true);
    public static TextBlock Caption(string text = "") => Text(text, 12, secondary: true);

    public static Button Button(string label, Action click, bool accent = false, string? tip = null)
    {
        var b = new Button { Content = label };
        b.Click += (_, _) => click();
        if (accent) b.Classes.Add("accent");
        if (tip != null) ToolTip.SetTip(b, tip);
        return b;
    }

    public static Button IconButton(string glyph, Action click, string? tip = null, string? label = null)
    {
        var content = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 6 };
        content.Children.Add(new FontIcon { Glyph = glyph, FontSize = 14 });
        if (label != null) content.Children.Add(new TextBlock { Text = label, VerticalAlignment = VerticalAlignment.Center });
        var b = new Button { Content = content };
        b.Click += (_, _) => click();
        if (tip != null) ToolTip.SetTip(b, tip);
        return b;
    }

    public static Button Borderless(string glyph, Action click, string? tip = null)
    {
        var b = IconButton(glyph, click, tip);
        b.Background = Brushes.Transparent;
        b.BorderThickness = new Thickness(0);
        return b;
    }

    public static CheckBox Check(string label, bool value, Action<bool> changed, string? tip = null)
    {
        var c = new CheckBox { Content = label, IsChecked = value, MinWidth = 0 };
        c.IsCheckedChanged += (_, _) => { if (!c.Tag.IsUpdating()) changed(c.IsChecked == true); };
        if (tip != null) ToolTip.SetTip(c, tip);
        return c;
    }

    /// Sets a box's state from the engine without sending it back.
    public static void SetQuietly(this CheckBox c, bool value)
    {
        if (c.IsChecked == value) return;
        c.Tag = Updating.Token;
        c.IsChecked = value;
        c.Tag = null;
    }

    public static StackPanel V(double spacing = 8, params Control[] children)
    {
        var s = new StackPanel { Orientation = Orientation.Vertical, Spacing = spacing };
        foreach (var c in children) s.Children.Add(c);
        return s;
    }

    public static StackPanel H(double spacing = 8, params Control[] children)
    {
        var s = new StackPanel { Orientation = Orientation.Horizontal, Spacing = spacing, VerticalAlignment = VerticalAlignment.Center };
        foreach (var c in children)
        {
            if (c.VerticalAlignment == VerticalAlignment.Stretch) c.VerticalAlignment = VerticalAlignment.Center;
            s.Children.Add(c);
        }
        return s;
    }

    /// A row with `left` on the left and `right` pushed to the right edge.
    public static Grid Spread(Control left, Control? right = null)
    {
        var g = new Grid { ColumnSpacing = 10 };
        g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        g.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        left.VerticalAlignment = VerticalAlignment.Center;
        g.Children.Add(left);
        if (right != null)
        {
            Grid.SetColumn(right, 1);
            right.VerticalAlignment = VerticalAlignment.Center;
            g.Children.Add(right);
        }
        return g;
    }

    public static Border Card(Control child, double padding = 12)
    {
        return new Border
        {
            Child = child,
            Padding = new Thickness(padding),
            CornerRadius = new CornerRadius(8),
            Background = CardBackground,
            BorderBrush = CardStroke,
            BorderThickness = new Thickness(1),
        };
    }

    /// A control with its label above it, as WinUI's Header shows it.
    public static StackPanel Field(string label, Control control)
    {
        var panel = V(4, Text(label, 13), control);
        panel.VerticalAlignment = VerticalAlignment.Bottom;
        return panel;
    }

    public static Border Divider() => new() { Height = 1, Background = CardStroke, Margin = new Thickness(0, 4, 0, 4) };

    public static Ellipse Dot(IBrush fill, double size = 11) => new() { Width = size, Height = size, Fill = fill };

    public static ProgressRing Spinner() => new() { IsActive = true, Width = 16, Height = 16 };

    public static ScrollViewer Scroll(Control content, double padding = 18)
    {
        content.Margin = new Thickness(padding);
        return new ScrollViewer
        {
            Content = content,
            VerticalScrollBarVisibility = Avalonia.Controls.Primitives.ScrollBarVisibility.Auto,
            HorizontalScrollBarVisibility = Avalonia.Controls.Primitives.ScrollBarVisibility.Disabled,
        };
    }

    /// A two-column grid of label and value rows, like SwiftUI's Grid.
    public static Grid Facts(IEnumerable<(string label, Control value)> rows, double labelWidth = 0)
    {
        var g = new Grid { ColumnSpacing = 16, RowSpacing = 6 };
        g.ColumnDefinitions.Add(new ColumnDefinition { Width = labelWidth > 0 ? new GridLength(labelWidth) : GridLength.Auto });
        g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        int r = 0;
        foreach (var (label, value) in rows)
        {
            g.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
            var l = Text(label, secondary: true);
            Grid.SetRow(l, r);
            g.Children.Add(l);
            Grid.SetRow(value, r);
            Grid.SetColumn(value, 1);
            g.Children.Add(value);
            r++;
        }
        return g;
    }

    public static (string, Control) Row(string label, string? value, bool select = true) =>
        (label, Text(value ?? "–", select: select));

    /// A picture file read whole into memory, so the engine can write the
    /// same file again for the next result without the old one being shown.
    public static Bitmap? Bitmap(string? path)
    {
        if (string.IsNullOrEmpty(path) || !File.Exists(path)) return null;
        try
        {
            using var stream = new MemoryStream(File.ReadAllBytes(path));
            return new Bitmap(stream);
        }
        catch { return null; }
    }

    public static Task<Bitmap?> BitmapFromBytes(byte[] bytes)
    {
        try
        {
            using var stream = new MemoryStream(bytes);
            return Task.FromResult<Bitmap?>(new Bitmap(stream));
        }
        catch { return Task.FromResult<Bitmap?>(null); }
    }

    public static string Bytes(double bytes)
    {
        string[] units = { "bytes", "KB", "MB", "GB", "TB" };
        int i = 0;
        while (bytes >= 1000 && i < units.Length - 1) { bytes /= 1000; i++; }
        return i == 0 ? $"{bytes:0} {units[i]}" : $"{bytes:0.#} {units[i]}";
    }

    public static string Signed(int value) => value > 0 ? $"+{value}" : value < 0 ? $"−{-value}" : "0";

    public static void Collapse(this Control e, bool hidden) => e.IsVisible = !hidden;
    public static void Show(this Control e, bool shown) => e.IsVisible = shown;
}

/// Marks a control that is being set from the engine, so its change event
/// doesn't send the value straight back.
public sealed class Updating
{
    public static readonly Updating Token = new();
}

public static class UpdatingExtensions
{
    public static bool IsUpdating(this object? tag) => ReferenceEquals(tag, Updating.Token);
}
