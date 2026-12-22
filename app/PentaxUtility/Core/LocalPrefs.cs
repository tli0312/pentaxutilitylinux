// The window's own choices (which tool shows, the viewer's display), kept in
// ~/.config/PentaxUtility/window.json. The engine keeps everything else.

using System.Text.Json;

namespace PentaxUtility.Core;

public static class LocalPrefs
{
    private static readonly string FilePath = Path.Combine(Folders.Config, "window.json");
    private static Dictionary<string, string>? _values;

    private static Dictionary<string, string> Values
    {
        get
        {
            if (_values != null) return _values;
            try { if (File.Exists(FilePath)) _values = JsonSerializer.Deserialize<Dictionary<string, string>>(File.ReadAllText(FilePath)); }
            catch { }
            return _values ??= new Dictionary<string, string>();
        }
    }

    public static string? Get(string key) => Values.TryGetValue(key, out var v) ? v : null;

    public static void Set(string key, string? value)
    {
        if (value == null) Values.Remove(key); else Values[key] = value;
        try
        {
            Directory.CreateDirectory(Folders.Config);
            File.WriteAllText(FilePath, JsonSerializer.Serialize(Values));
        }
        catch { }
    }
}

/// The XDG folders the engine uses too (CameraKitLinux's AppFolders).
public static class Folders
{
    private static string Xdg(string variable, string fallback)
    {
        var v = Environment.GetEnvironmentVariable(variable);
        var home = Environment.GetEnvironmentVariable("HOME") ?? Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
        return !string.IsNullOrEmpty(v) && v.StartsWith('/') ? v : Path.Combine(home, fallback);
    }

    public static string Config => Path.Combine(Xdg("XDG_CONFIG_HOME", ".config"), "PentaxUtility");
    public static string Logs => Path.Combine(Xdg("XDG_STATE_HOME", ".local/state"), "PentaxUtility", "Logs");
}
