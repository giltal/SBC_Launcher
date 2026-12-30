// SBC Imager: the cards that Windows sees, and writing to one of them. Only removable ones, never a disk Windows runs from.
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using Microsoft.Win32.SafeHandles;

namespace SbcImager
{
	static class Win
	{
		[DllImport("kernel32", SetLastError = true, CharSet = CharSet.Unicode)] public static extern SafeFileHandle CreateFile(string n, uint access, uint share, IntPtr sec, uint how, uint flags, IntPtr t);
		[DllImport("kernel32", SetLastError = true)] public static extern bool DeviceIoControl(SafeFileHandle h, uint code, byte[] i, int ni, byte[] o, int no, out int got, IntPtr ov);
		[DllImport("kernel32", SetLastError = true)] public static extern bool ReadFile(SafeFileHandle h, byte[] b, int n, out int got, IntPtr ov);
		[DllImport("kernel32", SetLastError = true)] public static extern bool WriteFile(SafeFileHandle h, byte[] b, int n, out int got, IntPtr ov);
		[DllImport("kernel32", SetLastError = true)] public static extern bool SetFilePointerEx(SafeFileHandle h, long at, out long now, int from);
		[DllImport("kernel32", SetLastError = true)] public static extern bool FlushFileBuffers(SafeFileHandle h);
		[DllImport("kernel32", SetLastError = true, CharSet = CharSet.Unicode)] static extern IntPtr FindFirstVolume(StringBuilder n, int c);
		[DllImport("kernel32", SetLastError = true, CharSet = CharSet.Unicode)] static extern bool FindNextVolume(IntPtr h, StringBuilder n, int c);
		[DllImport("kernel32")] static extern bool FindVolumeClose(IntPtr h);
		[DllImport("kernel32", SetLastError = true, CharSet = CharSet.Unicode)] static extern bool GetVolumePathNamesForVolumeName(string v, char[] b, int n, out int got);
		[DllImport("kernel32")] public static extern uint SetThreadExecutionState(uint f);

		public const uint Read = 0x80000000, ReadWrite = 0xC0000000;
		public static SafeFileHandle Open(string n, uint access) { return CreateFile(n, access, 3, IntPtr.Zero, 3, 0, IntPtr.Zero); }
		public static byte[] Ask(SafeFileHandle h, uint code, byte[] i, int size)
		{
			byte[] o = new byte[size]; int got; return DeviceIoControl(h, code, i, i == null ? 0 : i.Length, o, size, out got, IntPtr.Zero) ? o : null;
		}
		public static bool Do(SafeFileHandle h, uint code) { int got; return DeviceIoControl(h, code, null, 0, null, 0, out got, IntPtr.Zero); }

		public class Volume { public string Name, Letter; public List<int> Disks = new List<int>(); }
		public static List<Volume> Volumes()
		{
			var l = new List<Volume>(); StringBuilder s = new StringBuilder(260); IntPtr f = FindFirstVolume(s, 260); if (f == new IntPtr(-1)) return l;
			do {
				Volume v = new Volume { Name = s.ToString().TrimEnd('\\'), Letter = "" };
				using (SafeFileHandle h = Open(v.Name, 0)) {
					if (h.IsInvalid) continue; byte[] e = Ask(h, 0x560000, null, 8 + 24 * 32); if (e == null) continue;      // on which disks
					for (int i = 0; i < BitConverter.ToInt32(e, 0) && i < 32; i++) v.Disks.Add(BitConverter.ToInt32(e, 8 + 24 * i));
				}
				char[] p = new char[1024]; int n; if (GetVolumePathNamesForVolumeName(v.Name + "\\", p, p.Length, out n)) v.Letter = new string(p).Split('\0')[0].TrimEnd('\\');
				l.Add(v);
			} while (FindNextVolume(f, s, 260));
			FindVolumeClose(f); return l;
		}
	}

	/// A card the user can choose
	class Choice
	{
		public int Disk = -1; public string File = null, Name; public long Size; public List<string> Letters = new List<string>();
		public string Id { get { return File ?? Disk + "/" + Size + "/" + Name; } }
		public Card Open(bool write) { return File != null ? new FileCard(File, write) : (Card)new DiskCard(this, write); }

		public static List<Choice> All()
		{
			var l = new List<Choice>(); var vols = Win.Volumes(); var windows = new HashSet<int>();
			string sys = Path.GetPathRoot(Environment.SystemDirectory).TrimEnd('\\'); foreach (var v in vols) if (string.Equals(v.Letter, sys, StringComparison.OrdinalIgnoreCase)) windows.UnionWith(v.Disks);
			if (windows.Count == 0) return l;      // not knowing where Windows is, offer nothing
			for (int i = 0; i < 64; i++) using (var h = Win.Open(@"\\.\PhysicalDrive" + i, 0)) {
				if (h.IsInvalid || windows.Contains(i)) continue;
				byte[] d = Win.Ask(h, 0x2D1400, new byte[12], 1024), g = Win.Ask(h, 0x700A0, null, 256); if (d == null || g == null) continue;      // what it is; its size
				bool removable = d[10] != 0; int bus = BitConverter.ToInt32(d, 28); long size = BitConverter.ToInt64(g, 24);
				// USB: only what says its medium can be taken out, so no external hard disks. 12, 13: a reader built into the PC
				if (!(bus == 7 && removable || bus == 12 || bus == 13) || size < 64 << 20 || size > 2L << 40 || BitConverter.ToInt32(g, 20) != 512) continue;
				Choice c = new Choice { Disk = i, Size = size, Name = (Text(d, 12) + " " + Text(d, 16)).Trim() }; if (c.Name == "") c.Name = "Card";
				c.Letters = vols.Where(v => v.Disks.Contains(i) && v.Letter != "").Select(v => v.Letter).OrderBy(x => x).ToList(); l.Add(c);
			}
			return l;
		}
		static string Text(byte[] d, int at) { int o = BitConverter.ToInt32(d, at); if (o <= 0 || o >= d.Length) return ""; int e = Array.IndexOf(d, (byte)0, o); return Encoding.ASCII.GetString(d, o, (e < 0 ? d.Length : e) - o).Trim(); }
		public void Eject()
		{
			foreach (var v in Win.Volumes().Where(v => v.Disks.Contains(Disk))) using (var h = Win.Open(@"\\.\" + v.Name.Substring(4), Win.ReadWrite)) if (!h.IsInvalid) {
				if (!Lock(h) && v.Letter != "") throw new UserError(v.Letter + " is in use. Close the windows and programs that show it.");
				Win.Do(h, 0x90020);
			}
			using (var h = Win.Open(@"\\.\PhysicalDrive" + Disk, Win.ReadWrite)) if (h.IsInvalid || !Win.Do(h, 0x2D4808)) throw new UserError("Windows did not let the card go. Use \"Safely remove hardware\" in the taskbar.");
		}
		public static bool Lock(SafeFileHandle h) { for (int i = 0; i < 15; i++) { if (Win.Do(h, 0x90018)) return true; Thread.Sleep(200); } return false; }
	}

	class DiskCard : Card
	{
		readonly SafeFileHandle h; readonly List<SafeFileHandle> locks = new List<SafeFileHandle>(); readonly long size; readonly bool write;
		public DiskCard(Choice c, bool write)
		{
			this.write = write; size = c.Size / Sector * Sector;
			h = Win.Open(@"\\.\PhysicalDrive" + c.Disk, write ? Win.ReadWrite : Win.Read); if (h.IsInvalid) throw Error("The card cannot be opened");
			try {
				byte[] g = Win.Ask(h, 0x700A0, null, 256); if (g == null || BitConverter.ToInt64(g, 24) != c.Size) throw new UserError("The card was changed. Choose it again.");
				if (!write) return;
				if (!Win.Do(h, 0x70024)) { int e = Marshal.GetLastWin32Error(); if (e == 19) throw new UserError("The card is write-protected. Look for the little switch on its side or on the adapter."); }
				// Nobody else may use the card meanwhile. Windows also refuses writes into a partition that is mounted.
				foreach (var v in Win.Volumes().Where(v => v.Disks.Contains(c.Disk))) {
					var l = Win.Open(@"\\.\" + v.Name.Substring(4), Win.ReadWrite);
					if (l.IsInvalid) { if (v.Letter != "") throw Error(v.Letter + " cannot be opened"); continue; }
					locks.Add(l); if (!Choice.Lock(l) && v.Letter != "") throw new UserError(v.Letter + " is in use. Close the windows and programs that show it, then try again. Nothing was written.");
					Win.Do(l, 0x90020);
				}
			} catch { Dispose(); throw; }
		}
		static Exception Error(string s)
		{
			int e = Marshal.GetLastWin32Error(); if (e == 5) return new UserError(s + ": Windows does not allow it. Start the imager as administrator.");
			if (e == 21 || e == 1112 || e == 1167 || e == 433 || e == 2) return new UserError("The card is gone. Was it taken out?");
			return new IOException(s + ": " + new Win32Exception(e).Message);
		}
		void Seek(long at) { long n; if (!Win.SetFilePointerEx(h, at, out n, 0)) throw Error("The card cannot be read"); }
		public override long Length { get { return size; } }
		public override void Read(long at, byte[] b, int n) { int got; Seek(at); if (!Win.ReadFile(h, b, n, out got, IntPtr.Zero)) throw Error("The card cannot be read"); if (got != n) throw new IOException("The card cannot be read to its end."); }
		public override void Write(long at, byte[] b, int n) { int got; Seek(at); if (!Win.WriteFile(h, b, n, out got, IntPtr.Zero)) throw Error("The card cannot be written to"); if (got != n) throw new IOException("The card cannot be written to its end."); }
		public override void Flush() { if (!Win.FlushFileBuffers(h)) { int e = Marshal.GetLastWin32Error(); if (e != 1 && e != 50) throw Error("The card cannot be written to"); } }      // 1, 50: a reader without a cache
		public override void Dispose()
		{
			if (write && !h.IsInvalid && !h.IsClosed) Win.Do(h, 0x70140);      // read the partition table again
			foreach (var l in locks) l.Dispose(); locks.Clear(); h.Dispose();
		}
	}
}
