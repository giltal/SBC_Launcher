// The window of the SBC Imager on a card that is a file: chooses, asks, writes, and keeps a picture of each step. Started by tests/imager.py.
//   imager-ui-test.exe <image> <card file> <folder for pictures>
using System;
using System.IO;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media.Imaging;
using System.Windows.Threading;

namespace SbcImager
{
	static class UiTest
	{
		static string dir; static Ui u; static int bad;
		static async Task Shot(string n)
		{
			await u.W.Dispatcher.InvokeAsync(() => { }, DispatcherPriority.ApplicationIdle); FrameworkElement e = (FrameworkElement)u.W.Content; Grid g = (Grid)e; var was = g.Background; g.Background = u.W.Background; e.UpdateLayout();
			var r = new RenderTargetBitmap((int)e.ActualWidth, (int)e.ActualHeight, 96, 96, System.Windows.Media.PixelFormats.Pbgra32); r.Render(e); g.Background = was;
			var p = new PngBitmapEncoder(); p.Frames.Add(BitmapFrame.Create(r)); using (var f = File.Create(Path.Combine(dir, n + ".png"))) p.Save(f);
		}
		static void Check(string n, bool ok) { Console.WriteLine((ok ? "PASS " : "FAIL ") + "window: " + n); if (!ok) { bad++; Console.WriteLine("  | " + Say()); } }
		static T Get<T>(string n) where T : class { return (T)u.W.FindName(n); }
		static string Say() { return Get<TextBlock>("Message").Text; }
		static void Click(string n) { Get<Button>(n).RaiseEvent(new RoutedEventArgs(Button.ClickEvent)); }

		static async Task Run(string image, string card)
		{
			Check("nothing can be written without an image", !Get<Button>("Go").IsEnabled);
			ComboBox c = Get<ComboBox>("Cards"); foreach (ComboBoxItem i in c.Items) if (((Choice)i.Tag).File == card) c.SelectedItem = i;      // never a real card
			await u.Load(image); Choice t = (Choice)((ComboBoxItem)c.SelectedItem).Tag; if (t.File != card) throw new Exception("not the test's card");
			Check("an image and a card: ready to write", Get<Button>("Go").IsEnabled && Get<CheckBox>("Settings").IsEnabled); await Shot("1-ready");
			Get<RadioButton>("Erase").IsChecked = true; for (int i = 0; i < 50 && !Get<Button>("Go").IsEnabled; i++) await Task.Delay(50);
			Click("Go"); Check("erasing a card with games needs one more yes", Get<Grid>("Ask").IsVisible && !Get<Button>("Yes").IsEnabled); await Shot("2-erase"); Click("No");
			Get<RadioButton>("Keep").IsChecked = true; for (int i = 0; i < 50 && !Get<Button>("Go").IsEnabled; i++) await Task.Delay(50);
			Click("Go"); Check("it asks before it writes", Get<Grid>("Ask").IsVisible && Get<Button>("Yes").IsEnabled); await Shot("3-ask");
			Task w = u.Write(); await Task.Delay(700); await Shot("4-writing"); await w; await Shot("5-done");
			Check("written and checked", Say().StartsWith("Done"));
		}
		[STAThread]
		static int Main(string[] a)
		{
			dir = a[2]; Directory.CreateDirectory(dir); u = new Ui(); u.Extra.Add(new Choice { File = a[1], Name = "Test card", Size = new FileInfo(a[1]).Length });
			u.W.ShowActivated = false; u.W.WindowStartupLocation = WindowStartupLocation.Manual; u.W.Left = -3000;      // not in the user's way
			Application p = new Application(); u.W.Loaded += async (o, e) => { try { for (int i = 0; i < 100 && Get<ComboBox>("Cards").Items.Count == 0; i++) await Task.Delay(50); await Run(a[0], a[1]); } catch (Exception x) { Console.WriteLine("FAIL window: " + x); bad++; } p.Shutdown(); };
			p.Run(u.W); return bad == 0 ? 0 : 1;
		}
	}
}
