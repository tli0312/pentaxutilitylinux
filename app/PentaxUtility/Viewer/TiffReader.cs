// Reads the TIFF files that the viewer shows. Windows decodes TIFF itself;
// Avalonia's decoder doesn't, so this reads the kinds PentaxUtility and most
// raw converters write: one image, 8 or 16 bits, grey, RGB or RGBA, in strips
// or tiles, uncompressed, Deflate or LZW, with or without a predictor.

using System.Buffers.Binary;
using System.IO.Compression;
using Avalonia;
using Avalonia.Media.Imaging;
using Avalonia.Platform;

namespace PentaxUtility.Pages;

public static class TiffReader
{
    public static bool IsTiff(string path)
    {
        try
        {
            using var f = File.OpenRead(path);
            Span<byte> head = stackalloc byte[4];
            if (f.Read(head) < 4) return false;
            return (head[0] == 'I' && head[1] == 'I' && head[2] == 42 && head[3] == 0) ||
                   (head[0] == 'M' && head[1] == 'M' && head[2] == 0 && head[3] == 42);
        }
        catch { return false; }
    }

    /// The picture, scaled down so its longer side is at most `maxSide` when
    /// that is above zero; null with the reason when it can't be read.
    public static Bitmap? Read(string path, int maxSide, out string? failure)
    {
        failure = null;
        byte[] data = File.ReadAllBytes(path);
        bool le = data[0] == 'I';
        uint U32(long at) => le ? BinaryPrimitives.ReadUInt32LittleEndian(data.AsSpan((int)at)) : BinaryPrimitives.ReadUInt32BigEndian(data.AsSpan((int)at));
        ushort U16(long at) => le ? BinaryPrimitives.ReadUInt16LittleEndian(data.AsSpan((int)at)) : BinaryPrimitives.ReadUInt16BigEndian(data.AsSpan((int)at));

        long ifd = U32(4);
        int count = U16(ifd);
        var tags = new Dictionary<int, uint[]>();
        for (int n = 0; n < count; n++)
        {
            long e = ifd + 2 + n * 12;
            int tag = U16(e), type = U16(e + 2);
            uint num = U32(e + 4);
            int size = type == 3 ? 2 : type == 4 ? 4 : type == 1 ? 1 : 0;
            if (size == 0 || num > 1_000_000) continue;
            long at = size * num <= 4 ? e + 8 : U32(e + 8);
            var values = new uint[num];
            for (int i = 0; i < num; i++)
                values[i] = size == 2 ? U16(at + i * 2) : size == 4 ? U32(at + i * 4) : data[at + i];
            tags[tag] = values;
        }
        uint Tag(int t, uint fallback = 0) => tags.TryGetValue(t, out var v) && v.Length > 0 ? v[0] : fallback;

        int width = (int)Tag(256), height = (int)Tag(257);
        int bits = (int)Tag(258, 1), compression = (int)Tag(259, 1), photometric = (int)Tag(262, 2);
        int samples = (int)Tag(277, 1), planar = (int)Tag(284, 1), predictor = (int)Tag(317, 1);
        if (width <= 0 || height <= 0) { failure = "The TIFF has no size."; return null; }
        if (bits != 8 && bits != 16) { failure = $"TIFFs of {bits} bits aren't supported."; return null; }
        if (planar != 1) { failure = "Planar TIFFs aren't supported."; return null; }
        if (compression is not (1 or 5 or 8 or 32946)) { failure = "This TIFF's compression isn't supported."; return null; }
        if (photometric is not (0 or 1 or 2)) { failure = "This TIFF's colour type isn't supported."; return null; }
        if (photometric == 2 && samples < 3) { failure = "This TIFF has too few colour channels."; return null; }

        int bytesPer = bits / 8, rowBytes = width * samples * bytesPer;
        bool tiled = tags.ContainsKey(322);
        int tileW = tiled ? (int)Tag(322) : width;
        int tileH = tiled ? (int)Tag(323) : (int)Math.Min(Tag(278, (uint)height), (uint)height);
        var offsets = tags.GetValueOrDefault(tiled ? 324 : 273) ?? Array.Empty<uint>();
        var counts = tags.GetValueOrDefault(tiled ? 325 : 279) ?? Array.Empty<uint>();
        if (offsets.Length == 0 || offsets.Length != counts.Length) { failure = "The TIFF's image data is missing."; return null; }

        var pixels = new byte[(long)rowBytes * height];
        int across = (width + tileW - 1) / tileW;
        int blockRow = tileW * samples * bytesPer;
        for (int b = 0; b < offsets.Length; b++)
        {
            if (offsets[b] + (long)counts[b] > data.Length) { failure = "The TIFF is cut short."; return null; }
            var raw = data.AsSpan((int)offsets[b], (int)counts[b]);
            int x0 = tiled ? b % across * tileW : 0, y0 = tiled ? b / across * tileH : b * tileH;
            int rows = Math.Min(tileH, height - y0);
            if (rows <= 0) continue;
            var block = compression switch
            {
                1 => raw.ToArray(),
                8 or 32946 => Inflate(raw),
                _ => Lzw(raw, blockRow * tileH),
            };
            if (predictor == 2) Undo(block, blockRow, tileW, samples, bytesPer, le, Math.Min(tileH, block.Length / Math.Max(1, blockRow)));
            int copy = Math.Min(tileW, width - x0) * samples * bytesPer;
            for (int r = 0; r < rows && (long)(r + 1) * blockRow <= block.Length; r++)
                Buffer.BlockCopy(block, r * blockRow, pixels, (y0 + r) * rowBytes + x0 * samples * bytesPer, copy);
        }

        // Scaled by whole steps, for a picture no larger than needed.
        int step = maxSide > 0 ? Math.Max(1, (int)Math.Ceiling(Math.Max(width, height) / (double)maxSide)) : 1;
        int ow = Math.Max(1, width / step), oh = Math.Max(1, height / step);
        var bgra = new byte[ow * oh * 4];
        for (int y = 0; y < oh; y++)
        for (int x = 0; x < ow; x++)
        {
            long at = (long)(y * step) * rowBytes + (long)(x * step) * samples * bytesPer;
            byte S(int c) => bytesPer == 1 ? pixels[at + c] : (le ? pixels[at + c * 2 + 1] : pixels[at + c * 2]);
            byte r, g, bl;
            if (photometric == 2) { r = S(0); g = S(1); bl = S(2); }
            else { r = g = bl = photometric == 0 ? (byte)(255 - S(0)) : S(0); }
            int o = (y * ow + x) * 4;
            bgra[o] = bl; bgra[o + 1] = g; bgra[o + 2] = r; bgra[o + 3] = 255;
        }
        var bitmap = new WriteableBitmap(new PixelSize(ow, oh), new Vector(96, 96), PixelFormat.Bgra8888, AlphaFormat.Opaque);
        using (var locked = bitmap.Lock())
            for (int y = 0; y < oh; y++)
                System.Runtime.InteropServices.Marshal.Copy(bgra, y * ow * 4, locked.Address + y * locked.RowBytes, ow * 4);
        return bitmap;
    }

    private static byte[] Inflate(ReadOnlySpan<byte> raw)
    {
        using var input = new MemoryStream(raw.ToArray());
        using var z = new ZLibStream(input, CompressionMode.Decompress);
        using var output = new MemoryStream();
        z.CopyTo(output);
        return output.ToArray();
    }

    /// TIFF's LZW: codes of 9 to 12 bits, most significant bit first, with the
    /// code width growing one entry early.
    private static byte[] Lzw(ReadOnlySpan<byte> raw, int expected)
    {
        var output = new List<byte>(expected);
        var table = new List<byte[]>(4096);
        void Reset() { table.Clear(); for (int i = 0; i < 256; i++) table.Add(new[] { (byte)i }); table.Add(Array.Empty<byte>()); table.Add(Array.Empty<byte>()); }
        Reset();
        int bitPos = 0, width = 9;
        byte[]? previous = null;
        while (true)
        {
            if ((bitPos + width + 7) / 8 > raw.Length) break;
            int code = 0;
            for (int i = 0; i < width; i++, bitPos++)
                code = (code << 1) | ((raw[bitPos >> 3] >> (7 - (bitPos & 7))) & 1);
            if (code == 257) break;
            if (code == 256) { Reset(); width = 9; previous = null; continue; }
            byte[] entry;
            if (code < table.Count) entry = table[code];
            else if (previous != null) { entry = new byte[previous.Length + 1]; previous.CopyTo(entry, 0); entry[^1] = previous[0]; }
            else break;
            output.AddRange(entry);
            if (previous != null)
            {
                var add = new byte[previous.Length + 1];
                previous.CopyTo(add, 0);
                add[^1] = entry[0];
                table.Add(add);
            }
            previous = entry;
            if (table.Count + 1 >= 1 << width && width < 12) width++;
        }
        return output.ToArray();
    }

    private static void Undo(byte[] block, int rowBytes, int width, int samples, int bytesPer, bool le, int rows)
    {
        for (int r = 0; r < rows; r++)
        {
            int start = r * rowBytes;
            if (bytesPer == 1)
                for (int i = samples; i < width * samples; i++) block[start + i] += block[start + i - samples];
            else
                for (int i = samples; i < width * samples; i++)
                {
                    int a = start + i * 2, b = start + (i - samples) * 2;
                    ushort cur = le ? (ushort)(block[a] | block[a + 1] << 8) : (ushort)(block[a] << 8 | block[a + 1]);
                    ushort prev = le ? (ushort)(block[b] | block[b + 1] << 8) : (ushort)(block[b] << 8 | block[b + 1]);
                    ushort sum = (ushort)(cur + prev);
                    if (le) { block[a] = (byte)sum; block[a + 1] = (byte)(sum >> 8); }
                    else { block[a] = (byte)(sum >> 8); block[a + 1] = (byte)sum; }
                }
        }
    }
}
