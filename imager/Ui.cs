// SBC Imager: the window. What it shows and does is decided in Core.cs.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Markup;
using System.Windows.Media;
using System.Windows.Threading;

[assembly: AssemblyTitle("SBC Imager")]
[assembly: AssemblyProduct("SBC Launcher")]
[assembly: AssemblyVersion("1.0.0.0")]

namespace SbcImager
{
	class Ui
	{
		public readonly Window W; public readonly List<Choice> Extra = new List<Choice>();      // Extra: files in place of cards, for the tests
		readonly Button pick, go, eject, yes, no; readonly ComboBox cards; readonly RadioButton keep, erase; readonly CheckBox settings, sure; readonly Grid now, then, ask; readonly TextBlock name, message, askTitle, askText; readonly ProgressBar bar; readonly StackPanel choices;
		Image image; Plan plan; Choice chosen; bool busy, filling, looking; volatile bool stop; int turn; readonly DispatcherTimer timer;
		static readonly string Home = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "SBC Imager");
		static readonly Brush Red = Paint("#B3261E"), Green = Paint("#1F7A4D"), Blue = Paint("#1F5FBF"), Grey = Paint("#8A96A3"), Text = Paint("#1D2733");
		static Brush Paint(string s) { return (Brush)new BrushConverter().ConvertFromString(s); }
		T Get<T>(string n) where T : class { return (T)W.FindName(n); }

		public Ui()
		{
			using (Stream s = Assembly.GetExecutingAssembly().GetManifestResourceStream("Window.xaml")) W = (Window)XamlReader.Load(s);
			pick = Get<Button>("Pick"); go = Get<Button>("Go"); eject = Get<Button>("Eject"); yes = Get<Button>("Yes"); no = Get<Button>("No"); cards = Get<ComboBox>("Cards"); keep = Get<RadioButton>("Keep"); erase = Get<RadioButton>("Erase"); settings = Get<CheckBox>("Settings"); sure = Get<CheckBox>("Sure");
			now = Get<Grid>("Now"); then = Get<Grid>("Then"); ask = Get<Grid>("Ask"); name = Get<TextBlock>("ImageName"); message = Get<TextBlock>("Message"); askTitle = Get<TextBlock>("AskTitle"); askText = Get<TextBlock>("AskText"); bar = Get<ProgressBar>("Bar"); choices = Get<StackPanel>("Choices");
			pick.Click += (o, e) => Browse(); go.Click += (o, e) => { if (busy) { stop = true; go.IsEnabled = false; } else Question(); };
			no.Click += (o, e) => ask.Visibility = Visibility.Collapsed; yes.Click += async (o, e) => { ask.Visibility = Visibility.Collapsed; await Write(); };
			sure.Click += (o, e) => yes.IsEnabled = sure.IsChecked == true;
			keep.Checked += async (o, e) => await Replan(); erase.Checked += async (o, e) => await Replan(); settings.Click += async (o, e) => await Replan();
			cards.SelectionChanged += async (o, e) => { if (filling) return; ComboBoxItem i = cards.SelectedItem as ComboBoxItem; chosen = i == null ? null : i.Tag as Choice; eject.Visibility = Visibility.Collapsed; await Replan(); };
			eject.Click += async (o, e) => { Choice c = chosen; if (c == null || c.File != null) return; busy = true; try { await Task.Run(() => c.Eject()); eject.Visibility = Visibility.Collapsed; Say("The card can be taken out.", Green); } catch (Exception x) { Say(Words(x), Red); } busy = false; };
			W.Closing += (o, e) => { if (busy) { e.Cancel = true; Say("The card is being written. Cancel first, or wait until it is done.", Red); } };
			timer = new DispatcherTimer { Interval = TimeSpan.FromSeconds(2) }; timer.Tick += async (o, e) => await Scan();
			W.Loaded += async (o, e) => { await Scan(); timer.Start(); };
			Show();
		}
		static string Words(Exception e) { return e is UserError ? e.Message : e is UnauthorizedAccessException ? "Windows does not allow it: " + e.Message : e.Message; }
		void Say(string s, Brush b) { message.Text = s; message.Foreground = b; }

		public async Task Scan()      // cards come and go
		{
			if (busy || looking || cards.IsDropDownOpen || ask.Visibility == Visibility.Visible) return;
			looking = true; List<Choice> l; try { l = await Task.Run(() => Choice.All()); } catch (Exception) { l = new List<Choice>(); } looking = false; if (busy || ask.Visibility == Visibility.Visible) return;
			l.AddRange(Extra); string was = chosen == null ? "" : chosen.Id, all = string.Join("|", l.Select(c => c.Id + string.Join("", c.Letters))); if (all == (string)cards.Tag) return;
			filling = true; cards.Tag = all; cards.Items.Clear();
			foreach (Choice c in l) cards.Items.Add(new ComboBoxItem { Tag = c, Content = c.Name + "   " + Util.Size(c.Size) + (c.Letters.Count > 0 ? "   (" + string.Join(" ", c.Letters) + ")" : "") });
			int i = l.FindIndex(c => c.Id == was); if (i < 0 && l.Count == 1) i = 0; cards.SelectedIndex = i; filling = false; chosen = i < 0 ? null : l[i];
			if (chosen == null || chosen.Id != was) { eject.Visibility = Visibility.Collapsed; await Replan(); }
		}
		void Browse()
		{
			string last = Path.Combine(Home, "folder.txt"), dir = null; try { dir = File.ReadAllText(last); } catch (IOException) { }
			var d = new Microsoft.Win32.OpenFileDialog { Filter = "Card images|*.img;*.gz;*.zip|All files|*.*", Title = "Choose an image" }; if (dir != null && Directory.Exists(dir)) d.InitialDirectory = dir;
			if (d.ShowDialog(W) != true) return;
			try { Directory.CreateDirectory(Home); File.WriteAllText(last, Path.GetDirectoryName(d.FileName)); } catch (IOException) { }
			var t = Load(d.FileName);
		}
		public async Task Load(string path)
		{
			image = null; plan = null; Busy(true, "Stop"); name.Text = Path.GetFileName(path); Say("Reading the image...", Text);
			try { Image m = await Task.Run(() => Image.Open(path, null, () => stop)); image = m; name.Text = Path.GetFileName(path) + "   " + Util.Size(m.Length); Busy(false, null); await Replan(); }
			catch (Exception e) { Busy(false, null); name.Text = "No image chosen"; Show(); Say(e is Cancelled ? "" : Words(e), Red); }
		}
		void Busy(bool on, string cancel)
		{
			busy = on; stop = false; choices.IsEnabled = !on; bar.Visibility = on ? Visibility.Visible : Visibility.Hidden; bar.IsIndeterminate = on; go.Content = on ? cancel : "Write..."; go.IsEnabled = on;
			Win.SetThreadExecutionState(on ? 0x80000001u : 0x80000000u);      // no sleep while a card is written
		}
		public async Task Replan()
		{
			if (cards == null || busy) return;
			int me = ++turn; plan = null; Choice c = chosen; Image m = image; bool k = keep.IsChecked == true, s = k && settings.IsChecked == true; Plan p = null; List<Old> old = null; Exception bad = null; go.IsEnabled = false;
			if (c != null) await Task.Run(() => {
				try { using (Card d = c.Open(false)) {
					try { Table t; old = Plan.Look(d, out t).Select(x => new Old { Part = x, Fate = Fate.Keep }).ToList(); } catch (UserError) { }
					if (m != null) try { p = Plan.Make(m, d, k, s); } catch (UserError) { if (!s) throw; p = Plan.Make(m, d, k, false); }      // the settings lie elsewhere on this card
				} } catch (Exception e) { bad = e; }
			});
			if (me != turn || busy) return;
			plan = p; settings.IsEnabled = k && p != null && p.CanKeepSettings; if (p != null && k && !p.CanKeepSettings) settings.IsChecked = false;
			Show(old); go.IsEnabled = p != null;
			if (bad != null) Say(Words(bad), Red);
			else if (p != null) Say(string.Join("\n", p.Notes), Text);
			else Say(c == null ? "Put the memory card into the PC." : m == null ? "Choose an image." : "", Text);
		}

		// -- the two pictures of the card --
		void Show(List<Old> old = null)
		{
			long size = chosen == null ? 0 : chosen.Size / 512; var a = plan != null ? plan.Card : old;
			Draw(now, size, a == null ? null : a.Select(o => Block(o.Part, plan == null ? Grey : o.Fate == Fate.Keep || o.Fate == Fate.KeepSettings ? Green : o.Fate == Fate.Remove && plan.Keep ? Grey : Red, plan == null ? "" : o.Fate == Fate.Keep || o.Fate == Fate.KeepSettings ? "stays" : o.Fate == Fate.Remove ? "removed" : plan.Keep ? "replaced" : "erased")));
			Draw(then, size, plan == null ? null : plan.After.OrderBy(p => p.Start).Select(p => { bool k = plan.Safe.Any(r => r.From == p.Start); return Block(p, k ? Green : Blue, k ? "kept" : "new"); }));
		}
		static Tuple<Part, Brush, string> Block(Part p, Brush b, string s) { return Tuple.Create(p, b, s); }
		static void Draw(Grid g, long size, IEnumerable<Tuple<Part, Brush, string>> l)
		{
			g.Children.Clear(); g.ColumnDefinitions.Clear();
			if (l == null || size == 0) { g.Children.Add(new Border { BorderBrush = Paint("#D5DCE4"), BorderThickness = new Thickness(1), CornerRadius = new CornerRadius(5) }); return; }
			long at = 0;
			foreach (var x in l.Concat(new[] { Block(new Part { Start = size }, null, "") })) {
				if (x.Item1.Start - at > 65535) Cell(g, x.Item1.Start - at, null, at == 0 ? "Start area" : "Free", Util.Size((x.Item1.Start - at) * 512), "");      // small gaps are only alignment
				if (x.Item2 != null) Cell(g, x.Item1.Size, x.Item2, x.Item1.Title, Util.Size(x.Item1.Size * 512) + (x.Item1.Fs == "" ? "" : " " + x.Item1.Fs), x.Item3);
				at = Math.Max(at, x.Item1.End);
			}
		}
		static void Cell(Grid g, long size, Brush b, string title, string what, string fate)
		{
			g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(Math.Pow(size, 0.25), GridUnitType.Star), MinWidth = 84 });
			StackPanel p = new StackPanel { VerticalAlignment = VerticalAlignment.Center }; Brush t = b == null ? Paint("#5A6878") : Brushes.White;
			foreach (string s in new[] { title, what, fate }) if (s != "") p.Children.Add(new TextBlock { Text = s, Foreground = t, FontSize = 12, FontWeight = s == title ? FontWeights.SemiBold : FontWeights.Normal, TextTrimming = TextTrimming.CharacterEllipsis });
			Border f = new Border { Child = p, Background = b ?? Paint("#E9EDF2"), CornerRadius = new CornerRadius(5), Padding = new Thickness(8, 2, 4, 2), Margin = new Thickness(0, 0, 3, 0), ToolTip = title + ", " + what + (fate == "" ? "" : ": " + fate) };
			Grid.SetColumn(f, g.ColumnDefinitions.Count - 1); g.Children.Add(f);
		}

		// -- writing --
		public void Question()
		{
			if (plan == null) return;
			string card = chosen.Name + ", " + Util.Size(chosen.Size); Func<Fate, string> named = f => string.Join(", ", plan.Card.Where(o => o.Fate == f).Select(o => o.Part.Title + " (" + Util.Size(o.Part.Size * 512) + ")"));
			var files = plan.Keep ? new List<string>() : plan.Card.Where(o => o.Part.Fs == "exFAT" || o.Part.Fs == "NTFS").Select(o => o.Part.Title + " (" + Util.Size(o.Part.Size * 512) + ")").ToList();
			askTitle.Text = plan.Keep ? "Replace the system on this card?" : "Erase this card?";
			string kept = string.Join(", ", new[] { named(Fate.Keep), named(Fate.KeepSettings) }.Where(s => s != ""));
			askText.Text = "Card: " + card + "\nImage: " + Path.GetFileName(image.Path) + (plan.Keep ? "\n\nStays as it is: " + kept + "\nReplaced: " + named(Fate.Replace) + "\n\nA copy of games you cannot get again is still wise: cards do fail." : files.Count > 0 ? "\n\nEverything is lost, also the files in " + string.Join(", ", files) + "." : "\n\nEverything on the card is lost.");
			sure.Content = "Yes, erase all files on this card"; sure.IsChecked = false; sure.Visibility = files.Count > 0 ? Visibility.Visible : Visibility.Collapsed;
			yes.IsEnabled = files.Count == 0; yes.Content = plan.Keep ? "Write" : "Erase and write"; yes.Background = yes.BorderBrush = plan.Keep ? Blue : Red; ask.Visibility = Visibility.Visible; no.Focus();
		}
		public async Task Write()
		{
			Plan p = plan; Choice c = chosen; if (p == null) return;
			ask.Visibility = Visibility.Collapsed; eject.Visibility = Visibility.Collapsed; Busy(true, "Cancel"); Say("Preparing the card...", Text); DateTime began = DateTime.Now, told = DateTime.MinValue; string step = ""; Exception bad = null;
			Action<string, double> say = (s, f) => {
				if (s == step && (DateTime.Now - told).TotalMilliseconds < 200) return; if (s != step) { step = s; began = DateTime.Now; } told = DateTime.Now; double sec = (DateTime.Now - began).TotalSeconds; double left = sec * (1 - f) / Math.Max(f, 0.001);
				string t = s + (f > 0 && f < 1 ? "  " + (int)(f * 100) + " %" + (sec > 3 ? ", about " + (left > 90 ? Math.Ceiling(left / 60) + " minutes" : Math.Ceiling(left) + " seconds") + " left in this step" : "") : "") + "\n" + (s == "Finishing" ? "Do not take the card out." : "Step " + (s == "Checking" ? "2" : "1") + " of 2. Do not take the card out.");
				W.Dispatcher.BeginInvoke((Action)(() => { bar.IsIndeterminate = f <= 0; bar.Value = f; Say(t, Text); }));
			};
			await Task.Run(() => {
				try { using (Card d = c.Open(true)) { if (c.File == null) Writer.Backup(d, Path.Combine(Home, "tables")); new Writer(p, d, say, () => stop).Run(); } } catch (Exception e) { bad = e; }
			});
			await W.Dispatcher.InvokeAsync(() => { }, DispatcherPriority.Background);      // the last words of the steps first
			Busy(false, null); await Replan();
			string safe = p.Keep ? " The games were not touched. Write again before you use the card." : " Write again before you use the card.";
			if (bad is Cancelled) Say("Cancelled: the system on the card is not complete." + safe, Red);
			else if (bad is UserError) Say(Words(bad), Red);
			else if (bad != null) Say(Words(bad) + (p.Keep && !(bad is InvalidOperationException) ? safe : ""), Red);
			else { Say("Done: written and checked." + (p.Keep ? " The games are still there." : " The board makes the games partition on its first start."), Green); if (c.File == null) eject.Visibility = Visibility.Visible; }
		}

		[STAThread]
		static void Main() { Application a = new Application(); a.DispatcherUnhandledException += (o, e) => { MessageBox.Show(e.Exception.Message, "SBC Imager"); e.Handled = true; }; a.Run(new Ui().W); }
	}
}
