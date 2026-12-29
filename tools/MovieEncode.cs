// Encoder for the native movie format (docs/movie-playback.md).
//
// Reads planar YCoCg 4:2:0 pictures and mono PCM, and writes the stream that
// src/movie/movie_decode.c plays. Every reconstruction step here is the decoder's
// own integer arithmetic, so the encoder's pictures are the decoder's pictures.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Threading.Tasks;

static class MovieEncode
{
    const int Stride = 240, Width = 240, Height = 144, ChromaTop = Height;
    const int PlaneRows = Height + Height / 2, FrameBytes = Stride * PlaneRows;
    const int Columns = Width / 16, Rows = Height / 16;
    const int PixelMax = 248;                 // full brightness, with room for the player's dither
    const int CodeBits = 11, EscapeToken = 0, MaxLevel = 31;
    const int MvSymbols = 128, MvEscape = 127, MvBias = 63;
    const int ModeSkip = 0, ModeInter = 1, ModeSplit = 2, ModeIntra = 3, ModePattern = 4;
    const int ModeSymbols = 2 * (1 + 4 * 64);  // each with and without clamped colours
    const int VisibleRows = 134;
    const int Pictures = 4;                   // decoded pictures the player holds
    const int References = Pictures - 1;      // and those of them a block may be moved from

    static readonly int[] Zigzag = {
        0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5,
        12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
        35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
        58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63 };
    static readonly double[,] Forward = new double[8, 8];
    static readonly double[] Norm = new double[8];

    static void InitTransform()
    {
        for (int u = 0; u < 8; u++) {
            var x = new int[8];
            x[u] = 1 << 12;
            var y = new int[8];
            Inverse(x, 0, 1, y, 0, 1);
            double sum = 0;
            for (int i = 0; i < 8; i++) sum += (double)y[i] * y[i];
            Norm[u] = Math.Sqrt(sum) / 4096;
            for (int i = 0; i < 8; i++) Forward[u, i] = y[i] / Math.Sqrt(sum);
        }
    }

    static void Inverse(int[] s, int at, int step, int[] d, int to, int dstep)
    {
        int x0 = s[at], x1 = s[at + step], x2 = s[at + 2 * step], x3 = s[at + 3 * step];
        int x4 = s[at + 4 * step], x5 = s[at + 5 * step], x6 = s[at + 6 * step], x7 = s[at + 7 * step];
        int a0 = x0 + x4, a4 = x0 - x4, a2 = (x2 >> 1) - x6, a6 = x2 + (x6 >> 1);
        int b0 = a0 + a6, b2 = a4 + a2, b4 = a4 - a2, b6 = a0 - a6;
        int a1 = x5 - x3 - x7 - (x7 >> 1), a3 = x1 + x7 - x3 - (x3 >> 1);
        int a5 = x7 - x1 + x5 + (x5 >> 1), a7 = x3 + x5 + x1 + (x1 >> 1);
        int b1 = a1 + (a7 >> 2), b7 = a7 - (a1 >> 2), b3 = a3 + (a5 >> 2), b5 = (a3 >> 2) - a5;
        d[to] = b0 + b7; d[to + dstep] = b2 + b5; d[to + 2 * dstep] = b4 + b3; d[to + 3 * dstep] = b6 + b1;
        d[to + 4 * dstep] = b6 - b1; d[to + 5 * dstep] = b4 - b3; d[to + 6 * dstep] = b2 - b5; d[to + 7 * dstep] = b0 - b7;
    }

    // The same transform in whole factors, times eight, as the decoder's packed pass has it.
    static void InverseColumn(int[] s, int[] d, int x)
    {
        int x0 = s[x], x1 = s[x + 8], x2 = s[x + 16], x3 = s[x + 24], x4 = s[x + 32], x5 = s[x + 40], x6 = s[x + 48], x7 = s[x + 56];
        int g0 = 8 * (x0 + x4), g1 = 8 * (x0 - x4), f0 = 8 * x2 + 4 * x6, f1 = 4 * x2 - 8 * x6;
        var even = new[] { g0 + f0, g1 + f1, g1 - f1, g0 - f0 };
        var odd = new[] { 12 * x1 + 10 * x3 + 6 * x5 + 3 * x7, 10 * x1 - 3 * x3 - 12 * x5 - 6 * x7,
            6 * x1 - 12 * x3 + 3 * x5 + 10 * x7, 3 * x1 - 6 * x3 + 10 * x5 - 12 * x7 };
        for (int i = 0; i < 4; i++) {
            d[i * 8 + x] = even[i] + odd[i];
            d[(7 - i) * 8 + x] = even[i] - odd[i];
        }
    }

    static int[] Dequant(int step)
    {
        var table = new int[64];
        for (int i = 0; i < 64; i++)
            table[i] = Math.Max(1, (int)Math.Round(step * 64.0 / (Norm[i >> 3] * Norm[i & 7])));
        return table;
    }

    // ---- Entropy codes -------------------------------------------------

    sealed class Code
    {
        public int[] Length;
        public int[] Bits;
        public double[] Cost;
    }

    // Length-limited Huffman by package-merge; every counted symbol gets a code.
    static Code BuildCode(long[] count, int limit)
    {
        var used = Enumerable.Range(0, count.Length).Where(i => count[i] > 0).OrderBy(i => count[i]).ThenBy(i => i).ToArray();
        var code = new Code { Length = new int[count.Length], Bits = new int[count.Length], Cost = new double[count.Length] };
        if (used.Length == 1) code.Length[used[0]] = 1;
        else {
            var leaves = used.Select(i => new KeyValuePair<long, int[]>(count[i], new[] { i })).ToList();
            var packages = new List<KeyValuePair<long, int[]>>();
            for (int bit = 0; bit < limit; bit++) {
                var merged = leaves.Concat(packages).OrderBy(p => p.Key).ToList();
                if (bit == limit - 1) { packages = merged; break; }
                packages = new List<KeyValuePair<long, int[]>>();
                for (int i = 0; i + 1 < merged.Count; i += 2)
                    packages.Add(new KeyValuePair<long, int[]>(merged[i].Key + merged[i + 1].Key,
                        merged[i].Value.Concat(merged[i + 1].Value).ToArray()));
            }
            foreach (var package in packages.Take(2 * used.Length - 2))
                foreach (int symbol in package.Value) code.Length[symbol]++;
        }
        int next = 0;
        for (int length = 1; length <= limit; length++) {
            for (int i = 0; i < count.Length; i++)
                if (code.Length[i] == length) code.Bits[i] = next++;
            next <<= 1;
        }
        for (int i = 0; i < count.Length; i++) code.Cost[i] = code.Length[i] > 0 ? code.Length[i] : 24;
        return code;
    }

    static int Token(int last, int run, int level) { return last << 11 | run << 5 | level; }

    sealed class Tables
    {
        public Code[] Coefficients = new Code[2];
        public Code Mode, Mv;
        public float[][] TokenCost = new float[2][];   // includes sign, or the whole escape

        public void Refresh()
        {
            for (int kind = 0; kind < 2; kind++) {
                TokenCost[kind] = new float[4096];
                for (int t = 0; t < 4096; t++)
                    TokenCost[kind][t] = Coefficients[kind].Length[t] > 0 && (t & 31) != 0
                        ? Coefficients[kind].Length[t] + 1 : Coefficients[kind].Length[EscapeToken] + 17;
            }
        }
        public double ModeCost(int symbol) { return Mode.Cost[symbol]; }
        public double MvCost(int delta)
        {
            int s = delta + MvBias;
            return s >= 0 && s < MvEscape && Mv.Length[s] > 0 ? Mv.Length[s] : Mv.Cost[MvEscape] + 9;
        }
        public static Tables Default()
        {
            var t = new Tables();
            for (int kind = 0; kind < 2; kind++) {
                var c = new long[4096];
                for (int last = 0; last < 2; last++)
                    for (int run = 0; run < 24; run++)
                        for (int level = 1; level < 8; level++) {
                            double v = 1e6 * Math.Pow(0.62, run) * Math.Pow(0.3, level) * (last == 1 ? 0.35 : 1);
                            if (v > 60) c[Token(last, run, level)] = (long)v;
                        }
                c[EscapeToken] = 300;
                t.Coefficients[kind] = BuildCode(c, CodeBits);
            }
            var m = new long[ModeSymbols];
            for (int cbp = 0; cbp < 64; cbp++)
                for (int clamped = 0; clamped < 2; clamped++) {
                    m[2 * (1 + cbp) + clamped] = 200; m[2 * (65 + cbp) + clamped] = 60;
                    m[2 * (129 + cbp) + clamped] = 60; m[2 * (193 + cbp) + clamped] = 60;
                }
            m[0] = 20000; m[2] = 3000;
            t.Mode = BuildCode(m, CodeBits);
            var v2 = new long[MvSymbols];
            for (int i = 0; i < MvSymbols; i++) v2[i] = 1 + (long)(20000 / (1 + 2.0 * Math.Abs(i - MvBias) * Math.Abs(i - MvBias)));
            t.Mv = BuildCode(v2, CodeBits);
            t.Refresh();
            return t;
        }
    }

    sealed class Counts
    {
        public long[][] Coefficients = { new long[4096], new long[4096] };
        public readonly List<ushort> Patterns = new List<ushort>();  // of the picture being written
        public long[] Mode = new long[ModeSymbols], Mv = new long[MvSymbols];

        public Tables Build()
        {
            var t = new Tables();
            for (int kind = 0; kind < 2; kind++) {
                // Rare tokens share the escape; a code costs table space.
                var kept = new long[4096];
                long rare = 1;
                var order = Enumerable.Range(1, 4095).Where(i => Coefficients[kind][i] > 0)
                    .OrderByDescending(i => Coefficients[kind][i]).ToArray();
                for (int i = 0; i < order.Length; i++) {
                    if (i < 220 && Coefficients[kind][order[i]] >= 4) kept[order[i]] = Coefficients[kind][order[i]];
                    else rare += Coefficients[kind][order[i]];
                }
                kept[EscapeToken] = Coefficients[kind][EscapeToken] + rare;
                t.Coefficients[kind] = BuildCode(kept, CodeBits);
            }
            var modes = (long[])Mode.Clone();
            for (int i = 0; i < ModeSymbols; i++) modes[i]++;
            t.Mode = BuildCode(modes, CodeBits);
            var mv = (long[])Mv.Clone();
            for (int i = 0; i < MvSymbols; i++) mv[i]++;
            t.Mv = BuildCode(mv, CodeBits);
            t.Refresh();
            return t;
        }
    }

    sealed class BitWriter
    {
        public readonly List<ushort> Words = new List<ushort>();
        uint cache; int used;
        public void Put(int value, int bits)
        {
            for (int i = bits - 1; i >= 0; i--) {
                cache = cache << 1 | (uint)(value >> i & 1);
                if (++used == 16) { Words.Add((ushort)cache); cache = 0; used = 0; }
            }
        }
        public void Put(Code code, int symbol)
        {
            if (code.Length[symbol] == 0) throw new InvalidDataException("symbol without a code");
            Put(code.Bits[symbol], code.Length[symbol]);
        }
        public void Align() { while (used != 0) Put(0, 1); }
    }

    // ---- Prediction ----------------------------------------------------

    // Half-pel positions average packed bytes: across rounds up, down rounds down.
    static void Motion(byte[] r, byte[] d, int to, int x, int y, int size, int mvx, int mvy, int top)
    {
        int from = (top + y + (mvy >> 1)) * Stride + x + (mvx >> 1);
        bool across = (mvx & 1) != 0, down = (mvy & 1) != 0;
        for (int j = 0; j < size; j++)
            for (int i = 0; i < size; i++) {
                int p = from + j * Stride + i;
                int a = across ? r[p] + r[p + 1] + 1 >> 1 : r[p];
                if (down) {
                    int q = p + Stride;
                    int b = across ? r[q] + r[q + 1] + 1 >> 1 : r[q];
                    a = a + b >> 1;
                }
                d[to + j * Stride + i] = (byte)a;
            }
    }

    static void PredictInter(byte[] r, byte[] d, int mx, int my, int[] mv, bool split)
    {
        int x = mx * 16, y = my * 16;
        int parts = split ? 4 : 1, size = split ? 8 : 16;
        for (int k = 0; k < parts; k++) {
            int px = x + (k & 1) * 8, py = y + (k >> 1) * 8;
            int vx = mv[2 * k], vy = mv[2 * k + 1];
            Motion(r, d, py * Stride + px, px, py, size, vx, vy, 0);
            for (int plane = 0; plane < 2; plane++) {
                int cx = px / 2 + plane * 120, cy = py / 2;
                Motion(r, d, (ChromaTop + cy) * Stride + cx, cx, cy, size / 2, vx >> 1, vy >> 1, ChromaTop);
            }
        }
    }

    static int BlockAt(int mx, int my, int block)
    {
        if (block < 4) return (my * 16 + (block >> 1) * 8) * Stride + mx * 16 + (block & 1) * 8;
        return (ChromaTop + my * 8) * Stride + mx * 8 + (block - 4) * 120;
    }

    static void PredictIntra(byte[] d, int at, int mode, bool hasLeft, bool hasTop)
    {
        var left = new int[8]; var top = new int[8];
        int sum = 0;
        for (int i = 0; i < 8; i++) {
            left[i] = hasLeft ? d[at + i * Stride - 1] : 128;
            top[i] = hasTop ? d[at - Stride + i] : 128;
            sum += left[i] + top[i];
        }
        if (mode == 0 && hasLeft != hasTop) {
            sum = 0;
            for (int i = 0; i < 8; i++) sum += 2 * (hasLeft ? left[i] : top[i]);
        }
        int dc = sum + 8 >> 4;
        for (int j = 0; j < 8; j++)
            for (int i = 0; i < 8; i++)
                d[at + j * Stride + i] = (byte)(mode == 0 ? dc : mode == 1 ? top[i] : mode == 2 ? left[j] : top[i] + left[j] >> 1);
    }

    static int Clamp(int v) { return v < 0 ? 0 : v > PixelMax ? PixelMax : v; }

    // ---- Residual ------------------------------------------------------

    sealed class Block
    {
        public int[] Level = new int[64];   // zigzag order
        public int Last = -1;
        public double Bits;
    }

    sealed class Coder
    {
        public Tables Tables;
        public int[] Scale;
        public double Step, Lambda, BlockCost, TokenWork;
        const int LookBack = 10;
        readonly int[] work = new int[64], half = new int[64], spatial = new int[64];
        readonly double[] row = new double[64], freq = new double[64];

        // Rate-distortion optimal run/level choice: the best path over the
        // nonzero positions, each kept at its rounded level or one lower.
        public double Quantise(byte[] src, byte[] pred, int sat, int pat, int kind, int rows, double importance, Block block)
        {
            double Lambda = this.Lambda / importance, BlockCost = this.BlockCost / importance, TokenWork = this.TokenWork / importance;
            // Coding a block saves at most its whole error.
            long plain = 0;
            for (int y = 0; y < rows; y++)
                for (int x = 0; x < 8; x++) { int e = src[sat + y * Stride + x] - pred[pat + y * Stride + x]; plain += e * e; }
            block.Last = -1; block.Bits = 0;
            if (plain <= BlockCost + TokenWork + 2 * Lambda) return plain * importance;
            for (int y = 0; y < 8; y++)
                for (int u = 0; u < 8; u++) {
                    double s = 0;
                    if (y < rows)
                        for (int x = 0; x < 8; x++) s += Forward[u, x] * (src[sat + y * Stride + x] - pred[pat + y * Stride + x]);
                    row[y * 8 + u] = s;
                }
            double energy = 0;
            for (int v = 0; v < 8; v++)
                for (int u = 0; u < 8; u++) {
                    double s = 0;
                    for (int y = 0; y < 8; y++) s += Forward[v, y] * row[y * 8 + u];
                    freq[v * 8 + u] = s; energy += s * s;
                }
            Array.Clear(block.Level, 0, 64);
            block.Last = -1; block.Bits = 0;
            var position = new int[64]; var magnitude = new double[64]; int n = 0;
            for (int i = 0; i < 64; i++) {
                double a = Math.Abs(freq[Zigzag[i]]);
                if (a >= Step * 0.5) { position[n] = i; magnitude[n++] = a; }
            }
            if (n == 0) return energy * importance;
            var cost = Tables.TokenCost[kind];
            var best = new double[n]; var from = new int[n]; var pick = new int[n];
            double done = energy; int end = -1, endPick = 0;
            for (int k = 0; k < n; k++) {
                int top = Math.Min(255, (int)(magnitude[k] / Step + 0.5));
                best[k] = double.MaxValue;
                for (int level = top; level >= Math.Max(1, top - 1); level--) {
                    double e = magnitude[k] - level * Step, gain = e * e - magnitude[k] * magnitude[k];
                    int t = level <= MaxLevel ? level : 0;
                    // A path that skips many large coefficients is never the best.
                    for (int j = k - 1; j >= -1; j = j > k - LookBack || j < 0 ? j - 1 : -1) {
                        double before = j < 0 ? energy + BlockCost : best[j];
                        int run = position[k] - (j < 0 ? 0 : position[j] + 1);
                        double open = before + gain + TokenWork + Lambda * cost[t == 0 ? 0 : Token(0, run, t)];
                        if (open < best[k]) { best[k] = open; from[k] = j; pick[k] = level; }
                        double close = before + gain + TokenWork + Lambda * cost[t == 0 ? 0 : Token(1, run, t)];
                        if (close < done) { done = close; end = k; endPick = level; lastFrom = j; }
                    }
                }
            }
            if (end < 0) return energy * importance;
            int at = end, chosen = endPick, previous = lastFrom;
            while (at >= 0) {
                int p = position[at];
                block.Level[p] = freq[Zigzag[p]] < 0 ? -chosen : chosen;
                if (block.Last < 0) block.Last = p;
                at = previous;
                if (at >= 0) { chosen = pick[at]; previous = from[at]; }
            }
            Walk(block, kind, (last, run, level) => {
                int m = Math.Abs(level);
                block.Bits += cost[m <= MaxLevel ? Token(last, run, m) : 0];
            });
            return done * importance;
        }
        int lastFrom;

        public static void Walk(Block block, int kind, Action<int, int, int> visit)
        {
            int run = 0;
            for (int i = 0; i <= block.Last; i++) {
                if (block.Level[i] == 0) { run++; continue; }
                visit(i == block.Last ? 1 : 0, run, block.Level[i]);
                run = 0;
            }
        }

        public void Reconstruct(byte[] d, int at, Block block)
        {
            Array.Clear(work, 0, 64);
            for (int i = 0; i <= block.Last; i++) work[Zigzag[i]] = block.Level[i] * Scale[Zigzag[i]];
            // Rows first, to three fraction bits; then columns, to six.
            for (int v = 0; v < 8; v++) {
                work[v * 8] += 4;
                Inverse(work, v * 8, 1, half, v * 8, 1);
                for (int x = 0; x < 8; x++) half[v * 8 + x] >>= 3;
            }
            for (int x = 0; x < 8; x++) InverseColumn(half, spatial, x);
            for (int y = 0; y < 8; y++)
                for (int x = 0; x < 8; x++) {
                    int p = at + y * Stride + x;
                    if (Math.Abs(spatial[y * 8 + x]) >= 512 * 64 - 32 || d[p] + (spatial[y * 8 + x] + 32 >> 6) < -256) throw new InvalidDataException("residual beyond the decoder's lanes");
                    d[p] = (byte)Clamp(d[p] + (spatial[y * 8 + x] + 32 >> 6));
                }
        }
    }

    // ---- Patterns ------------------------------------------------------

    // The dictionary of tools/movie_patterns.py: luma and chroma sets of 4x4
    // patterns, then of 8x8 ones. A pattern holds pixels to add to a base.
    const int SmallPatterns = 2048, LargePatterns = 512, CodesPerBlock = 30;
    static byte[] PatternPixels;

    static void DrawSmall(byte[] d, int at, int code, int chroma)
    {
        int from = (chroma * SmallPatterns + (code & SmallPatterns - 1)) * 16, value = (code >> 11) * 8;
        for (int i = 0; i < 16; i++) d[at + (i >> 2) * Stride + (i & 3)] = (byte)(PatternPixels[from + i] + value);
    }

    static void DrawLarge(byte[] d, int at, int code, int chroma)
    {
        int from = 2 * SmallPatterns * 16 + (chroma * LargePatterns + (code & LargePatterns - 1)) * 64, value = (code >> 9) * 2;
        for (int i = 0; i < 64; i++) d[at + (i >> 3) * Stride + (i & 7)] = (byte)(PatternPixels[from + i] + value);
    }

    // ---- Colours -------------------------------------------------------

    // The player adds a pixel's five-bit level to its colour's offsets without
    // looking for overflow. A block in which that would leave 0..31 is marked,
    // and drawn through a table of clamped colours. ColourLimits holds the lowest
    // and highest level of each colour, for pixels whose x + y is even and odd.
    static byte[] ColourLimits;
    static readonly int[,] Dither = { { 0, 4, 2, 6 }, { 4, 2, 6, 0 }, { 2, 6, 0, 4 }, { 6, 0, 4, 2 } };

    static bool NeedsClamp(byte[] pixels, int my)
    {
        for (int y = 0; y < 16 && my * 16 + y < VisibleRows; y++)
            for (int x = 0; x < 16; x++) {
                int chroma = (y >> 1) * 8 + (x >> 1);
                int at = ((pixels[4 * 64 + chroma] >> 3) * 32 + (pixels[5 * 64 + chroma] >> 3)) * 4 + 2 * (x + y & 1);
                int luma = pixels[((y >> 3) * 2 + (x >> 3)) * 64 + (y & 7) * 8 + (x & 7)];
                int level = luma + Dither[y & 3, x & 3] >> 3;
                if (level < ColourLimits[at] || level > ColourLimits[at + 1]) return true;
            }
        return false;
    }

    // ---- Macroblock choice ---------------------------------------------

    sealed class Choice
    {
        public int Mode, Cbp, Back;        // Back: pictures between a moved block's source and the last one
        public bool Clamped;
        public int[] Mv = new int[8];
        public int[] Intra = new int[5];
        public ushort[] Codes;             // of a pattern block, in stream order
        public Block[] Blocks = Enumerable.Range(0, 6).Select(i => new Block()).ToArray();
        public byte[] Pixels = new byte[384];
        public double Cost = double.MaxValue;
        // Repeats the last picture, and with it that block's clamping.
        public bool Repeats { get { return Mode == ModeSkip && Mv[0] == 0 && Mv[1] == 0; } }
        public int Symbol { get { return 2 * (Mode == ModeSkip ? 0 : 1 + (Mode - 1) * 64 + Cbp) + (Clamped && !Repeats ? 1 : 0); } }
    }

    static void CopyMacroblock(byte[] frame, byte[] pixels, int mx, int my, bool save)
    {
        for (int block = 0; block < 6; block++)
            for (int j = 0; j < 8; j++) {
                int at = BlockAt(mx, my, block) + j * Stride, to = block * 64 + j * 8;
                if (save) Buffer.BlockCopy(frame, at, pixels, to, 8);
                else Buffer.BlockCopy(pixels, to, frame, at, 8);
            }
    }

    static int VisibleIn(int my, int block)
    {
        int rows = block < 4 ? VisibleRows - my * 16 - (block >> 1) * 8 : VisibleRows / 2 - my * 8;
        return Math.Max(0, Math.Min(8, rows));
    }

    // Stored chroma is stretched where colours are common, and one sample of it
    // covers four pixels; this is what its squared error counts next to luma's.
    const double ChromaImportance = 1;

    static double Distortion(byte[] a, byte[] b, int mx, int my, int block, double importance)
    {
        long sum = 0;
        int at = BlockAt(mx, my, block), rows = VisibleIn(my, block);
        for (int j = 0; j < rows; j++)
            for (int i = 0; i < 8; i++) { int e = a[at + j * Stride + i] - b[at + j * Stride + i]; sum += e * e; }
        return sum * importance;
    }

    sealed class FrameCoder
    {
        public Coder Coder;
        public Tables Tables;
        public double Lambda, WorkCost;    // distortion charged per thousand decoder cycles
        public int Coarse;
        public ushort[] PatternCodes;      // the best codes for the source, CodesPerBlock a block
        public byte[] Source, Output;
        public byte[][] Earlier;           // the last picture and those before it, null before the first
        public double[] Weights;           // what the errors of each block count, or null for 1
        double weight = 1;                 // of the block being chosen
        public int[] Mvs = new int[Columns * Rows * 2];
        public Choice[] Choices = new Choice[Columns * Rows];
        public int[] Vectors;              // of an earlier try at this picture: one whole and four parts a block
        public int[] Found = new int[Columns * Rows * 10];
        readonly byte[] trial = new byte[FrameBytes];

        void Predict(int mx, int my, out int px, out int py)
        {
            int i = (my * Columns + mx) * 2;
            int lx = mx > 0 ? Mvs[i - 2] : 0, ly = mx > 0 ? Mvs[i - 1] : 0;
            if (my == 0) { px = lx; py = ly; }
            else {
                int t = i - 2 * Columns, c = mx < Columns - 1 ? t + 2 : t - 2;
                px = Median(lx, Mvs[t], Mvs[c]); py = Median(ly, Mvs[t + 1], Mvs[c + 1]);
            }
            px = Math.Max(-32 * mx, Math.Min(2 * (Width - 16 - 16 * mx), px));
            py = Math.Max(-32 * my, Math.Min(2 * (Height - 16 - 16 * my), py));
        }

        static int Median(int a, int b, int c) { return Math.Max(Math.Min(a, b), Math.Min(Math.Max(a, b), c)); }

        double Importance(int block) { return weight * (block < 4 ? 1 : ChromaImportance); }

        static bool Inside(int x, int y, int size, int vx, int vy)
        {
            return vx >= -2 * x && vy >= -2 * y && vx <= 2 * (Width - size - x) && vy <= 2 * (Height - size - y);
        }

        double Match(byte[] picture, int x, int y, int size, int vx, int vy, double limit)
        {
            if (!Inside(x, y, size, vx, vy)) return double.MaxValue;
            int from = (y + (vy >> 1)) * Stride + x + (vx >> 1), at = y * Stride + x, sum = 0;
            int rows = Math.Min(size, VisibleRows - y), ox = vx & 1, oy = (vy & 1) * Stride;
            for (int j = 0; j < rows; j++, from += Stride, at += Stride) {
                for (int i = 0; i < size; i++) {
                    int p = picture[from + i];
                    if (ox != 0) p = p + picture[from + i + 1] + 1 >> 1;
                    if (oy != 0) {
                        int q = picture[from + oy + i];
                        if (ox != 0) q = q + picture[from + oy + i + 1] + 1 >> 1;
                        p = p + q >> 1;
                    }
                    sum += Math.Abs(p - Source[at + i]);
                }
                if (sum > limit) return double.MaxValue;
            }
            return sum;
        }

        double Search(byte[] picture, int x, int y, int size, int px, int py, List<int> seeds, bool refine, out int bx, out int by)
        {
            double root = Math.Sqrt(Lambda), best = double.MaxValue;
            int cx = 0, cy = 0;
            Func<int, int, bool> test = (vx, vy) => {
                double rate = root * (Tables.MvCost(vx - px) + Tables.MvCost(vy - py));
                double c = Match(picture, x, y, size, vx, vy, best - rate);
                if (c == double.MaxValue || c + rate >= best) return false;
                best = c + rate; cx = vx; cy = vy; return true;
            };
            for (int i = 0; i < seeds.Count; i += 2) test(seeds[i], seeds[i + 1]);
            // A coarse grid finds pans that no neighbour predicts.
            if (size == 16 && !refine)
                for (int vy = -32; vy <= 32; vy += 8)
                    for (int vx = -56; vx <= 56; vx += 8) test(px / 2 * 2 + vx, py / 2 * 2 + vy);
            for (int step = refine ? 1 : 8; step >= 1; step >>= 1) {
                bool moved = true;
                while (moved) {
                    moved = false;
                    int ox = cx, oy = cy;
                    for (int j = -1; j <= 1; j++)
                        for (int i = -1; i <= 1; i++)
                            if (i != 0 || j != 0) moved |= test(ox + i * step, oy + j * step);
                }
            }
            bx = cx; by = cy;
            return best;
        }

        // Measured decoder cycles of a block's prediction, in thousands.
        static double MotionWork(Choice c)
        {
            if (c.Mode == ModeSplit) return 4.9;
            int x = c.Mv[0], y = c.Mv[1];
            if ((x & 1) + (y & 1) == 2) return 3.7;
            if ((x & 1) != 0) return 3.0;
            if ((y & 1) != 0) return 3.2;
            return (x & 7) != 0 ? 2.7 : x == 0 && y == 0 ? 0.3 : 2.3;
        }

        // Completes a choice whose pixels are in `frame`.
        Choice Settle(Choice c, int mx, int my, byte[] frame, double cost)
        {
            CopyMacroblock(frame, c.Pixels, mx, my, true);
            c.Clamped = NeedsClamp(c.Pixels, my);
            c.Cost = cost + Lambda * Tables.ModeCost(c.Symbol);
            if (c.Clamped && !c.Repeats) c.Cost += WorkCost * ClampWork;
            return c;
        }
        const double ClampWork = 1.3;      // thousands of cycles that clamping adds to showing a block

        void Finish(Choice c, int mx, int my, double headBits)
        {
            // The prediction is in `trial`; code its residual block by block.
            double cost = Lambda * headBits;
            for (int b = 0; b < 6; b++) {
                int at = BlockAt(mx, my, b);
                cost += Coder.Quantise(Source, trial, at, at, 1, VisibleIn(my, b), Importance(b), c.Blocks[b]);
                if (c.Blocks[b].Last >= 0) { c.Cbp |= 1 << b; Coder.Reconstruct(trial, at, c.Blocks[b]); }
            }
            Settle(c, mx, my, trial, cost + WorkCost * MotionWork(c));
        }

        // A stream says which picture a whole moved block comes from in one or two bits.
        static int BackBits(int back) { return back == 0 ? 1 : 2; }

        Choice Moved(int mx, int my, int back, int vx, int vy, int px, int py)
        {
            var c = new Choice { Mode = ModeInter, Back = back };
            c.Mv[0] = vx; c.Mv[1] = vy;
            PredictInter(Earlier[back], trial, mx, my, c.Mv, false);
            Finish(c, mx, my, BackBits(back) + Tables.MvCost(vx - px) + Tables.MvCost(vy - py));
            return c;
        }

        // The best of the choices that copy from earlier pictures.
        Choice BestMoved(int mx, int my, int px, int py)
        {
            int index = my * Columns + mx, x = mx * 16, y = my * 16;
            var last = Earlier[0];
            var best = new Choice { Mode = ModeSkip };
            best.Mv[0] = px; best.Mv[1] = py;
            PredictInter(last, trial, mx, my, best.Mv, false);
            double error = WorkCost * MotionWork(best);
            for (int b = 0; b < 6; b++) error += Distortion(Source, trial, mx, my, b, Importance(b));
            Settle(best, mx, my, trial, error);
            Action<Choice> offer = c => { if (c.Cost < best.Cost) best = c; };

            var seeds = new List<int> { px, py, 0, 0 };
            if (mx > 0) { seeds.Add(Mvs[index * 2 - 2]); seeds.Add(Mvs[index * 2 - 1]); }
            if (my > 0) { seeds.Add(Mvs[(index - Columns) * 2]); seeds.Add(Mvs[(index - Columns) * 2 + 1]); }
            bool refine = Vectors != null;
            if (refine) { seeds.Add(Vectors[index * 10]); seeds.Add(Vectors[index * 10 + 1]); }
            int bx, by;
            Search(last, x, y, 16, px, py, seeds, refine, out bx, out by);
            Found[index * 10] = bx; Found[index * 10 + 1] = by;
            offer(Moved(mx, my, 0, bx, by, px, py));

            var split = new Choice { Mode = ModeSplit };
            double bits = 0; int qx = px, qy = py;
            for (int k = 0; k < 4; k++) {
                int vx, vy;
                var near = new List<int> { bx, by, qx, qy, 0, 0 };
                int part = index * 10 + 2 + 2 * k;
                if (refine) { near.Add(Vectors[part]); near.Add(Vectors[part + 1]); }
                Search(last, x + (k & 1) * 8, y + (k >> 1) * 8, 8, qx, qy, near, refine, out vx, out vy);
                Found[part] = vx; Found[part + 1] = vy;
                split.Mv[2 * k] = vx; split.Mv[2 * k + 1] = vy;
                bits += Tables.MvCost(vx - qx) + Tables.MvCost(vy - qy);
                qx = vx; qy = vy;
            }
            PredictInter(last, trial, mx, my, split.Mv, true);
            Finish(split, mx, my, bits);
            offer(split);

            // The closest match is not always the cheapest to code: try the other starting points whole.
            seeds.AddRange(new[] { bx & ~1, by & ~1, split.Mv[0], split.Mv[1] });
            var tried = new HashSet<int> { bx * 4096 + by };
            for (int i = 0; i < seeds.Count; i += 2)
                if (tried.Add(seeds[i] * 4096 + seeds[i + 1]) && Inside(x, y, 16, seeds[i], seeds[i + 1]))
                    offer(Moved(mx, my, 0, seeds[i], seeds[i + 1], px, py));

            // What a figure uncovers was often in view a picture or two before.
            for (int back = 1; back < Earlier.Length && Earlier[back] != null; back++) {
                int vx, vy;
                var from = new List<int> { px, py, 0, 0, bx, by, bx * (back + 1), by * (back + 1) };
                Search(Earlier[back], x, y, 16, px, py, from, false, out vx, out vy);
                offer(Moved(mx, my, back, vx, vy, px, py));
            }
            return best;
        }

        // The two intra predictors nearest the source.
        int[] BestPredictions(int mx, int my, int block, int pair, bool left, bool top)
        {
            var error = new double[4];
            for (int mode = 0; mode < 4; mode++)
                for (int p = 0; p < pair; p++) {
                    PredictIntra(Output, BlockAt(mx, my, block + p), mode, left, top);
                    error[mode] += Distortion(Source, Output, mx, my, block + p, 1);
                }
            return Enumerable.Range(0, 4).OrderBy(m => error[m]).Take(2).ToArray();
        }

        Choice Intra(int mx, int my)
        {
            var c = new Choice { Mode = ModeIntra };
            CopyMacroblock(Output, c.Pixels, mx, my, true);
            double cost = 0;
            var candidate = new Block();
            for (int b = 0; b < 5; b++) {
                bool left = mx > 0 || b == 1 || b == 3, top = my > 0 || b == 2 || b == 3;
                int pair = b == 4 ? 2 : 1;
                double best = double.MaxValue;
                var kept = new byte[128]; var keptBlocks = new Block[2];
                foreach (int mode in BestPredictions(mx, my, b, pair, left, top)) {
                    double sum = 0; var blocks = new Block[2]; var pixels = new byte[128];
                    for (int p = 0; p < pair; p++) {
                        int at = BlockAt(mx, my, b + p);
                        PredictIntra(Output, at, mode, left, top);
                        blocks[p] = new Block();
                        sum += Coder.Quantise(Source, Output, at, at, 0, VisibleIn(my, b + p), Importance(b + p), blocks[p]);
                        if (blocks[p].Last >= 0) Coder.Reconstruct(Output, at, blocks[p]);
                        for (int j = 0; j < 8; j++) Buffer.BlockCopy(Output, at + j * Stride, pixels, p * 64 + j * 8, 8);
                    }
                    if (sum < best) { best = sum; kept = pixels; keptBlocks = blocks; c.Intra[b] = mode; }
                }
                for (int p = 0; p < pair; p++) {
                    int at = BlockAt(mx, my, b + p);
                    for (int j = 0; j < 8; j++) Buffer.BlockCopy(kept, p * 64 + j * 8, Output, at + j * Stride, 8);
                    c.Blocks[b + p] = keptBlocks[p];
                    if (keptBlocks[p].Last >= 0) c.Cbp |= 1 << b + p;
                }
                cost += best;
            }
            return Settle(c, mx, my, Output, cost + Lambda * 10 + WorkCost * 2.1);
        }

        // Each 8x8 block as one large pattern or four small ones.
        Choice Pattern(int mx, int my)
        {
            var c = new Choice { Mode = ModePattern };
            var codes = new List<ushort>();
            int first = (my * Columns + mx) * CodesPerBlock;
            double cost = 0;
            for (int b = 0; b < 6; b++) {
                int at = BlockAt(mx, my, b), chroma = b < 4 ? 0 : 1;
                DrawLarge(trial, at, PatternCodes[first + b], chroma);
                double large = Distortion(Source, trial, mx, my, b, Importance(b)) + Lambda * 16 + WorkCost * LargeWork;
                for (int k = 0; k < 4; k++)
                    DrawSmall(trial, at + (k >> 1) * 4 * Stride + (k & 1) * 4, PatternCodes[first + 6 + b * 4 + k], chroma);
                double small = Distortion(Source, trial, mx, my, b, Importance(b)) + Lambda * 64 + WorkCost * SmallWork;
                if (small < large) {
                    c.Cbp |= 1 << b;
                    for (int k = 0; k < 4; k++) codes.Add(PatternCodes[first + 6 + b * 4 + k]);
                } else {
                    DrawLarge(trial, at, PatternCodes[first + b], chroma);
                    codes.Add(PatternCodes[first + b]);
                }
                cost += Math.Min(small, large);
            }
            c.Codes = codes.ToArray();
            return Settle(c, mx, my, trial, cost + WorkCost * PatternWork);
        }
        // Thousands of decoder cycles: four small patterns, a large one, and the block around them.
        const double SmallWork = 0.32, LargeWork = 0.28, PatternWork = 0.2;

        public void Run(bool first)
        {
            for (int my = 0; my < Rows; my++)
                for (int mx = 0; mx < Columns; mx++) {
                    int px, py;
                    Predict(mx, my, out px, out py);
                    int index = my * Columns + mx;
                    weight = Weights == null ? 1 : Weights[index];
                    Choice best = Intra(mx, my);
                    var pattern = Pattern(mx, my);
                    if (pattern.Cost < best.Cost) best = pattern;
                    if (!first) {
                        var moved = BestMoved(mx, my, px, py);
                        if (moved.Cost < best.Cost) best = moved;
                    }
                    Choices[index] = best;
                    CopyMacroblock(Output, best.Pixels, mx, my, false);
                    int from = best.Mode == ModeSplit ? 6 : 0;
                    Mvs[index * 2] = best.Mode >= ModeIntra ? 0 : best.Mv[from];
                    Mvs[index * 2 + 1] = best.Mode >= ModeIntra ? 0 : best.Mv[from + 1];
                }
        }

        static void WriteMv(BitWriter w, Tables t, Counts n, int delta)
        {
            int s = delta + MvBias;
            bool coded = s >= 0 && s < MvEscape;
            n.Mv[coded ? s : MvEscape]++;
            if (w == null) return;
            w.Put(t.Mv, coded ? s : MvEscape);
            if (!coded) w.Put(delta & 1023, 10);
        }

        static readonly string[] WorkNames = { "kept", "still", "aligned", "moved", "across", "down", "both", "split", "intra",
            "blocks", "flat", "rows", "wide_rows", "tall", "tokens", "patterned", "small", "large" };

        // Cycles of each kind of work, fitted to the cartridge's own counters.
        static readonly double[] WorkCycles = { 260, 1810, 2290, 2660, 3000, 3190, 3690, 4900, 2110, 765, -235, 152, 188, 0, 30, 300, 325, 286 };
        const double PictureCycles = 25000;
        public int[] Before, Still = new int[Columns * Rows];
        public double ShowDelay;           // from VBlank to the start of the conversion
        public double ShowCycles;          // the conversion, waits for the LCD included
        public bool ShownInTime;           // done with every line before the LCD draws it again

        // The timing of show_picture and movie_convert in the player: a picture
        // with few changes is written from VBlank, any other follows the LCD.
        void EstimateShowing()
        {
            const double Line = 1232, PackedCycles = 2300, ClampedCycles = 3550, ListCycles = 1400, RowCycles = 400;
            const int ScreenTop = 12, PrepareLine = 6, BlankLines = 80, RefreshLines = 228;
            const double PairsInRow = 8;
            double spare = (BlankLines - 10) * Line, total = 0;
            bool ahead = true;
            var cost = new double[Rows];
            for (int y = 0; y < Rows; y++) {
                int packed = 0, clamped = 0;
                for (int x = 0; x < Columns; x++) {
                    if (Still[y * Columns + x] != 0) continue;
                    if (Choices[y * Columns + x].Clamped) clamped++; else packed++;
                }
                cost[y] = packed * PackedCycles + clamped * ClampedCycles;
                if (packed > 0) cost[y] += ListCycles;
                if (clamped > 0) cost[y] += ListCycles;
                spare -= cost[y] + RowCycles;
                if (spare < 0) ahead = false;
                spare += 16 * Line;
                total += cost[y] + RowCycles;
            }
            ShowDelay = ahead ? 0 : (BlankLines - ScreenTop + PrepareLine) * Line;
            ShowCycles = total;
            ShownInTime = true;
            if (ahead) return;
            double now = PrepareLine * Line;
            for (int y = 0; y < Rows; y++) {
                int lines = Math.Min(16, VisibleRows - 16 * y);
                double top = ScreenTop + 16 * y, bottom = top + lines;
                now += RowCycles;
                if (cost[y] == 0) continue;
                now = Math.Max(now, (top + 2) * Line);
                // The LCD must not reach the first or the last line pair of the row before it is written.
                if (now + cost[y] / PairsInRow > (RefreshLines + top) * Line) ShownInTime = false;
                now = Math.Max(now + cost[y] * lines / 16, bottom * Line);
                if (now > (RefreshLines + bottom - 2) * Line) ShownInTime = false;
            }
            ShowCycles = now - PrepareLine * Line;
        }

        public double Estimate()
        {
            var n = Work();
            EstimateShowing();
            double sum = PictureCycles;
            for (int i = 0; i < n.Length; i++) sum += n[i] * WorkCycles[i];
            return sum;
        }

        public bool Fits(double budget) { return Estimate() + ShowCycles <= budget && ShownInTime; }

        // What the decoder will do for this picture; fitted against its cycles.
        public int[] Work()
        {
            var n = new int[WorkNames.Length];
            for (int m = 0; m < Choices.Length; m++) {
                var c = Choices[m];
                int x = c.Mv[0], y = c.Mv[1];
                Still[m] = c.Repeats ? Before[m] + 1 : 0;
                if (c.Mode == ModePattern) {
                    n[15]++;
                    for (int b = 0; b < 6; b++) n[(c.Cbp >> b & 1) != 0 ? 16 : 17]++;
                }
                else if (c.Mode == ModeIntra) n[8]++;
                else if (c.Mode == ModeSplit) n[7]++;
                else if (Still[m] >= Pictures) n[0]++;
                else n[x == 0 && y == 0 ? 1 : (x & 1) + (y & 1) == 0 ? (x & 7) == 0 ? 2 : 3 : (y & 1) == 0 ? 4 : (x & 1) == 0 ? 5 : 6]++;
                foreach (var b in c.Blocks) {
                    if (c.Mode == ModeSkip || c.Mode == ModePattern || b.Last < 0) continue;
                    n[9]++;
                    int used = 0, filled = 0;
                    for (int i = 0; i <= b.Last; i++) if (b.Level[i] != 0) { used |= Zigzag[i]; filled |= 1 << (Zigzag[i] >> 3); n[14]++; }
                    if (used == 0) { n[10]++; continue; }
                    for (int v = 0; v < 8; v++) n[(used & 4) == 0 ? 11 : 12] += filled >> v & 1;
                    if ((used & 32) != 0) n[13]++;
                }
            }
            return n;
        }
        // Mean squared luma error of the visible rows.
        public double Error()
        {
            double sum = 0;
            for (int i = 0; i < VisibleRows * Stride; i++) { int e = Source[i] - Output[i]; sum += e * e; }
            return sum / (VisibleRows * Stride);
        }

        public static string WorkHeader { get { return string.Join(",", WorkNames); } }

        // Emits the frame, or only counts its symbols when `w` is null.
        public void Write(BitWriter w, Counts n)
        {
            Array.Clear(Mvs, 0, Mvs.Length);
            for (int my = 0; my < Rows; my++)
                for (int mx = 0; mx < Columns; mx++) {
                    int px, py, index = my * Columns + mx;
                    var c = Choices[index];
                    Predict(mx, my, out px, out py);
                    n.Mode[c.Symbol]++;
                    if (w != null) w.Put(Tables.Mode, c.Symbol);
                    int from = c.Mode == ModeSplit ? 6 : 0;
                    Mvs[index * 2] = c.Mode >= ModeIntra ? 0 : c.Mv[from];
                    Mvs[index * 2 + 1] = c.Mode >= ModeIntra ? 0 : c.Mv[from + 1];
                    if (c.Mode == ModeSkip) continue;
                    if (c.Mode == ModePattern) { n.Patterns.AddRange(c.Codes); continue; }
                    if (c.Mode == ModeIntra) { if (w != null) for (int b = 0; b < 5; b++) w.Put(c.Intra[b], 2); }
                    else {
                        if (c.Mode == ModeInter && w != null) w.Put(c.Back == 0 ? 0 : 1 + c.Back, BackBits(c.Back));
                        for (int k = 0; k < (c.Mode == ModeSplit ? 4 : 1); k++) {
                            WriteMv(w, Tables, n, c.Mv[2 * k] - px); WriteMv(w, Tables, n, c.Mv[2 * k + 1] - py);
                            px = c.Mv[2 * k]; py = c.Mv[2 * k + 1];
                        }
                    }
                    int kind = c.Mode == ModeIntra ? 0 : 1;
                    for (int b = 0; b < 6; b++) {
                        if ((c.Cbp >> b & 1) == 0) continue;
                        Coder.Walk(c.Blocks[b], kind, (last, run, level) => {
                            int m = Math.Abs(level), t = m <= MaxLevel ? Token(last, run, m) : 0;
                            n.Coefficients[kind][t]++;
                            if (w == null) return;
                            if (t != 0 && Tables.Coefficients[kind].Length[t] > 0) {
                                w.Put(Tables.Coefficients[kind], t); w.Put(level < 0 ? 1 : 0, 1);
                            } else {
                                w.Put(Tables.Coefficients[kind], EscapeToken);
                                w.Put(last, 1); w.Put(run, 6); w.Put(level & 1023, 10);
                            }
                        });
                    }
                }
        }
    }

    // ---- Sound ---------------------------------------------------------

    // Four earlier samples predict the next one, with weights that follow the
    // signs of what was left over. Twenty samples share a scale and take three
    // bits each: two words a slice, as src/movie/movie_sound.s reads them.
    const int SliceSamples = 20, Scales = 16, Levels = 8, SoundPaths = 8;
    const int SampleMax = 32767 - 128;        // leaves room for rounding to eight bits
    static readonly int[] ScaleFactors = { 1, 7, 21, 45, 84, 138, 211, 304, 421, 562, 731, 928, 1157, 1419, 1715, 2048 };
    static readonly int[] LevelQuarters = { 3, 10, 18, 28 };

    static int Residual(int scale, int code)
    {
        int size = ScaleFactors[scale] * LevelQuarters[code >> 1] + 2 >> 2;
        return (code & 1) != 0 ? -size : size;
    }

    // One way to code the sound so far.
    sealed class SoundPath
    {
        public int[] History = { 0, 0, 0, 0 }, Weights = { 0, 0, -(1 << 13), 1 << 14 };
        public double Error;
        public uint Low, High;                // the last slice's words
        public SoundPath Before;

        // Null when a sample would leave the decoder's range.
        public SoundPath Extend(short[] pcm, int at, int scale)
        {
            var next = new SoundPath { History = (int[])History.Clone(), Weights = (int[])Weights.Clone(), Error = Error, Before = this };
            var words = new uint[] { (uint)(scale & 3) << 30, (uint)(scale >> 2) << 30 };
            for (int k = 0; k < SliceSamples; k++) {
                int wanted = at + k < pcm.Length ? pcm[at + k] : 0, guess = 0, code = 0;
                for (int i = 0; i < 4; i++) guess += next.History[i] * next.Weights[i];
                guess >>= 13;
                for (int c = 1; c < Levels; c++)
                    if (Math.Abs(wanted - guess - Residual(scale, c)) < Math.Abs(wanted - guess - Residual(scale, code))) code = c;
                int residual = Residual(scale, code), value = guess + residual;
                if (value > SampleMax || value < -32768) return null;
                next.Error += (double)(wanted - value) * (wanted - value);
                for (int i = 0; i < 4; i++) next.Weights[i] += next.History[i] < 0 ? -(residual >> 4) : residual >> 4;
                for (int i = 0; i < 3; i++) next.History[i] = next.History[i + 1];
                next.History[3] = value;
                words[k / 10] |= (uint)code << 3 * (k % 10);
            }
            next.Low = words[0]; next.High = words[1];
            // Large weights would make the prediction unstable.
            double excess = next.Weights.Sum(w => (double)w * w) / (1 << 18) - 0x8FF;
            if (excess > 0) next.Error += excess * excess;
            return next;
        }
    }

    static byte[] EncodeSound(short[] pcm)
    {
        var paths = new List<SoundPath> { new SoundPath() };
        for (int at = 0; at < pcm.Length; at += SliceSamples) {
            var next = new List<SoundPath>();
            foreach (var path in paths)
                for (int scale = 0; scale < Scales; scale++) {
                    var longer = path.Extend(pcm, at, scale);
                    if (longer != null) next.Add(longer);
                }
            if (next.Count == 0) throw new InvalidDataException("sound beyond the decoder's range");
            paths = next.OrderBy(p => p.Error).Take(SoundPaths).ToList();
        }
        var words = new List<uint>();
        for (var path = paths[0]; path.Before != null; path = path.Before) { words.Add(path.High); words.Add(path.Low); }
        words.Reverse();
        return words.SelectMany(BitConverter.GetBytes).ToArray();
    }

    // ---- File ----------------------------------------------------------

    static void WriteCode(BinaryWriter w, Code code)
    {
        var used = Enumerable.Range(0, code.Length.Length).Where(i => code.Length[i] > 0)
            .OrderBy(i => code.Length[i]).ThenBy(i => i).ToArray();
        w.Write((ushort)used.Length);
        foreach (int s in used) w.Write((ushort)(code.Length[s] << 12 | s));
    }

    // The player's clock: a picture lasts four VBlanks, less its sound refills;
    // the encoder keeps Reserve cycles of the time in hand unspent.
    const double PictureTime = 4 * 280896 - 42000, Reserve = 90000;
    const int Tries = 4;                      // work weights tried side by side

    // When each picture of the player's ring is due and done, on that clock.
    sealed class Schedule
    {
        readonly double[] shownBy = new double[Pictures];
        double free;
        public int Coded;
        public double Tightest = double.MaxValue;

        double Begin() { return Math.Max(free, Coded < Pictures ? 0 : shownBy[Coded % Pictures]); }

        // Cycles the next picture may use, conversion included, to be shown as picture f.
        public double Budget(int f)
        {
            if (Coded < Pictures) return double.MaxValue;
            double slack = f * PictureTime - Begin();
            // One picture may use most of the time in hand, or what a steady stream allows.
            return Math.Min(slack - Reserve, Math.Max(slack * SlackShare, PictureTime));
        }

        public void Add(int f, FrameCoder coder)
        {
            double due = f * PictureTime;
            free = Coded < Pictures ? 0 : Begin() + coder.Estimate() + coder.ShowCycles;
            if (Coded >= Pictures) Tightest = Math.Min(Tightest, due - free);
            shownBy[Coded % Pictures] = due + coder.ShowDelay + coder.ShowCycles;
            Coded++;
        }
    }
    const double SlackShare = 0.6;

    // How much later pictures copy each block, from the choices of an earlier
    // pass. Errors in a block that many pictures inherit count for more: the
    // method of x264's macroblock tree.
    sealed class Inheritance
    {
        const double Strength = 0.4, Kept = 0.97, Lowest = 0.35, Highest = 6;
        const double Noise = 4, IntraShare = 0.3;    // a rough cost of coding a block without a reference
        const int Blocks = Columns * Rows;

        sealed class Picture
        {
            public Choice[] Choices;
            public double[] Detail = new double[Blocks];     // what a block holds
            public double[] Change = new double[Blocks];     // and what its source did not give it
        }
        readonly List<Picture> pictures = new List<Picture>();

        public void Add(FrameCoder coder)
        {
            var picture = new Picture { Choices = coder.Choices };
            for (int m = 0; m < Blocks; m++) {
                var c = coder.Choices[m];
                byte[] from = coder.Earlier[c.Back];
                int start = m / Columns * 16 * Stride + m % Columns * 16;
                int shift = c.Mode >= ModeIntra ? 0 : (c.Mv[1] >> 1) * Stride + (c.Mv[0] >> 1);
                double sum = 0, squares = 0, change = 1;
                for (int i = 0; i < 256; i++) {
                    int at = start + (i >> 4) * Stride + (i & 15), v = coder.Source[at];
                    int e = v - (from == null ? 0 : from[at + shift]);
                    sum += v; squares += v * v; change += e * e;
                }
                picture.Detail[m] = 256 * Noise + (squares - sum * sum / 256) * IntraShare;
                picture.Change[m] = Math.Min(picture.Detail[m], change);
            }
            pictures.Add(picture);
        }

        public double[][] Weights()
        {
            var inherited = pictures.Select(p => new double[Blocks]).ToArray();
            var weights = new double[pictures.Count][];
            double logs = 0;
            for (int f = pictures.Count - 1; f >= 0; f--) {
                var p = pictures[f];
                weights[f] = new double[Blocks];
                for (int m = 0; m < Blocks; m++) {
                    double held = p.Detail[m] + inherited[f][m];
                    weights[f][m] = Math.Pow(held / p.Detail[m], Strength);
                    logs += Math.Log(weights[f][m]);
                    var c = p.Choices[m];
                    int source = f - 1 - c.Back;
                    if (c.Mode < ModeIntra && source >= 0) PassOn(c, m, held * (1 - p.Change[m] / p.Detail[m]) * Kept, inherited[source]);
                }
            }
            double mean = Math.Exp(logs / (Blocks * (double)pictures.Count));
            return weights.Select(w => w.Select(x => Math.Max(Lowest, Math.Min(Highest, x / mean))).ToArray()).ToArray();
        }

        // Shares `amount` among the blocks that block `m` was copied from.
        static void PassOn(Choice c, int m, double amount, double[] into)
        {
            int parts = c.Mode == ModeSplit ? 4 : 1, size = parts == 4 ? 8 : 16;
            for (int k = 0; k < parts; k++) {
                int x = m % Columns * 16 + (k & 1) * 8 + (c.Mv[2 * k] >> 1), y = m / Columns * 16 + (k >> 1) * 8 + (c.Mv[2 * k + 1] >> 1);
                for (int by = y >> 4; by <= Math.Min(Rows - 1, y + size - 1 >> 4); by++)
                    for (int bx = x >> 4; bx <= Math.Min(Columns - 1, x + size - 1 >> 4); bx++) {
                        int across = Math.Min(x + size, bx * 16 + 16) - Math.Max(x, bx * 16), down = Math.Min(y + size, by * 16 + 16) - Math.Max(y, by * 16);
                        into[by * Columns + bx] += amount * across * down / 256;
                    }
            }
        }
    }

    // Everything the coding of one picture starts from.
    sealed class Setting
    {
        public Tables Tables;
        public int[] Steps;                // for easy pictures, and for those that must be cut to fit
        public double RateWeight;
        public byte[] Source;
        public byte[][] Earlier;
        public double[] Weights;
        public ushort[] PatternCodes;
        public int[] Before;

        // `weight` is in squared fine steps.
        public FrameCoder Try(double weight, int coarse, int[] vectors, bool first)
        {
            int step = Steps[coarse];
            double lambda = RateWeight * step * step;
            weight *= Steps[0] * Steps[0];
            var coder = new FrameCoder {
                Tables = Tables, Lambda = lambda, WorkCost = weight, Coarse = coarse, Source = Source, Earlier = Earlier, Weights = Weights,
                Before = Before, PatternCodes = PatternCodes,
                Vectors = vectors, Output = new byte[FrameBytes],
                Coder = new Coder { Tables = Tables, Scale = Dequant(step), Step = step, Lambda = lambda, BlockCost = 0.9 * weight, TokenWork = 0.07 * weight } };
            coder.Run(first);
            return coder;
        }

        // The best picture within the budget: work weighs more until it fits.
        public FrameCoder Fit(double budget, bool first, bool afterCoarse, ref double weight, ref int retries)
        {
            var coder = Try(weight, afterCoarse ? 1 : 0, null, first);
            if (coder.Fits(budget)) return coder;
            var vectors = coder.Found;
            for (int round = 0; round < 3; round++) {
                double from = round == 0 && !afterCoarse ? weight : weight * 1.6;
                var tries = new FrameCoder[Tries];
                Parallel.For(0, Tries, i => tries[i] = Try(from * Math.Pow(1.6, i), 1, vectors, first));
                for (int i = 0; i < Tries; i++) {
                    retries++;
                    weight = from * Math.Pow(1.6, i);
                    coder = tries[i];
                    if (coder.Fits(budget)) return coder;
                }
            }
            return coder;
        }
    }

    // A range of pictures with its own rate weight and, optionally, an area that
    // matters more than the rest: "first-last:rateWeight[:left-top-right-bottom:gain]".
    sealed class Scene
    {
        readonly int first, last;
        public readonly double RateWeight;
        readonly int[] area;
        readonly double gain = 1;

        public Scene(string text)
        {
            var parts = text.Split(':');
            var range = parts[0].Split('-').Select(int.Parse).ToArray();
            first = range[0];
            last = range[1];
            RateWeight = double.Parse(parts[1]);
            if (parts.Length == 2) return;
            area = parts[2].Split('-').Select(int.Parse).ToArray();
            gain = double.Parse(parts[3]);
        }

        public bool Holds(int picture) { return picture >= first && picture <= last; }

        // Each block's weight, raised by the gain where the block lies within the area.
        public double[] Focus(double[] weights)
        {
            if (area == null) return weights;
            var focused = weights == null ? Enumerable.Repeat(1.0, Columns * Rows).ToArray() : (double[])weights.Clone();
            for (int row = area[1] / 16; row * 16 < area[3]; row++)
                for (int column = area[0] / 16; column * 16 < area[2]; column++) focused[row * Columns + column] *= gain;
            return focused;
        }
    }

    // Flat white, and the black of an empty picture, show the smallest error as a speck
    // or a band. A block that holds much of either counts for this much more.
    const double FlatGain = 400;
    const int FlatPixels = 64;                // of a block's 256

    static double[] KeepFlat(byte[] source, double[] weights)
    {
        bool black = true;
        for (int i = 0; i < Width * Height && black; i++) black = source[i] == 0;
        double[] raised = null;
        for (int row = 0; row < Rows; row++)
            for (int column = 0; column < Columns; column++) {
                int white = 0;
                for (int y = 0; y < 16; y++)
                    for (int x = 0; x < 16; x++)
                        if (source[(row * 16 + y) * Width + column * 16 + x] == PixelMax) white++;
                if (!black && white < FlatPixels) continue;
                if (raised == null) raised = weights == null ? Enumerable.Repeat(1.0, Columns * Rows).ToArray() : (double[])weights.Clone();
                raised[row * Columns + column] *= FlatGain;
            }
        return raised ?? weights;
    }

    static int Main(string[] args)
    {
        // pictures.ycc sound.s16 patterns.bin pictures.pat limits.bin out.ctm fineStep,coarseStep rateWeight[,scene...] passes workCost [reconstruction]
        InitTransform();
        int passes = int.Parse(args[8]);
        var steps = args[6].Split(',').Select(int.Parse).ToArray();
        double workCost = double.Parse(args[9]);
        PatternPixels = File.ReadAllBytes(args[2]);
        var codes = File.ReadAllBytes(args[3]);
        ColourLimits = File.ReadAllBytes(args[4]);
        const int CodeBytes = 2 * CodesPerBlock * Columns * Rows;
        var raw = File.ReadAllBytes(args[0]);
        int frames = raw.Length / FrameBytes;
        if (raw.Length % FrameBytes != 0 || frames == 0 || codes.Length != (long)frames * CodeBytes) throw new InvalidDataException("picture file size");
        double usualRateWeight = double.Parse(args[7].Split(',')[0]);
        var scenes = args[7].Split(',').Skip(1).Select(text => new Scene(text)).ToArray();
        var tables = Tables.Default();
        double[][] weights = null;
        var stream = new List<ushort[]>();
        var coarsePictures = new Dictionary<int, bool>();
        double error = 0;
        int retries = 0;
        Schedule schedule = null;
        for (int pass = 0; pass < passes; pass++) {
            bool final = pass == passes - 1, coarse = false;
            var counts = new Counts();
            var earlier = new byte[References][];
            var inheritance = new Inheritance();
            Stream recon = final && args.Length > 10 ? File.Create(args[10]) : null;
            schedule = new Schedule();
            error = 0; retries = 0;
            double lastWeight = 0;
            var still = new int[Columns * Rows];
            var work = new List<string> { FrameCoder.WorkHeader };
            for (int f = 0; f < frames; f++) {
                var source = new byte[FrameBytes];
                Buffer.BlockCopy(raw, f * FrameBytes, source, 0, FrameBytes);
                var patternCodes = new ushort[CodeBytes / 2];
                Buffer.BlockCopy(codes, f * CodeBytes, patternCodes, 0, CodeBytes);
                double weight = Math.Max(workCost, lastWeight / 2.5);
                bool afterCoarse = coarse && weight > workCost;
                var scene = scenes.FirstOrDefault(s => s.Holds(f));
                var blockWeights = weights == null ? null : weights[f];
                var setting = new Setting { Tables = tables, Steps = steps, RateWeight = scene == null ? usualRateWeight : scene.RateWeight, Source = source,
                    Earlier = (byte[][])earlier.Clone(), Weights = KeepFlat(source, scene == null ? blockWeights : scene.Focus(blockWeights)), Before = still, PatternCodes = patternCodes };
                var coder = setting.Fit(schedule.Budget(f), f == 0, afterCoarse, ref weight, ref retries);
                lastWeight = weight;
                coarse = coder.Coarse == 1;
                schedule.Add(f, coder);
                still = coder.Still;
                var bits = final ? new BitWriter() : null;
                counts.Patterns.Clear();
                coder.Write(bits, counts);
                work.Add(string.Join(",", coder.Work()));
                if (final) {
                    bits.Align();
                    // The decoder reads the pattern codes from the picture's end backwards.
                    counts.Patterns.Reverse();
                    bits.Words.AddRange(counts.Patterns);
                    if (bits.Words.Count > 0x7FFF) throw new InvalidDataException("picture too long");
                    coarsePictures.Add(stream.Count, coder.Coarse == 1);
                    stream.Add(bits.Words.ToArray());
                }
                if (recon != null) recon.Write(coder.Output, 0, FrameBytes);
                error += coder.Error();
                Array.Copy(earlier, 0, earlier, 1, References - 1);
                earlier[0] = coder.Output;
                if (!final) inheritance.Add(coder);
                if (final && !coder.ShownInTime) throw new InvalidDataException("picture " + f + " cannot be shown before the LCD returns");
            }
            if (recon != null) { recon.Close(); File.WriteAllLines(args[10] + ".work", work); }
            if (!final) { tables = counts.Build(); weights = inheritance.Weights(); }
        }
        var samples = File.ReadAllBytes(args[1]);
        var pcm = new short[samples.Length / 2];
        Buffer.BlockCopy(samples, 0, pcm, 0, samples.Length);
        var sound = EncodeSound(pcm);
        using (var w = new BinaryWriter(File.Create(args[5]))) {
            // Header: magic, frame count, both quantiser steps, sound offset, then the codes and pictures.
            w.Write(0x324D5443u); w.Write((ushort)frames); w.Write((byte)steps[0]); w.Write((byte)steps[1]); w.Write(0u); w.Write((uint)pcm.Length);
            WriteCode(w, tables.Coefficients[0]); WriteCode(w, tables.Coefficients[1]);
            WriteCode(w, tables.Mode); WriteCode(w, tables.Mv);
            for (int i = 0; i < stream.Count; i++) {
                bool coarse = coarsePictures.ContainsKey(i) && coarsePictures[i];
                w.Write((ushort)(stream[i].Length | (coarse ? 0x8000 : 0)));
                foreach (ushort v in stream[i]) w.Write(v);
            }
            while (w.BaseStream.Position % 4 != 0) w.Write((byte)0);
            long at = w.BaseStream.Position;
            w.Write(sound);
            while (w.BaseStream.Position % 4 != 0) w.Write((byte)0);
            w.BaseStream.Position = 8; w.Write((uint)at);
        }
        long video = stream.Sum(v => 2L + 2 * v.Length);
        Console.WriteLine("{{\"frames\":{0},\"video_bytes\":{1},\"sound_bytes\":{2},\"luma_psnr\":{3:F2},\"largest_picture\":{4},\"retries\":{5},\"tightest_vblanks\":{6:F2},\"coarse\":{7} }}",
            frames, video, sound.Length, 10 * Math.Log10(PixelMax * PixelMax / (error / schedule.Coded)),
            stream.Max(v => 2 * v.Length), retries, schedule.Tightest / 280896, coarsePictures.Values.Count(c => c));
        return 0;
    }
}
