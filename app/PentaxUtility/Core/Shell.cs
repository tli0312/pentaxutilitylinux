// Opening folders and files in the file manager, and choosing files and
// folders, on Linux: the freedesktop file manager call, xdg-open, and
// Avalonia's pickers (the desktop's own file chooser where it offers one).

using System.Diagnostics;
using Avalonia.Platform.Storage;

namespace PentaxUtility.Core;

public static class Shell
{
    /// Paths are shown as they are on Linux.
    public static string Native(string path) => path;

    /// Shows a file selected in the file manager (Files, Dolphin, Nemo and
    /// others answer the freedesktop FileManager1 call), or opens a folder.
    public static void Reveal(string? path)
    {
        if (string.IsNullOrEmpty(path)) return;
        try
        {
            if (File.Exists(path))
            {
                var uri = new Uri(path).AbsoluteUri;
                if (Run("gdbus", "call", "--session", "--dest", "org.freedesktop.FileManager1",
                        "--object-path", "/org/freedesktop/FileManager1",
                        "--method", "org.freedesktop.FileManager1.ShowItems", $"['{uri.Replace("'", "%27")}']", ""))
                    return;
                Run("xdg-open", Path.GetDirectoryName(path) ?? path);
            }
            else if (Directory.Exists(path))
            {
                Run("xdg-open", path);
            }
        }
        catch { }
    }

    /// Opens a file, folder or web address with the desktop's default app.
    public static void Open(string? path)
    {
        if (string.IsNullOrEmpty(path)) return;
        try { Run("xdg-open", path); } catch { }
    }

    /// Starts a program and waits a little for it to fail; true when it ran
    /// and, if it ended quickly, ended well.
    private static bool Run(string file, params string[] args)
    {
        var info = new ProcessStartInfo(file) { UseShellExecute = false, RedirectStandardOutput = true, RedirectStandardError = true };
        foreach (var a in args) info.ArgumentList.Add(a);
        try
        {
            var p = Process.Start(info);
            if (p == null) return false;
            if (p.WaitForExit(3000)) return p.ExitCode == 0;
            return true;
        }
        catch { return false; }
    }

    private static IStorageProvider? Storage => App.Main?.StorageProvider;

    public static async Task<string?> PickFolder(string? start = null)
    {
        if (Storage is not IStorageProvider sp) return null;
        var options = new FolderPickerOpenOptions { Title = "Choose a Folder", AllowMultiple = false };
        var startPath = start ?? Environment.GetFolderPath(Environment.SpecialFolder.MyPictures);
        if (!string.IsNullOrEmpty(startPath) && Directory.Exists(startPath))
            options.SuggestedStartLocation = await sp.TryGetFolderFromPathAsync(startPath);
        var folders = await sp.OpenFolderPickerAsync(options);
        return folders.Count > 0 ? folders[0].TryGetLocalPath() : null;
    }

    public static readonly string[] PhotoTypes = { ".jpg", ".jpeg", ".pef", ".dng", ".png", ".tif", ".tiff" };
    public static readonly string[] RawTypes = { ".pef", ".dng" };

    /// File type filters match upper and lower case, since cameras write .JPG and .PEF.
    private static FilePickerFileType Types(string name, IEnumerable<string> extensions)
    {
        var patterns = extensions.SelectMany(e => new[] { "*" + e.ToLowerInvariant(), "*" + e.ToUpperInvariant() }).Distinct().ToList();
        return new FilePickerFileType(name) { Patterns = patterns };
    }

    public static async Task<List<string>> PickFiles(IEnumerable<string> types, bool multiple)
    {
        if (Storage is not IStorageProvider sp) return new List<string>();
        var options = new FilePickerOpenOptions
        {
            Title = multiple ? "Choose Photos" : "Choose a Photo",
            AllowMultiple = multiple,
            FileTypeFilter = new[] { Types("Photos", types) },
        };
        var pictures = Environment.GetFolderPath(Environment.SpecialFolder.MyPictures);
        if (Directory.Exists(pictures)) options.SuggestedStartLocation = await sp.TryGetFolderFromPathAsync(pictures);
        var files = await sp.OpenFilePickerAsync(options);
        return files.Select(f => f.TryGetLocalPath()).Where(p => p != null).Select(p => p!).ToList();
    }

    /// A stacking app: a program, an AppImage, or an installed app's .desktop
    /// file (in /usr/share/applications), which the engine starts with gio launch.
    public static async Task<string?> PickApp()
    {
        if (Storage is not IStorageProvider sp) return null;
        var options = new FilePickerOpenOptions { Title = "Choose the Stacking App", AllowMultiple = false };
        const string apps = "/usr/share/applications";
        if (Directory.Exists(apps)) options.SuggestedStartLocation = await sp.TryGetFolderFromPathAsync(apps);
        var files = await sp.OpenFilePickerAsync(options);
        return files.Count > 0 ? files[0].TryGetLocalPath() : null;
    }

    public static async Task<string?> SaveFile(string suggestedName, string typeName, string extension)
    {
        if (Storage is not IStorageProvider sp) return null;
        var options = new FilePickerSaveOptions
        {
            Title = "Save",
            SuggestedFileName = suggestedName,
            DefaultExtension = extension.TrimStart('.'),
            FileTypeChoices = new[] { Types(typeName, new[] { extension }) },
            ShowOverwritePrompt = true,
        };
        var documents = Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments);
        if (Directory.Exists(documents)) options.SuggestedStartLocation = await sp.TryGetFolderFromPathAsync(documents);
        var file = await sp.SaveFilePickerAsync(options);
        return file?.TryGetLocalPath();
    }

    /// A program's display name for Focus Stacking: a .desktop file's Name=.
    public static string AppName(string path)
    {
        if (path.EndsWith(".desktop", StringComparison.OrdinalIgnoreCase))
        {
            try
            {
                foreach (var line in File.ReadLines(path))
                    if (line.StartsWith("Name=")) return line[5..].Trim();
            }
            catch { }
        }
        return Path.GetFileNameWithoutExtension(path);
    }
}
