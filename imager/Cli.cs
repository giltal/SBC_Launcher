// SBC Imager without a window, on files that stand for cards: for tests/imager.py. "disk:<number>/<bytes>" is a real card, only one the window would offer, and only as administrator. "list" shows which real cards the window would offer.
using System;
using System.Linq;

namespace SbcImager
{
	static class Cli
	{
		static int Main(string[] a)
		{
			try {
				if (a.Length == 1 && a[0] == "list") { foreach (Choice c in Choice.All()) Console.WriteLine("disk {0}: {1}, {2} {3}", c.Disk, c.Name, Util.Size(c.Size), string.Join(" ", c.Letters)); return 0; }
				if (a.Length < 4 || a[0] != "plan" && a[0] != "write" || a[1] != "keep" && a[1] != "settings" && a[1] != "erase" && a[1] != "games") { Console.Error.WriteLine("usage: list | plan|write keep|settings|erase|games <image> <file that is a card, or disk:number/bytes> [stop at percent]"); return 2; }
				Image im = Image.Open(a[2], null, null); bool write = a[0] == "write"; double stop = a.Length > 4 ? double.Parse(a[4]) / 100 : 2; double now = 0; string step = "";
				Choice real = null;
				if (a[3].StartsWith("disk:")) { real = Choice.All().FirstOrDefault(c => a[3] == "disk:" + c.Disk + "/" + c.Size); if (real == null) throw new UserError("There is no such card."); }
				if (real != null && write) using (Card c = real.Open(false)) Writer.Backup(c, System.IO.Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "SBC Imager", "tables"));
				using (Card c = real != null ? real.Open(write) : new FileCard(a[3], write)) {
					Plan q = Plan.Make(im, c, a[1] == "keep" || a[1] == "settings", a[1] == "settings", a[1] == "games");
					foreach (Old o in q.Card) Console.WriteLine("old {0} {1} {2} {3} \"{4}\" {5}", o.Part.Number, o.Part.Start, o.Part.Size, o.Part.Fs == "" ? "-" : o.Part.Fs, o.Part.Title, o.Fate);
					foreach (Part p in q.After.OrderBy(p => p.Number)) Console.WriteLine("new {0} {1} {2}", p.Number, p.Start, p.Size);
					foreach (string s in q.Notes) Console.WriteLine("note " + s);
					Console.WriteLine("settings " + (q.CanKeepSettings ? "can be kept" : "cannot be kept"));
					if (write) { new Writer(q, c, (s, f) => { if (s != step) Console.WriteLine("step " + (step = s)); now = f; }, () => step == "Writing" && now >= stop).Run(); Console.WriteLine("done"); }
				}
				return 0;
			}
			catch (UserError e) { Console.WriteLine("refused: " + e.Message); return 3; }
			catch (Cancelled) { Console.WriteLine("stopped"); return 4; }
		}
	}
}
