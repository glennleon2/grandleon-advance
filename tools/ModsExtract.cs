// Decodes one DS movie: every picture as RGB888, and the sound as a WAV file and
// one raw file per channel.
//   ModsExtract input.mods output-directory

using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Text;
using LibMobiclip.Codec.Mobiclip;
using LibMobiclip.Codec.Sx;
using LibMobiclip.Containers.Mods;
using LibMobiclip.Utils;

static class ModsExtract
{
    const int Width = 256, Height = 192, Channels = 2, SampleRate = 32000;
    const int PacketSamples = 128, WaveHeaderBytes = 44;

    static void Require(bool condition, string message)
    {
        if (!condition) throw new InvalidDataException(message);
    }

    static void WriteWaveHeader(BinaryWriter output, uint bytes)
    {
        output.Seek(0, SeekOrigin.Begin);
        output.Write(Encoding.ASCII.GetBytes("RIFF"));
        output.Write(bytes + 36);
        output.Write(Encoding.ASCII.GetBytes("WAVEfmt "));
        output.Write(16);
        output.Write((ushort)1);
        output.Write((ushort)Channels);
        output.Write(SampleRate);
        output.Write(SampleRate * Channels * 2);
        output.Write((ushort)(Channels * 2));
        output.Write((ushort)16);
        output.Write(Encoding.ASCII.GetBytes("data"));
        output.Write(bytes);
    }

    static ModsDemuxer Open(string path)
    {
        var movie = new ModsDemuxer(new MemoryStream(File.ReadAllBytes(path), false));
        var header = movie.Header;
        Require(header.ModsString == "MODS" && header.TagId == 0x334e, "Unexpected source MODS variant");
        Require(header.Width == Width && header.Height == Height, "Unexpected source geometry");
        Require(header.FrameCount > 0 && header.FrameCount <= 10000, "Unexpected source picture count");
        Require(header.AudioCodec == 1 && header.NbChannel == Channels && header.Frequency == SampleRate,
            "Unsupported source audio format");
        Require(movie.KeyFrames.Length > 0 && movie.KeyFrames[0].FrameNumber == 0, "Missing first key frame");
        return movie;
    }

    static void WritePicture(MobiclipDecoder decoder, BinaryWriter output)
    {
        using (Bitmap picture = decoder.DecodeFrame()) {
            Require(picture != null && picture.Width == Width && picture.Height == Height, "Missing decoded picture");
            var bytes = new byte[Width * Height * 3];
            for (int i = 0; i < picture.Pixels.Length; i++) {
                int pixel = picture.Pixels[i];
                bytes[3 * i] = (byte)(pixel >> 16);
                bytes[3 * i + 1] = (byte)(pixel >> 8);
                bytes[3 * i + 2] = (byte)pixel;
            }
            output.Write(bytes);
        }
    }

    // The movie's sound: packets of the two channels in turn, joined into stereo samples.
    sealed class Sound : IDisposable
    {
        readonly SxDecoder[] decoders;
        readonly BinaryWriter wave;
        readonly BinaryWriter[] files;
        readonly Queue<short>[] waiting = { new Queue<short>(), new Queue<short>() };
        public readonly long[] ChannelSamples = new long[Channels];
        public long Samples;
        public uint Packets;
        int channel;

        public Sound(ModsDemuxer movie, string directory)
        {
            decoders = movie.AudioCodebooks.Take(Channels).Select(book => new SxDecoder { Codebook = book }).ToArray();
            wave = new BinaryWriter(File.Create(Path.Combine(directory, "audio.wav")));
            files = Enumerable.Range(0, Channels)
                .Select(c => new BinaryWriter(File.Create(Path.Combine(directory, "audio-channel-" + c + ".s16le"))))
                .ToArray();
            WriteWaveHeader(wave, 0);
        }

        // MODS counts groups, each of one packet per channel.
        public void Decode(byte[] frame, int offset, uint groups, uint index)
        {
            for (uint packet = 0; packet < groups * Channels; packet++) {
                var decoder = decoders[channel];
                decoder.Data = frame;
                decoder.Offset = offset;
                short[] values = decoder.Decode();
                Require(values.Length == PacketSamples && decoder.Offset > offset && decoder.Offset <= frame.Length,
                    "Invalid audio packet");
                offset = decoder.Offset;
                foreach (short value in values) {
                    waiting[channel].Enqueue(value);
                    files[channel].Write(value);
                }
                ChannelSamples[channel] += values.Length;
                channel = (channel + 1) % Channels;
                Packets++;
            }
            Require(frame.Length - offset >= 0 && frame.Length - offset <= 3,
                "Audio packets do not exhaust source picture " + index);
            while (waiting.All(queue => queue.Count > 0)) {
                foreach (var queue in waiting) wave.Write(queue.Dequeue());
                Samples++;
            }
        }

        public void Finish()
        {
            Require(waiting.All(queue => queue.Count == 0) && channel == 0, "Unexpected channel remainder at the end");
            long bytes = wave.BaseStream.Length - WaveHeaderBytes;
            Require(bytes > 0 && bytes <= UInt32.MaxValue - 36, "Invalid sound length");
            WriteWaveHeader(wave, (uint)bytes);
        }

        public void Dispose()
        {
            wave.Dispose();
            foreach (var file in files) file.Dispose();
        }
    }

    static void Export(string input, string directory)
    {
        var movie = Open(input);
        var decoder = new MobiclipDecoder(Width, Height, MobiclipDecoder.MobiclipVersion.ModsDS);
        uint groups;
        bool isKey;

        Directory.CreateDirectory(directory);
        using (var pictures = new BinaryWriter(File.Create(Path.Combine(directory, "frames.rgb"))))
        using (var sound = new Sound(movie, directory)) {
            for (uint index = 0; index < movie.Header.FrameCount; index++) {
                byte[] frame = movie.ReadFrame(out groups, out isKey);
                Require(frame != null && frame.Length > 0 && frame.Length <= movie.Header.BiggestFrame,
                    "Missing or oversized source picture");
                decoder.Data = frame;
                decoder.Offset = 0;
                WritePicture(decoder, pictures);
                int offset = decoder.Offset - 2;
                if ((IOUtil.ReadU16LE(frame, 0) & 0x8000) != 0) offset += 4;
                Require(offset >= 0 && offset <= frame.Length, "Invalid audio start");
                sound.Decode(frame, offset, groups, index);
            }
            Require(movie.ReadFrame(out groups, out isKey) == null, "Unexpected extra source picture");
            sound.Finish();
            File.WriteAllText(Path.Combine(directory, "decoded.json"),
                "{\"frames\":" + movie.Header.FrameCount + ",\"width\":" + Width + ",\"height\":" + Height +
                ",\"fps_q24\":" + movie.Header.Fps + ",\"sample_rate\":" + SampleRate +
                ",\"channels\":" + Channels + ",\"samples_per_channel\":" + sound.Samples +
                ",\"source_channel_samples\":[" + string.Join(",", sound.ChannelSamples) + "]" +
                ",\"audio_packets\":" + sound.Packets + "}\n");
        }
    }

    static int Main(string[] args)
    {
        if (args.Length != 2) {
            Console.Error.WriteLine("Usage: ModsExtract input.mods output-directory");
            return 1;
        }
        try {
            Export(args[0], args[1]);
            return 0;
        } catch (Exception error) {
            Console.Error.WriteLine(error);
            return 1;
        }
    }
}
