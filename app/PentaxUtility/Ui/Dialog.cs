// A small modal dialog over the main window, standing in for WinUI's
// ContentDialog: a title, any content and up to two buttons.

using Avalonia;
using Avalonia.Controls;
using Avalonia.Layout;

namespace PentaxUtility.Ui;

public static class Dialog
{
    /// True when the primary button was pressed.
    public static async Task<bool> Ask(string title, Control content, string primary, string? close = "Cancel")
    {
        var window = new Window
        {
            Title = title,
            Width = 440,
            SizeToContent = SizeToContent.Height,
            CanResize = false,
            ShowInTaskbar = false,
            WindowStartupLocation = WindowStartupLocation.CenterOwner,
        };
        var result = false;
        var ok = U.Button(primary, () => { result = true; window.Close(); }, accent: true);
        ok.IsDefault = true;
        var buttons = U.H(8);
        buttons.HorizontalAlignment = HorizontalAlignment.Right;
        if (close != null)
        {
            var cancel = U.Button(close, window.Close);
            cancel.IsCancel = true;
            buttons.Children.Add(cancel);
        }
        else ok.IsCancel = true;
        buttons.Children.Add(ok);
        window.Content = new Border { Padding = new Thickness(20), Child = U.V(14, U.Text(title, 17, bold: true), content, buttons) };
        if (App.Main is Window owner) await window.ShowDialog(owner);
        else window.Show();
        return result;
    }
}
