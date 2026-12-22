// Dropping files from the file manager onto a tool, as the Mac's drop areas take them.

using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Platform.Storage;

namespace PentaxUtility.Ui;

public static class Drops
{
    /// Takes files (and, with `folders`, folders) whose type is in `types`.
    public static void Accept(Control target, IEnumerable<string>? types, Action<List<string>> dropped, bool folders = false)
    {
        var wanted = types?.Select(t => t.ToLowerInvariant()).ToHashSet();
        DragDrop.SetAllowDrop(target, true);
        target.AddHandler(DragDrop.DragOverEvent, (_, e) =>
        {
            e.DragEffects = e.Data.Contains(DataFormats.Files) ? DragDropEffects.Copy : DragDropEffects.None;
        });
        target.AddHandler(DragDrop.DropEvent, (_, e) =>
        {
            var items = e.Data.GetFiles();
            if (items == null) return;
            var paths = new List<string>();
            foreach (var item in items)
            {
                var path = item.TryGetLocalPath();
                if (path == null) continue;
                if (item is IStorageFolder && folders) paths.Add(path);
                else if (item is IStorageFile && (wanted == null || wanted.Contains(Path.GetExtension(path).ToLowerInvariant())))
                    paths.Add(path);
            }
            if (paths.Count > 0) dropped(paths);
        });
    }
}
