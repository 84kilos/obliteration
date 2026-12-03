using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Windows.Forms;
using System.Threading.Tasks;
using System.Threading;
using System.Text.RegularExpressions;

namespace ObliterationSetup
{
    internal static class Program
    {
        const string GameFile = "NINJA GAIDEN SIGMA.exe";
        const string GameHash = "5c1c79020b6d25b29776d402af0d603de26c509379853e861e644a2da7d41feb";
        const string Marker = "Obliteration package 1";
        const string Receipt = "Runtime/installed.tsv";
        const string Index = "package.tsv";
        const string ModRoot = "Runtime";
        const string Plugin = "Runtime/Obliteration.dll";
        const string Configuration = "Runtime/Obliteration.ini";
        const string Bridge = "Runtime/ObliterationSteam.exe";
        const string SteamRecord = "Runtime/steam-options.dat";
        const string LegacyPlugin = "Runtime/SigmaCombatTempo.asi";
        const string LegacyConfiguration = "Runtime/SigmaCombatTempo.ini";

        static readonly StringComparer Names = StringComparer.OrdinalIgnoreCase;
        static readonly Regex Hex = new Regex("^[0-9a-f]{64}$", RegexOptions.CultureInvariant);
        static readonly Regex Asset = new Regex(
            @"^Runtime/ObliterationCombatData/[A-Za-z0-9][A-Za-z0-9._-]*\.(sga|sgc|cap|shell|sgp|sgb|soa|sol|sgd|sge|sgf|sgx|tex|bin)$",
            RegexOptions.CultureInvariant);

        static readonly Regex LegacyAsset = new Regex(
            Asset.ToString().Replace("ObliterationCombatData", "SigmaCombatData"), RegexOptions.CultureInvariant);

        sealed class Package
        {
            public string Version;
            public readonly Dictionary<string,string> Files = new Dictionary<string,string>(Names);
        }

        static bool Allowed(string name)
        {
            return name == Bridge || name == Plugin || name == Configuration ||
                name == "Runtime/ObliterationCombatData/LICENSE.MinHook.txt" ||
                name == "Runtime/ObliterationCombatData/README.txt" ||
                Asset.IsMatch(name) || LegacyAsset.IsMatch(name) ||
                name == LegacyPlugin || name == LegacyConfiguration || name == "Runtime/LICENSE.MinHook.txt";
        }

        static Package ReadPackage(string file, bool allowLegacy = false)
        {
            var lines = File.ReadAllLines(file, Encoding.UTF8);
            if (lines.Length < 5 || lines[0] != Marker ||
                !Regex.IsMatch(lines[1], "^[A-Za-z0-9][A-Za-z0-9.-]{0,63}$"))
                throw new IOException("This package does not have a recognized Obliteration inventory.");

            var result = new Package { Version = lines[1] };
            foreach (string line in lines.Skip(2))
            {
                var fields = line.Split('\t');
                if (fields.Length != 2 || !Hex.IsMatch(fields[0]) || !Allowed(fields[1]) ||
                    result.Files.ContainsKey(fields[1]))
                    throw new IOException("The Obliteration inventory contains an invalid or duplicate file.");
                result.Files.Add(fields[1], fields[0]);
            }
            bool legacy = allowLegacy && result.Files.ContainsKey(LegacyPlugin);
            foreach (string required in new[] { Bridge, legacy ? LegacyPlugin : Plugin,
                                                  legacy ? LegacyConfiguration : Configuration })
                if (!result.Files.ContainsKey(required))
                    throw new IOException("The inventory is missing " + required + ".");
            return result;
        }

        static bool Exists(string path)
        {
            try { File.GetAttributes(path); return true; }
            catch (FileNotFoundException) { return false; }
            catch (DirectoryNotFoundException) { return false; }
        }

        static string PlainPath(string root, string relative)
        {
            if (!Allowed(relative) && relative != Receipt && relative != Index && relative != SteamRecord)
                throw new IOException("Unexpected package path.");
            var current = root;
            foreach (var part in relative.Split('/'))
            {
                current = Path.Combine(current, part);
                if (Exists(current) && (File.GetAttributes(current) & FileAttributes.ReparsePoint) != 0)
                    throw new IOException("A link redirects " + relative + ". Setup left it in place.");
            }
            return current;
        }

        static string Hash(string path)
        {
            using (var algorithm = SHA256.Create())
            using (var input = File.OpenRead(path))
                return BitConverter.ToString(algorithm.ComputeHash(input)).Replace("-", "").ToLowerInvariant();
        }

        static string VerifyGame(string folder, bool mustMatch)
        {
            string root = new DirectoryInfo(folder).FullName;
            if (!Directory.Exists(root) || (File.GetAttributes(root) & FileAttributes.ReparsePoint) != 0)
                throw new IOException("Choose the actual Ninja Gaiden Sigma game folder.");
            var game = Path.Combine(root, GameFile);
            if (!File.Exists(game) || (File.GetAttributes(game) & FileAttributes.ReparsePoint) != 0)
                throw new IOException("Choose the folder containing " + GameFile + ".");
            if (mustMatch && Hash(game) != GameHash)
                throw new IOException("This Steam version of Ninja Gaiden Sigma needs a compatible mod build.");
            return root;
        }

        static void RequireGameClosed()
        {
            foreach (var name in new[] { Path.GetFileNameWithoutExtension(GameFile), "SigmaCombatLauncher", "SigmaCombatSteam", "ObliterationSteam" })
            {
                var runs = Process.GetProcessesByName(name);
                try
                {
                    if (runs.Length != 0)
                        throw new IOException("Close Ninja Gaiden Sigma and its launcher before making changes.");
                }
                finally
                {
                    foreach (var process in runs) process.Dispose();
                }
            }
        }

        static void CheckConflicts(string release)
        {
            if (Exists(Path.Combine(release, ModRoot)))
                throw new IOException("Obliteration already has a Runtime folder here. Run OTUninstaller first, then back up and move any files it keeps.");
            var root = Directory.GetParent(release).FullName;
            foreach (var name in new[] { "SigmaCombat", "SigmaCombatLauncher.exe", "d3d11.dll", "d3d11.ini", "global.ini", "scripts", "plugins", "update", "SigmaCombatTempo.install.json",
                    "dxgi.dll", "dbghelp.dll", "dinput8.dll", "winmm.dll", "version.dll", "SigmaCombatTempo.asi" })
                if (Exists(Path.Combine(root, name)))
                    throw new IOException("Setup left the existing " + name + " in place. Choose a clean Sigma installation.");
        }

        static void VerifyPackage(string source, Package package)
        {
            foreach (var owned in package.Files)
            {
                var path = PlainPath(source, owned.Key);
                if (!File.Exists(path) || Hash(path) != owned.Value)
                    throw new IOException("This download is missing or has a changed copy of " + owned.Key + ".");
            }
        }

        static string NewStage(string root)
        {
            string stage = Path.Combine(root, ".Obl-" + Guid.NewGuid().ToString("N").Substring(0, 12));
            Directory.CreateDirectory(stage);
            return stage;
        }

        static void RemoveEmptyDirectory(string name)
        {
            if (Directory.Exists(name) &&
                (File.GetAttributes(name) & FileAttributes.ReparsePoint) == 0 &&
                !Directory.EnumerateFileSystemEntries(name).Any())
                Directory.Delete(name);
        }

        static void ClearStage(string stage, IEnumerable<string> names)
        {
            foreach (string name in names)
            {
                string path = PlainPath(stage, name);
                if (File.Exists(path)) File.Delete(path);
            }
            RemoveEmptyDirectory(Path.Combine(stage, "Runtime", "ObliterationCombatData"));
            RemoveEmptyDirectory(Path.Combine(stage, "Runtime", "SigmaCombatData"));
            RemoveEmptyDirectory(Path.Combine(stage, ModRoot));
            RemoveEmptyDirectory(stage);
        }

        internal static string VerifyReleaseFolder(string folder, bool mustMatch)
        {
            var release = new DirectoryInfo(folder);
            if (!Names.Equals(release.Name, "Obliteration") || release.Parent == null ||
                !release.Exists || (release.Attributes & FileAttributes.ReparsePoint) != 0)
                throw new IOException("Extract the Obliteration folder into the Ninja Gaiden Sigma installation. Then run this program from that folder.");
            return VerifyGame(release.Parent.FullName, mustMatch);
        }

        internal static string VerifyInstallTarget(string release)
        {
            var game = VerifyReleaseFolder(release, true);
            var steamApps = Directory.GetParent(game);
            if (steamApps != null) steamApps = steamApps.Parent;
            var app = steamApps == null ? "" : Path.Combine(steamApps.FullName, "appmanifest_1580780.acf");
            if (!File.Exists(app) || !Names.Equals(ManifestInstallDir(app), Path.GetFileName(game)))
                throw new IOException("Extract Obliteration into the Ninja Gaiden Sigma folder registered in your Steam library.");
            return game;
        }

        static string Install(string release, uint steamUser)
        {
            VerifyInstallTarget(release);
            RequireGameClosed();
            CheckConflicts(release);
            var bridge = PlainPath(release, Bridge);
            var command = SteamOptions.Plan(steamUser, bridge);
            return InstallPayload(release, Path.Combine(release, "SetupFiles"), command,
                                  () => SteamOptions.Apply(command));
        }

        internal static string InstallPayload(string root, string source, SteamOptions.Record command, Action activate)
        {
            RequireGameClosed();
            CheckConflicts(root);
            if (!Directory.Exists(source) || (File.GetAttributes(source) & FileAttributes.ReparsePoint) != 0)
                throw new IOException("SetupFiles is missing or redirected. Extract Obliteration again.");
            var index = PlainPath(source, Index);
            var indexHash = Hash(index);
            var package = ReadPackage(index);
            VerifyPackage(source, package);

            var stage = NewStage(root);
            bool movedFolder = false;
            bool safeToClear = true;
            try
            {
                foreach (var owned in package.Files)
                {
                    var temporary = PlainPath(stage, owned.Key);
                    Directory.CreateDirectory(Path.GetDirectoryName(temporary));
                    File.Copy(PlainPath(source, owned.Key), temporary, false);
                    if (Hash(temporary) != owned.Value)
                        throw new IOException("Could not verify the staged copy of " + owned.Key + ".");
                }
                var stagedReceipt = PlainPath(stage, Receipt);
                File.Copy(index, stagedReceipt, false);
                if (Hash(stagedReceipt) != indexHash)
                    throw new IOException("The package inventory changed during installation.");
                command.Write(PlainPath(stage, SteamRecord));
                RequireGameClosed();
                CheckConflicts(root);
                Directory.Move(Path.Combine(stage, ModRoot), Path.Combine(root, ModRoot));
                movedFolder = true;
                activate();
            }
            catch
            {
                safeToClear = false;
                if (movedFolder) Directory.Move(Path.Combine(root, ModRoot), Path.Combine(stage, ModRoot));
                safeToClear = true;
                throw;
            }
            finally
            {
                if (safeToClear) ClearStage(stage, package.Files.Keys.Concat(new[] { Receipt, SteamRecord }));
            }
            return "Installed Obliteration " + package.Version + ". Open Steam and press Play on Ninja Gaiden Sigma.";
        }

        static string Uninstall(string folder, uint steamUser)
        {
            VerifyReleaseFolder(folder, false);
            var root = folder;
            RequireGameClosed();
            var bridge = PlainPath(root, Bridge);
            if (!Exists(Path.Combine(root, ModRoot)))
            {
                if (SteamOptions.RecoverRemovedFolder(steamUser, bridge))
                    return "Restored Steam's launch options after the Obliteration runtime was removed.";
                throw new IOException("No Obliteration installation was found here.");
            }
            var command = SteamOptions.Record.Read(PlainPath(root, SteamRecord));
            return UninstallPayload(root, () => SteamOptions.Restore(command, bridge));
        }

        internal static string UninstallPayload(string root, Action deactivate)
        {
            RequireGameClosed();
            var receipt = PlainPath(root, Receipt);
            if (!File.Exists(receipt))
                throw new IOException("This setup did not find its installation record in the selected folder.");

            var receiptHash = Hash(receipt);
            var stateHash = Hash(PlainPath(root, SteamRecord));
            var package = ReadPackage(receipt, allowLegacy: true);
            var remove = new List<string>();
            var keep = new List<string>();
            foreach (var owned in package.Files)
            {
                var path = PlainPath(root, owned.Key);
                if (!Exists(path)) continue;
                if (Directory.Exists(path))
                    throw new IOException("A folder replaced " + owned.Key + ". Setup left it in place.");
                if (Hash(path) == owned.Value) remove.Add(owned.Key);
                else keep.Add(owned.Key);
            }
            foreach (string log in new[] { "ObliterationCombatData/Obliteration.log", "SigmaCombatTempo.log", "SteamLaunch.log" })
                if (Exists(Path.Combine(root, ModRoot, log))) keep.Add(log);

            var stage = NewStage(root);
            var moved = new List<string>();
            bool safeToClear = true;
            try
            {
                RequireGameClosed();
                // Restore Steam first. If file removal fails, a second
                // Uninstall can retry while Steam already launches vanilla.
                deactivate();
                foreach (string name in remove.Concat(new[] { Receipt, SteamRecord }))
                {
                    var live = PlainPath(root, name);
                    string expected = name == Receipt ? receiptHash : name == SteamRecord ? stateHash : package.Files[name];
                    if (Hash(live) != expected)
                        throw new IOException("A file changed during removal: " + name);
                    var saved = PlainPath(stage, name);
                    Directory.CreateDirectory(Path.GetDirectoryName(saved));
                    File.Move(live, saved);
                    moved.Add(name);
                }
            }
            catch
            {
                safeToClear = false;
                foreach (var name in Enumerable.Reverse(moved))
                    File.Move(PlainPath(stage, name), PlainPath(root, name));
                safeToClear = true;
                throw;
            }
            finally
            {
                if (safeToClear) ClearStage(stage, moved);
            }
            RemoveEmptyDirectory(Path.Combine(root, ModRoot, "ObliterationCombatData"));
            RemoveEmptyDirectory(Path.Combine(root, ModRoot, "SigmaCombatData"));
            RemoveEmptyDirectory(Path.Combine(root, ModRoot));
            return "Removed Obliteration. Open Steam and press Play for vanilla Sigma." +
                (keep.Count == 0 ? "" : Environment.NewLine + "Kept your modified files and logs in Obliteration's Runtime folder.");
        }

        static string ManifestInstallDir(string file)
        {
            var m = Regex.Match(File.ReadAllText(file), @"(?m)^\s*""installdir""\s*""([^""]+)""");
            return m.Success ? m.Groups[1].Value : "";
        }

        [STAThread]
        static int Main(string[] args)
        {
            using (var gate = new Mutex(false, @"Local\ObliterationSetup"))
            {
                bool locked;
                try { locked = gate.WaitOne(0); }
                catch (AbandonedMutexException) { locked = true; }
                if (!locked)
                {
                    if (args.Length == 0)
                        MessageBox.Show("Obliteration Setup is already open.", "Obliteration Setup");
                    return 1;
                }
                try { return Run(args); }
                finally { gate.ReleaseMutex(); }
            }
        }

#if UNINSTALL
        static readonly bool Installing = false;
        const string Caption = "Obliteration Uninstaller";
        const string ButtonText = "Uninstall";
#else
        static readonly bool Installing = true;
        const string Caption = "Obliteration Installer";
        const string ButtonText = "Install";
#endif

        static int Run(string[] args)
        {
            if (args.Length != 0) return 64;
            string release = new DirectoryInfo(AppDomain.CurrentDomain.BaseDirectory).FullName
                .TrimEnd(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar);
            uint steamUser = SteamOptions.ActiveUser();
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            using (var form = new Form())
            using (var icon = System.Drawing.Icon.ExtractAssociatedIcon(Application.ExecutablePath))
            {
                form.Text = Caption;
                if (icon != null) form.Icon = icon;
                form.StartPosition = FormStartPosition.CenterScreen;
                form.ClientSize = new System.Drawing.Size(550, 216);
                form.FormBorderStyle = FormBorderStyle.FixedDialog;
                form.MaximizeBox = false;
                form.Font = new System.Drawing.Font("Segoe UI", 9);
                form.AutoScaleMode = AutoScaleMode.Font;
                var instructions = new Label { Left = 18, Top = 16, Width = 514, Height = 58,
                    Text = Installing
                        ? "Close Ninja Gaiden Sigma. In Steam, choose Steam > Exit, then click Install. Setup will verify and install the included files."
                        : "Close Ninja Gaiden Sigma. In Steam, choose Steam > Exit, then click Uninstall. Setup restores Sigma's previous Steam launch option." };
                var folder = new TextBox { Left = 18, Top = 80, Width = 514, ReadOnly = true, Text = release };
                var status = new Label { Left = 18, Top = 115, Width = 514, Height = 27 };
                var bar = new ProgressBar { Left = 18, Top = 168, Width = 380, Height = 19,
                    Visible = false, Style = ProgressBarStyle.Marquee };
                var action = new Button { Text = ButtonText, Left = 430, Top = 163, Width = 102, Height = 30 };
                bool busy = false;
                form.FormClosing += (sender, e) => e.Cancel = busy;
                action.Click += async (sender, e) =>
                {
                    if (busy) return;
                    busy = true;
                    action.Enabled = false;
                    bar.Visible = true;
                    status.Text = Installing ? "Checking the game and Steam profiles." : "Checking the installation.";
                    try
                    {
                        if (steamUser == 0) steamUser = SteamOptions.ActiveUser();
                        var result = await Task.Run(() => Installing ? Install(release, steamUser) : Uninstall(release, steamUser));
                        status.Text = Installing ? "Installation complete." : "Uninstall complete.";
                        MessageBox.Show(form, result, Caption, MessageBoxButtons.OK, MessageBoxIcon.Information);
                    }
                    catch (Exception error)
                    {
                        status.Text = "Setup did not finish.";
                        MessageBox.Show(form, error.Message, Caption, MessageBoxButtons.OK, MessageBoxIcon.Warning);
                    }
                    finally
                    {
                        busy = false;
                        bar.Visible = false;
                        action.Enabled = true;
                    }
                };
                form.Controls.AddRange(new Control[] { instructions, folder, status, action, bar });
                form.AcceptButton = action;
                Application.Run(form);
            }
            return 0;
        }
    }
}
