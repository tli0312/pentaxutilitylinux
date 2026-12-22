// Entry point: starts Avalonia with the desktop lifetime. Crashes and the
// first steps of start-up are noted beside the engine's logs.

using Avalonia;

namespace PentaxUtility;

public static class Program
{
    private static int _firstChance;

    [STAThread]
    public static int Main(string[] args)
    {
        AppDomain.CurrentDomain.UnhandledException += (_, e) => WriteCrash(e.ExceptionObject?.ToString());
        // The first few exceptions of each run go in startup.txt, so a crash
        // that skips the handlers still leaves its cause.
        AppDomain.CurrentDomain.FirstChanceException += (_, e) =>
        {
            if (_firstChance++ < 20) Mark("exception: " + e.Exception.GetType().Name + ": " + e.Exception.Message.Replace('\n', ' '));
        };
        Mark("started", fresh: true);
        Core.Native.UseAppFolder();
        try
        {
            return BuildAvaloniaApp().StartWithClassicDesktopLifetime(args);
        }
        catch (Exception e)
        {
            WriteCrash(e.ToString());
            throw;
        }
    }

    public static AppBuilder BuildAvaloniaApp() =>
        AppBuilder.Configure<App>()
            .UsePlatformDetect()
            .WithInterFont()
            .With(new X11PlatformOptions { WmClass = "PentaxUtility" })
            .LogToTrace();

    private static string LogFolder => Core.Folders.Logs;

    /// Notes how far start-up got, in startup.txt beside the logs, so a
    /// window that closes on start says where.
    public static void Mark(string step, bool fresh = false)
    {
        try
        {
            Directory.CreateDirectory(LogFolder);
            var line = $"{DateTime.Now:HH:mm:ss.fff} {step}\n";
            var file = Path.Combine(LogFolder, "startup.txt");
            if (fresh) File.WriteAllText(file, line); else File.AppendAllText(file, line);
        }
        catch { }
    }

    /// Notes a crash in ~/.local/state/PentaxUtility/Logs/crash.txt, beside
    /// the engine's logs, for when the window can't show anything.
    public static void WriteCrash(string? text)
    {
        try
        {
            Directory.CreateDirectory(LogFolder);
            File.AppendAllText(Path.Combine(LogFolder, "crash.txt"), $"{DateTime.Now:yyyy-MM-dd HH:mm:ss} PentaxUtility {App.FullVersion}\n{text}\n\n");
        }
        catch { }
    }
}
