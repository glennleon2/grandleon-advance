// The few System.Drawing types the DS movie decoder hands its pictures over in.
// They stand in for the system's graphics library, which Linux and macOS lack.

using System;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;

namespace System.Drawing
{
    public struct Rectangle
    {
        public Rectangle(int x, int y, int width, int height) { }
    }

    public struct Color
    {
        int argb;

        public static Color FromArgb(int red, int green, int blue)
        {
            return new Color { argb = 255 << 24 | red << 16 | green << 8 | blue };
        }

        public int ToArgb() { return argb; }
    }

    // A picture of 32-bit pixels, always locked and read as a whole.
    public sealed class Bitmap : IDisposable
    {
        public readonly int Width, Height;
        public readonly int[] Pixels;
        GCHandle pinned;

        public Bitmap(int width, int height)
        {
            Width = width;
            Height = height;
            Pixels = new int[width * height];
        }

        public BitmapData LockBits(Rectangle area, ImageLockMode mode, PixelFormat format)
        {
            pinned = GCHandle.Alloc(Pixels, GCHandleType.Pinned);
            return new BitmapData { Scan0 = pinned.AddrOfPinnedObject(), Stride = Width * 4 };
        }

        public void UnlockBits(BitmapData data) { pinned.Free(); }

        public void Dispose() { }
    }
}

namespace System.Drawing.Imaging
{
    public enum ImageLockMode { WriteOnly }

    public enum PixelFormat { Format32bppArgb }

    public sealed class BitmapData
    {
        public IntPtr Scan0;
        public int Stride;
    }
}
