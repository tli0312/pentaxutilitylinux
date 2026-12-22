// The C functions of libPentaxCore.so, the Swift engine. Everything goes as
// JSON: commands in through pu_command, events out through one callback.
// See docs/BRIDGE.md.

using System.Reflection;
using System.Runtime.InteropServices;

namespace PentaxUtility.Core;

internal static partial class Native
{
    private const string Library = "PentaxCore";

    /// libPentaxCore.so and the Swift runtime sit beside the app, so the
    /// engine is loaded from there rather than from the system's paths.
    public static void UseAppFolder()
    {
        NativeLibrary.SetDllImportResolver(typeof(Native).Assembly, (name, assembly, path) =>
        {
            if (name != Library) return IntPtr.Zero;
            var file = Path.Combine(AppContext.BaseDirectory, "libPentaxCore.so");
            return File.Exists(file) && NativeLibrary.TryLoad(file, out var handle) ? handle : IntPtr.Zero;
        });
    }

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    public delegate void EventCallback(IntPtr json);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    public static extern void pu_set_callback(EventCallback? callback);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    public static extern void pu_command(byte[] json);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    public static extern void pu_set_app_version(byte[] version);

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    public static extern void pu_shutdown();

    [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
    public static extern IntPtr pu_version();

    public static byte[] Utf8Z(string text)
    {
        var bytes = System.Text.Encoding.UTF8.GetBytes(text);
        Array.Resize(ref bytes, bytes.Length + 1);
        return bytes;
    }
}
