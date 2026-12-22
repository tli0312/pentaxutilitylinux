// The app: the Fluent theme, following the desktop's light or dark setting,
// and the main window.

using Avalonia;
using Avalonia.Controls;
using Avalonia.Controls.ApplicationLifetimes;
using Avalonia.Styling;
using Avalonia.Themes.Fluent;
using PentaxUtility.Core;

namespace PentaxUtility;

public sealed class App : Application
{
    public static MainWindow? Main { get; private set; }
    public static string Version =>
        typeof(App).Assembly.GetName().Version is Version v ? $"{v.Major}.{v.Minor}.{v.Build}" : "1.0";

    public override void Initialize()
    {
        Styles.Add(new FluentTheme());
        RequestedThemeVariant = ThemeVariant.Default;
        Name = "PentaxUtility";
    }

    public override void OnFrameworkInitializationCompleted()
    {
        if (ApplicationLifetime is IClassicDesktopStyleApplicationLifetime desktop)
        {
            try
            {
                Program.Mark("launched");
                var window = new MainWindow();
                Main = window;
                desktop.MainWindow = window;
                desktop.ShutdownMode = ShutdownMode.OnMainWindowClose;
                Program.Mark("window made");
                CoreHub.Shared.Start(Version);
                Program.Mark("engine started");
                window.Started();
                Program.Mark("window shown");
            }
            catch (Exception e)
            {
                Program.WriteCrash(e.ToString());
                throw;
            }
        }
        base.OnFrameworkInitializationCompleted();
    }
}
