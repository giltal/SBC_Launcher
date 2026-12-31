// SBC Imager, the part without Windows' disks or windows: reads partition tables, decides what is written where, writes and checks.
// docs/IMAGER.md. C# 5, for the compiler that every Windows has.
using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Security.Cryptography;
using System.Text;

namespace SbcImager
{
	/// Something the user can understand and act on
	class UserError : Exception { public UserError(string s) : base(s) { } }
	class Cancelled : Exception { }

	/// A card, or a file that stands for one. Offsets and sizes are whole sectors.
	abstract class Card : IDisposable
	{
		public const int Sector = 512;
		public abstract long Length { get; }
		public abstract void Read(long at, byte[] b, int n);
		public abstract void Write(long at, byte[] b, int n);
		public abstract void Flush();
		public abstract void Dispose();
		public long Sectors { get { return Length / Sector; } }
		public byte[] Get(long sector, int count) { byte[] b = new byte[count * Sector]; Read(sector * Sector, b, b.Length); return b; }
	}

	class FileCard : Card
	{
		readonly FileStream f;
		public FileCard(string path, bool write) { f = new FileStream(path, FileMode.Open, write ? FileAccess.ReadWrite : FileAccess.Read, FileShare.ReadWrite); }
		public override long Length { get { return f.Length / Sector * Sector; } }
		public override void Read(long at, byte[] b, int n) { f.Position = at; if (Util.Fill(f, b, n) != n) throw new IOException("The card ends too early."); }
		public override void Write(long at, byte[] b, int n) { if (at + n > Length) throw new IOException("Behind the end of the card."); f.Position = at; f.Write(b, 0, n); }
		public override void Flush() { f.Flush(true); }
		public override void Dispose() { f.Dispose(); }
	}

	static class Util
	{
		public static int Fill(Stream s, byte[] b, int n) { int k = 0, r; while (k < n && (r = s.Read(b, k, n - k)) > 0) k += r; return k; }
		public static uint U32(byte[] b, int at) { return BitConverter.ToUInt32(b, at); }
		public static long I64(byte[] b, int at) { return BitConverter.ToInt64(b, at); }
		public static void Put(byte[] b, int at, uint v) { BitConverter.GetBytes(v).CopyTo(b, at); }
		public static void Put(byte[] b, int at, long v) { BitConverter.GetBytes(v).CopyTo(b, at); }
		public static string Ascii(byte[] b, int at, int n) { return Encoding.ASCII.GetString(b, at, n); }
		public static bool Zero(byte[] b, int from, int n) { for (int i = from; i < from + n; i++) if (b[i] != 0) return false; return true; }
		public static bool Same(byte[] a, byte[] b, int n) { for (int i = 0; i < n; i++) if (a[i] != b[i]) return false; return true; }
		static uint[] crc;
		public static uint Crc(byte[] b, int from, int n)
		{
			if (crc == null) { uint[] t = new uint[256]; for (uint i = 0; i < 256; i++) { uint c = i; for (int k = 0; k < 8; k++) c = (c & 1) != 0 ? 0xEDB88320 ^ (c >> 1) : c >> 1; t[i] = c; } crc = t; }
			uint r = 0xFFFFFFFF; for (int i = from; i < from + n; i++) r = crc[(r ^ b[i]) & 255] ^ (r >> 8); return ~r;
		}
		public static string Size(long bytes)
		{
			double m = bytes / 1048576.0; var c = System.Globalization.CultureInfo.InvariantCulture;
			return m >= 1024 ? (m / 1024).ToString(m >= 10240 ? "0.0" : "0.00", c) + " GB" : m.ToString("0", c) + " MB";
		}
	}

	/// An image: .img, or one packed as .gz or .zip
	class Image
	{
		public readonly string Path; public long Length; public Table Table; public byte[] Head;
		public const int HeadSize = 32 << 20;      // with all that may lie before the first partition
		string entry;
		Image(string p) { Path = p; }
		public static Image Open(string path, Action<long> progress, Func<bool> stop)
		{
			Image m = new Image(path); string e = System.IO.Path.GetExtension(path).ToLowerInvariant();
			if (e == ".xz" || e == ".zst" || e == ".7z" || e == ".bz2") throw new UserError("Please unpack this file first. The imager reads .img, .img.gz and .zip.");
			try {
				if (e == ".zip") using (ZipArchive z = ZipFile.OpenRead(path)) {
					var l = z.Entries.Where(x => x.Name.EndsWith(".img", StringComparison.OrdinalIgnoreCase)).ToList();
					if (l.Count != 1) throw new UserError(l.Count == 0 ? "There is no .img file in this .zip." : "There is more than one .img file in this .zip. Please unpack the right one.");
					m.entry = l[0].FullName;
				}
				bool packed = e == ".zip" || e == ".gz";
				using (Stream s = m.Stream()) {
					m.Head = new byte[HeadSize]; long n = Util.Fill(s, m.Head, HeadSize);
					if (n < HeadSize) Array.Resize(ref m.Head, (int)((n + 511) / 512 * 512));
					if (packed) {      // the size is only known after unpacking it once; a damaged file is found before anything is written
						byte[] b = new byte[1 << 20]; int r;
						while ((r = s.Read(b, 0, b.Length)) > 0) { n += r; if (progress != null) progress(n); if (stop != null && stop()) throw new Cancelled(); }
					} else n = new FileInfo(path).Length;
					m.Length = (n + 511) / 512 * 512;
				}
			} catch (InvalidDataException) { throw new UserError("This file is damaged and cannot be unpacked."); }
			if (m.Length < 1 << 20) throw new UserError("This file is too small to be a card image.");
			m.Table = Table.Read((at, n) => { byte[] b = new byte[n]; if (at + n > m.Head.Length) throw new UserError("The image's partition table is in an unusual place."); Array.Copy(m.Head, at, b, 0, n); return b; }, m.Length / 512, false);
			foreach (Part p in m.Table.Parts) if (p.End > m.Length / 512) throw new UserError("The image is not complete: partition " + p.Number + " goes past its end. Was the download or copy interrupted?");
			return m;
		}
		public Stream Stream()
		{
			if (entry != null) { ZipArchive z = ZipFile.OpenRead(Path); return new Owned(z.GetEntry(entry).Open(), z); }
			Stream f = new FileStream(Path, FileMode.Open, FileAccess.Read, FileShare.Read, 1 << 20, FileOptions.SequentialScan);
			return Path.EndsWith(".gz", StringComparison.OrdinalIgnoreCase) ? new GZipStream(f, CompressionMode.Decompress) : f;
		}
		class Owned : Stream      // closes the archive with the entry
		{
			readonly Stream s; readonly IDisposable o; public Owned(Stream s, IDisposable o) { this.s = s; this.o = o; }
			public override int Read(byte[] b, int at, int n) { return s.Read(b, at, n); }
			public override bool CanRead { get { return true; } } public override bool CanSeek { get { return false; } } public override bool CanWrite { get { return false; } }
			public override long Length { get { throw new NotSupportedException(); } } public override long Position { get { throw new NotSupportedException(); } set { throw new NotSupportedException(); } }
			public override void Flush() { } public override long Seek(long o, SeekOrigin w) { throw new NotSupportedException(); } public override void SetLength(long v) { throw new NotSupportedException(); }
			public override void Write(byte[] b, int at, int n) { throw new NotSupportedException(); }
			protected override void Dispose(bool d) { if (d) { s.Dispose(); o.Dispose(); } base.Dispose(d); }
		}
	}

	class Part
	{
		public int Number; public long Start, Size; public byte Type; public Guid TypeId; public string Name = ""; public byte[] Raw;      // Raw: 16 bytes of an MBR, 128 or more of a GPT
		public string Fs = "", Label = ""; public bool Lost;      // Lost: not in the table, found by looking
		public long End { get { return Start + Size; } }
		public bool Over(long from, long to) { return Start < to && End > from; }
		public string Title { get { return Label != "" ? Label : Name != "" ? Name : "Partition " + Number; } }
	}

	enum Kind { None, Mbr, Gpt }

	class Table
	{
		public Kind Kind; public List<Part> Parts = new List<Part>(); public byte[] First, Header, Entries;      // Header: 1 sector, Entries: whole sectors
		public static readonly Guid Basic = new Guid("EBD0A0A2-B9E5-4433-87C0-68B6B72699C7"), Linux = new Guid("0FC63DAF-8483-4772-8E79-3D69D8477DE4");
		public long EntriesAt { get { return Util.I64(Header, 72); } }
		public int EntrySize { get { return (int)Util.U32(Header, 84); } }

		static bool GoodHeader(byte[] h, long at)
		{
			if (Util.Ascii(h, 0, 8) != "EFI PART") return false;
			uint n = Util.U32(h, 12); if (n < 92 || n > 512) return false;
			byte[] c = (byte[])h.Clone(); Util.Put(c, 16, 0u); uint size = Util.U32(h, 84), num = Util.U32(h, 80);
			return Util.Crc(c, 0, (int)n) == Util.U32(h, 16) && Util.I64(h, 24) == at && size >= 128 && size <= 1024 && size % 128 == 0 && num > 0 && num <= 1024;
		}
		public static Table Read(Func<long, int, byte[]> get, long sectors, bool useCopy)
		{
			Table t = new Table(); byte[] m = t.First = get(0, 512);
			if (m[510] != 0x55 || m[511] != 0xAA) return t;
			string fs = Util.Ascii(m, 3, 8); if (fs == "EXFAT   " || fs == "NTFS    " || Util.Ascii(m, 54, 3) == "FAT" || Util.Ascii(m, 82, 5) == "FAT32") return t;      // one file system and no table
			bool gpt = false; for (int i = 0; i < 4; i++) if (m[450 + 16 * i] == 0xEE) gpt = true;
			if (gpt) {
				foreach (long at in useCopy ? new long[] { 1, sectors - 1 } : new long[] { 1 }) {
					byte[] h = get(at * 512, 512); if (!GoodHeader(h, at)) continue;
					int size = (int)Util.U32(h, 84), num = (int)Util.U32(h, 80), bytes = (size * num + 511) / 512 * 512; long ea = Util.I64(h, 72);
					if (ea < 1 || ea * 512 + bytes > sectors * 512) continue;
					byte[] e = get(ea * 512, bytes); if (Util.Crc(e, 0, size * num) != Util.U32(h, 88)) continue;
					t.Kind = Kind.Gpt; t.Header = h; t.Entries = e;
					for (int i = 0; i < num; i++) {
						if (Util.Zero(e, i * size, 16)) continue;
						Part p = new Part { Number = i + 1, Start = Util.I64(e, i * size + 32), Raw = new byte[size] }; p.Size = Util.I64(e, i * size + 40) - p.Start + 1; Array.Copy(e, i * size, p.Raw, 0, size);
						byte[] g = new byte[16]; Array.Copy(p.Raw, g, 16); p.TypeId = new Guid(g); p.Name = Encoding.Unicode.GetString(p.Raw, 56, 72).Split('\0')[0]; t.Parts.Add(p);
					}
					Check(t, sectors); return t;
				}
				throw new UserError("The partition table (GPT) is damaged.");
			}
			for (int i = 0; i < 4; i++) {
				int o = 446 + 16 * i; if (m[o + 4] == 0) continue;
				if ((m[o] & 0x7F) != 0) throw new UserError("The partition table (MBR) is damaged.");
				Part p = new Part { Number = i + 1, Type = m[o + 4], Start = Util.U32(m, o + 8), Size = Util.U32(m, o + 12), Raw = new byte[16] }; Array.Copy(m, o, p.Raw, 0, 16); t.Parts.Add(p);
			}
			t.Kind = Kind.Mbr; Check(t, sectors); return t;
		}
		static void Check(Table t, long sectors)
		{
			var l = t.Parts.OrderBy(p => p.Start).ToList();
			for (int i = 0; i < l.Count; i++) {
				if (l[i].Start < 1 || l[i].Size < 1) throw new UserError("The partition table is damaged: partition " + l[i].Number + " has no sensible place.");
				if (i > 0 && l[i].Start < l[i - 1].End) throw new UserError("The partition table is damaged: partitions " + l[i - 1].Number + " and " + l[i].Number + " overlap.");
			}
		}
	}

	/// What is in a partition: only as much as the plan and the screen need
	static class Fs
	{
		public static void Look(Card c, Part p)
		{
			if (p.Size < 8 || p.End > c.Sectors) return;
			byte[] b = c.Get(p.Start, 8); string s = Util.Ascii(b, 3, 8);
			if (s == "EXFAT   ") { p.Fs = "exFAT"; p.Label = ExLabel(c, p, b); }
			else if (s == "NTFS    ") p.Fs = "NTFS";
			else if (Util.Ascii(b, 82, 5) == "FAT32") { p.Fs = "FAT32"; p.Label = Util.Ascii(b, 71, 11).Trim(); }
			else if (Util.Ascii(b, 54, 3) == "FAT") { p.Fs = "FAT"; p.Label = Util.Ascii(b, 43, 11).Trim(); }
			else if (Util.Ascii(b, 0, 4) == "hsqs") p.Fs = "squashfs";
			else if (b[1080] == 0x53 && b[1081] == 0xEF) { p.Fs = "ext4"; p.Label = Util.Ascii(b, 1024 + 120, 16).Split('\0')[0]; }
			if (p.Label == "NO NAME") p.Label = "";
		}
		static string ExLabel(Card c, Part p, byte[] b)
		{
			int spc = b[109]; if (b[108] != 9 || spc > 16) return "";
			long at = p.Start + Util.U32(b, 88) + ((long)Util.U32(b, 96) - 2 << spc); if (at < p.Start || at + 8 > p.End) return "";
			byte[] d = c.Get(at, Math.Min(8, 1 << spc));
			for (int i = 0; i < d.Length && d[i] != 0; i += 32) if (d[i] == 0x83 && d[i + 1] <= 11) return Encoding.Unicode.GetString(d, i + 2, d[i + 1] * 2);
			return "";
		}
		/// An exFAT that no table names: its start is checked with exFAT's own checksum
		public static long ExSize(Card c, long start)
		{
			if (start + 2048 > c.Sectors) return 0;
			byte[] b = c.Get(start, 12); if (Util.Ascii(b, 3, 8) != "EXFAT   " || b[510] != 0x55 || b[511] != 0xAA) return 0;
			uint s = 0; for (int i = 0; i < 11 * 512; i++) if (i != 106 && i != 107 && i != 112) s = ((s & 1) != 0 ? 0x80000000 : 0) + (s >> 1) + b[i];
			long n = Util.I64(b, 72); return Util.U32(b, 11 * 512) == s && n >= 2048 && start + n <= c.Sectors ? n : 0;
		}
	}

	enum Fate { Keep, KeepSettings, Replace, Remove }
	class Old { public Part Part; public Fate Fate; }
	struct Range { public long From, To; public Range(long f, long t) { From = f; To = t; } public bool Over(long f, long t) { return From < t && To > f; } }      // sectors
	class Patch { public long At; public byte[] Data; public long End { get { return At + Data.Length / 512; } } }

	/// All that will happen to a card, before anything does
	class Plan
	{
		public const long Games = 4194304;      // sector 2 GiB: where every board of ours has the partition "sd" (os/board/common/overlay-dev/usr/bin/sbc-sd)
		static readonly string[] Leftover = { "kernel_a", "system_b", "kernel_b" };      // made by the first update over the network, made again by the next (core/lxupdate.c)

		public bool Keep; public Image Image; public long CardSectors, BodyEnd; public byte[] CardFirst;
		public List<Old> Card = new List<Old>(); public List<Part> After = new List<Part>(); public List<string> Notes = new List<string>();
		public List<Range> Safe = new List<Range>();       // never written to
		public List<Range> Skip = new List<Range>();       // inside the image, left alone or written last
		public List<Patch> Wipe = new List<Patch>(), Tables = new List<Patch>();
		public bool CanKeepSettings;

		public static List<Part> Look(Card c, out Table t)
		{
			t = Table.Read((at, n) => { byte[] b = new byte[n]; c.Read(at, b, n); return b; }, c.Sectors, true);
			var l = t.Parts.OrderBy(p => p.Start).ToList();
			if (!l.Any(p => p.Over(Games, Games + 1))) {      // written with another imager since: the files are there, the entry is not
				long n = Fs.ExSize(c, Games); if (n > 0 && !l.Any(p => p.Over(Games, Games + n))) l.Add(new Part { Number = 4, Start = Games, Size = n, Type = 7, TypeId = Table.Basic, Name = "sd", Lost = true });
			}
			foreach (Part p in l) Fs.Look(c, p);
			return l.OrderBy(p => p.Start).ToList();
		}

		public static Plan Make(Image im, Card c, bool keep, bool settings, bool games = false)      // games: an erased card gets its games partition named at once, for files put there before the first start; Windows has to format it
		{
			Plan q = new Plan { Keep = keep, Image = im, CardSectors = c.Sectors, CardFirst = c.Get(0, 1) }; Table old; List<Part> parts;
			try { parts = Look(c, out old); }
			catch (UserError e) { if (keep) throw new UserError(e.Message + " So it is not certain where the games are, and nothing can be kept."); parts = new List<Part>(); old = new Table(); }
			if (im.Table.Kind == Kind.None && keep) throw new UserError("This image has no partition table, so nothing can be kept beside it. It can only be written to the whole card.");
			// a GPT's copy lies behind the image's last partition; ours goes to the end of the card
			q.BodyEnd = im.Table.Kind == Kind.Gpt ? im.Table.Parts.Select(p => p.End).DefaultIfEmpty(im.Length / 512).Max() : im.Length / 512;
			if (Math.Max(q.BodyEnd, im.Length / 512) > c.Sectors) throw new UserError("The card is too small: the image needs " + Util.Size(im.Length) + ", the card has " + Util.Size(c.Length) + ".");

			var kept = new List<Part>();
			foreach (Part p in parts) {
				Old o = new Old { Part = p, Fate = Fate.Replace }; q.Card.Add(o); if (!keep) { o.Fate = p.Start < q.BodyEnd ? Fate.Replace : Fate.Remove; continue; }
				if (old.Kind == Kind.Gpt && Leftover.Contains(p.Name) && p.End <= Games) o.Fate = Fate.Remove;
				else if (!p.Over(0, q.BodyEnd)) {
					if (p.End > c.Sectors) throw new UserError("Partition " + p.Number + " goes past the end of the card. Was this card copied from a bigger one?");
					o.Fate = Fate.Keep; kept.Add(p);
				}
				else if (p.Fs == "exFAT" || p.Fs == "NTFS") throw new UserError("The image needs the first " + Util.Size(q.BodyEnd * 512) + ", but \"" + p.Title + "\" begins at " + Util.Size(p.Start * 512) + ". It would be damaged, so nothing is written. Copy its files to the PC, then erase the whole card.");
			}
			if (keep && kept.Count == 0) throw new UserError("There is no partition behind the system that could be kept.");
			foreach (Part p in kept) q.Safe.Add(new Range(p.Start, p.End));

			// The board's settings: the same place in the image and on the card, and the same kind of thing there
			if (keep) foreach (Old o in q.Card) if (o.Fate == Fate.Replace && o.Part.Fs == "ext4" && o.Part.Label == "data" && im.Table.Parts.Any(p => p.Start == o.Part.Start && p.Size == o.Part.Size)) {
				q.CanKeepSettings = true; if (settings) { o.Fate = Fate.KeepSettings; Range r = new Range(o.Part.Start, o.Part.End); q.Safe.Add(r); q.Skip.Add(r); }
			}
			if (settings && !q.CanKeepSettings) throw new UserError("The settings cannot be kept: they are in another place in this image.");

			foreach (Part p in im.Table.Parts) q.After.Add(p);
			if (im.Table.Kind == Kind.Mbr) q.MakeMbr(kept, c); else if (im.Table.Kind == Kind.Gpt) {
				if (games && !keep) { long n = (c.Sectors - 34 - Games) / 2048 * 2048; if (n < 1048576) throw new UserError("The card is too small for games."); kept.Add(new Part { Number = 4, Start = Games, Size = n, Fs = "exFAT", Name = "sd" }); }
				q.MakeGpt(kept);
			}
			foreach (Part p in q.After) if (p.Fs == "" && im.Table.Parts.Contains(p)) { Part w = q.Card.Where(o => o.Fate == Fate.KeepSettings && o.Part.Start == p.Start).Select(o => o.Part).FirstOrDefault(); if (w != null) p.Fs = w.Fs; Old l = q.Card.FirstOrDefault(o => o.Part.Start == p.Start); if (l != null && p.Name == "") p.Label = l.Part.Label; }      // the same place has the same name

			// What must not be found again. In a removed place an old kernel would be started with the new system (boot.cmd looks there first).
			if (keep) { foreach (Old o in q.Card) if (o.Fate == Fate.Remove) q.AddWipe(o.Part.Start, o.Part.End); }
			else { foreach (Part p in parts) q.AddWipe(p.Start, p.End); q.AddWipe(Games, c.Sectors); q.AddWipe(Math.Max(0, c.Sectors - 2048), c.Sectors); }      // else the board would find the old games, and keep them

			if (im.Table.Kind == Kind.Mbr && Util.U32(im.Head, 440) == 0x5bc1a733 && Util.Zero(im.Head, 512, im.Head.Length - 512))
				q.Notes.Add("This image has no firmware in it. That is right for an Orange Pi 4 Pro. A Zero 3W will not start with it: use the image made by card.sh.");
			if (q.Card.Any(o => o.Part.Lost && o.Fate == Fate.Keep)) q.Notes.Add("The games partition is missing in the card's table, but its files are there. It will be put back.");
			q.Prove(); return q;
		}
		void AddWipe(long from, long end)      // the first MiB, where the image does not write anyway
		{
			from = Math.Max(from, BodyEnd); end = Math.Min(Math.Min(end, from + 2048), CardSectors); if (end > from) Wipe.Add(new Patch { At = from, Data = new byte[(end - from) * 512] });
		}
		void MakeMbr(List<Part> kept, Card c)
		{
			byte[] m = (byte[])Image.Table.First.Clone(); Skip.Add(new Range(0, 1));
			foreach (Part p in kept) {
				Func<int, bool> free = i => m[446 + 16 * i + 4] == 0;
				int n = p.Number <= 4 && free(p.Number - 1) ? p.Number - 1 : Enumerable.Range(0, 4).Where(free).DefaultIfEmpty(-1).First();
				if (n < 0) throw new UserError("The image's table has no free place for \"" + p.Title + "\": it can hold four partitions.");
				byte[] e = new byte[16];
				if (p.Raw != null && p.Raw.Length == 16) { e = (byte[])p.Raw.Clone(); e[0] = 0; }
				else {
					if (p.End > uint.MaxValue) throw new UserError("The card is too big for this image's kind of partition table.");
					e[4] = (byte)(p.Fs == "exFAT" || p.Fs == "NTFS" ? 7 : p.Fs.StartsWith("FAT") ? 0x0C : 0x83); e[1] = e[5] = 0xFE; e[2] = e[3] = e[6] = e[7] = 0xFF;      // too far for cylinders and heads
					Util.Put(e, 8, (uint)p.Start); Util.Put(e, 12, (uint)p.Size);
				}
				e.CopyTo(m, 446 + 16 * n); After.Add(new Part { Number = n + 1, Start = p.Start, Size = p.Size, Type = e[4], Fs = p.Fs, Label = p.Label, Name = p.Name });
			}
			long last = CardSectors - 1;      // a GPT that was here before leaves its copy at the end
			if (last >= BodyEnd && !Safe.Any(r => r.Over(last, last + 1)) && Util.Ascii(c.Get(last, 1), 0, 8) == "EFI PART") Wipe.Add(new Patch { At = last, Data = new byte[512] });
			Tables.Add(new Patch { At = 0, Data = m });
		}
		void MakeGpt(List<Part> kept)
		{
			Table t = Image.Table; byte[] e = (byte[])t.Entries.Clone(), h = (byte[])t.Header.Clone(), m = (byte[])t.First.Clone();
			int size = t.EntrySize, num = (int)Util.U32(h, 80), es = e.Length / 512; long last = CardSectors - 1, usable = last - es - 1;
			if (BodyEnd > usable + 1) throw new UserError("The card is too small for this image.");
			foreach (Part p in kept) {
				if (p.End > usable + 1) throw new UserError("\"" + p.Title + "\" fills the card to its very end, where this image needs " + (es + 1) + " sectors for the copy of its partition table. This happens when a card changes from an Orange Pi to a ROCK 2F. Copy the files to the PC, then erase the whole card.");
				Func<int, bool> free = i => Util.Zero(e, i * size, 16);
				int n = p.Number <= num && free(p.Number - 1) ? p.Number - 1 : Enumerable.Range(0, num).Where(free).DefaultIfEmpty(-1).First(); if (n < 0) throw new UserError("The image's table has no free place.");
				byte[] r = new byte[size];
				if (p.Raw != null && p.Raw.Length >= 128) Array.Copy(p.Raw, r, Math.Min(size, p.Raw.Length));
				else {
					if (p.Type == 5 || p.Type == 0x0F || p.Type == 0x85) throw new UserError("The card has an extended partition, which this image's kind of table cannot hold.");
					(p.Fs == "exFAT" || p.Fs == "NTFS" || p.Fs.StartsWith("FAT") ? Table.Basic : Table.Linux).ToByteArray().CopyTo(r, 0); Guid.NewGuid().ToByteArray().CopyTo(r, 16);
					Util.Put(r, 32, p.Start); Util.Put(r, 40, p.End - 1); if (p.Start == Games) Encoding.Unicode.GetBytes("sd").CopyTo(r, 56);
				}
				r.CopyTo(e, n * size); After.Add(new Part { Number = n + 1, Start = p.Start, Size = p.Size, Fs = p.Fs, Label = p.Label, Name = p.Start == Games ? "sd" : p.Name });
			}
			for (int i = 0; i < 4; i++) if (m[450 + 16 * i] == 0xEE) Util.Put(m, 446 + 16 * i + 12, (uint)Math.Min(last, uint.MaxValue));
			Util.Put(h, 48, usable); Util.Put(h, 88, Util.Crc(e, 0, size * num));
			byte[] copy = (byte[])h.Clone(); Util.Put(h, 24, 1L); Util.Put(h, 32, last); Util.Put(copy, 24, last); Util.Put(copy, 32, 1L); Util.Put(copy, 72, last - es);
			foreach (byte[] x in new[] { h, copy }) { Util.Put(x, 16, 0u); Util.Put(x, 16, Util.Crc(x, 0, (int)Util.U32(x, 12))); }
			long at = t.EntriesAt; foreach (Part p in t.Parts) if (p.Over(0, 2) || p.Over(at, at + es)) throw new UserError("The image's partition table is damaged.");
			Skip.Add(new Range(0, 2)); Skip.Add(new Range(at, at + es));
			Tables.Add(new Patch { At = last - es, Data = e }); Tables.Add(new Patch { At = last, Data = copy }); Tables.Add(new Patch { At = at, Data = e }); Tables.Add(new Patch { At = 1, Data = h }); Tables.Add(new Patch { At = 0, Data = m });
		}
		/// The new table read back as the board will, and no write near what is kept
		void Prove()
		{
			foreach (Patch p in Wipe.Concat(Tables)) if (Safe.Any(r => r.Over(p.At, p.End))) throw new InvalidOperationException("The plan touches a partition that is kept.");
			if (Safe.Any(r => r.From < BodyEnd && !Skip.Any(s => s.From == r.From && s.To == r.To))) throw new InvalidOperationException("The image reaches into a partition that is kept.");
			if (Image.Table.Kind == Kind.None) return;
			Table t = Table.Read((at, n) => { byte[] b = new byte[n]; foreach (Patch p in Tables) for (int i = 0; i < n; i += 512) { long s = at / 512 + i / 512; if (s >= p.At && s < p.End) Array.Copy(p.Data, (s - p.At) * 512, b, i, 512); } return b; }, CardSectors, false);
			if (t.Parts.Count != After.Count || After.Any(a => !t.Parts.Any(p => p.Number == a.Number && p.Start == a.Start && p.Size == a.Size))) throw new InvalidOperationException("The new partition table is not as planned.");
		}
	}

	class Writer
	{
		const int Chunk = 4 << 20;
		readonly Plan q; readonly Card c; readonly Action<string, double> say; readonly Func<bool> stop;
		public Writer(Plan q, Card c, Action<string, double> say, Func<bool> stop) { this.q = q; this.c = c; this.say = say; this.stop = stop; }

		void Put(long sector, byte[] b, int n)      // the only way to the card
		{
			long end = sector + n / 512; foreach (Range r in q.Safe) if (r.Over(sector, end)) throw new InvalidOperationException("Stopped: a write into a partition that is kept.");
			c.Write(sector * 512, b, n);
		}
		string Mark(Range r)      // of what is kept: its first and last MiB, and one in the middle
		{
			using (SHA256 h = SHA256.Create()) {
				long n = Math.Min(2048, r.To - r.From); byte[] b = new byte[n * 512];
				foreach (long at in new[] { r.From, r.From + (r.To - r.From - n) / 2, r.To - n }) { c.Read(at * 512, b, b.Length); h.TransformBlock(b, 0, b.Length, null, 0); }
				h.TransformFinalBlock(b, 0, 0); return BitConverter.ToString(h.Hash);
			}
		}
		/// Each piece of the image that belongs on the card
		void Each(string what, Action<long, byte[], int> f)
		{
			byte[] b = new byte[Chunk], d = new byte[Chunk]; long total = q.BodyEnd * 512;
			using (Stream s = q.Image.Stream())
				for (long at = 0; at < total; ) {
					if (stop()) throw new Cancelled();
					int want = (int)Math.Min(Chunk, total - at), got = Util.Fill(s, b, want); if (got < want) { if (at + got < q.Image.Length - 511) throw new UserError("The image ended too early. Was the file changed?"); Array.Clear(b, got, want - got); }
					long sec = at / 512, end = sec + want / 512;
					while (sec < end) {
						Range r = q.Skip.Where(x => x.To > sec).OrderBy(x => x.From).FirstOrDefault(); bool any = r.To > 0;
						if (any && r.From <= sec) { sec = Math.Min(end, r.To); continue; }
						long to = any ? Math.Min(end, r.From) : end; int n = (int)((to - sec) * 512);
						if (n == Chunk) f(sec, b, n); else { Array.Copy(b, sec * 512 - at, d, 0, n); f(sec, d, n); }
						sec = to;
					}
					at += want; say(what, (double)at / total);
				}
		}
		void Same(List<Patch> l) { foreach (Patch p in l) if (!Util.Same(p.Data, c.Get(p.At, p.Data.Length / 512), p.Data.Length)) throw new UserError("The card does not keep what is written to it. Use another card."); }
		/// The old table stays until the new system is written and checked: when the power goes, the games are still named in it
		public void Run()
		{
			say("Looking at the card", 0);
			if (c.Sectors != q.CardSectors || !Util.Same(c.Get(0, 1), q.CardFirst, 512)) throw new UserError("This is not the card that was looked at, or it was changed since. Nothing was written.");
			var marks = q.Safe.Select(Mark).ToList(); byte[] back = new byte[Chunk];
			Each("Writing", Put);
			foreach (Patch p in q.Wipe) Put(p.At, p.Data, p.Data.Length);
			c.Flush(); Same(q.Wipe);
			Each("Checking", (at, b, n) => { c.Read(at * 512, back, n); if (!Util.Same(b, back, n)) throw new UserError("The card does not hold what was written to it (at " + Util.Size(at * 512) + "). It is probably worn out or not genuine. " + (q.Keep ? "The games partition was not touched: copy its files to the PC and use another card." : "Use another card.")); });
			say("Finishing", 1);
			foreach (Patch p in q.Tables) Put(p.At, p.Data, p.Data.Length);
			c.Flush();
			Same(q.Tables);
			if (!q.Safe.Select(Mark).SequenceEqual(marks)) throw new UserError("What was to be kept has changed, though nothing was written there. The card is probably failing: copy its files to the PC now.");
		}
		/// The card's first MiB and last 33 sectors, to put the old table back by hand
		public static void Backup(Card c, string dir)
		{
			Directory.CreateDirectory(dir); string f = Path.Combine(dir, DateTime.Now.ToString("yyyy-MM-dd-HHmmss") + "-table");
			File.WriteAllBytes(f + "-first1MB.bin", c.Get(0, 2048)); File.WriteAllBytes(f + "-last33.bin", c.Get(c.Sectors - 33, 33));
		}
	}
}
