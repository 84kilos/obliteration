using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using Microsoft.Win32;

namespace ObliterationSetup
{
    // Minimal reader for Steam's quoted KeyValues file. Edits preserve text
    // outside the app's LaunchOptions entry, including the UTF-8 BOM.
    internal static class SteamOptions
    {
        const string AppId = "1580780";
        const string StateMarker = "Obliteration Steam options 1";
        static readonly UTF8Encoding Utf8 = new UTF8Encoding(false, true);

        sealed class Entry
        {
            public readonly string Key;
            public readonly int Start;
            public readonly int ValueStart;
            public string Value;
            public List<Entry> Children;
            public int Close;
            public int End;
            public Entry(string key, int start, int valueStart) { Key=key; Start=start; ValueStart=valueStart; }
        }

        sealed class Parser
        {
            readonly string source;
            int offset;
            public Parser(string value) { source=value; }
            void Skip()
            {
                while (offset < source.Length)
                {
                    if (Char.IsWhiteSpace(source[offset]) || source[offset] == '\uFEFF') { offset++; continue; }
                    if (source[offset] == '/' && offset+1 < source.Length && source[offset+1] == '/')
                    {
                        while (offset < source.Length && source[offset] != '\n') offset++;
                        continue;
                    }
                    break;
                }
            }
            string Token()
            {
                if (offset >= source.Length || source[offset] == '{' || source[offset] == '}') throw Invalid();
                if (source[offset] != '"')
                {
                    int start = offset;
                    while (offset < source.Length && !Char.IsWhiteSpace(source[offset]) &&
                           source[offset] != '{' && source[offset] != '}') offset++;
                    return source.Substring(start, offset-start);
                }
                offset++;
                var text = new StringBuilder();
                while (offset < source.Length)
                {
                    char next = source[offset++];
                    if (next == '"') return text.ToString();
                    if (next == '\\' && offset < source.Length)
                    {
                        switch (source[offset])
                        {
                            case '\\': case '"': next = source[offset++]; break;
                            case 'n': offset++; next = '\n'; break;
                            case 'r': offset++; next = '\r'; break;
                            case 't': offset++; next = '\t'; break;
                        }
                    }
                    text.Append(next);
                }
                throw Invalid();
            }
            public List<Entry> Entries(int depth, out int close)
            {
                if (depth > 64) throw Invalid();
                var result = new List<Entry>();
                for (Skip(); offset < source.Length && source[offset] != '}'; Skip())
                {
                    int start = offset;
                    var key = Token();
                    Skip();
                    var next = new Entry(key, start, offset);
                    if (offset < source.Length && source[offset] == '{')
                    {
                        offset++;
                        next.Children = Entries(depth + 1, out next.Close);
                        if (offset >= source.Length || source[offset++] != '}') throw Invalid();
                    }
                    else next.Value = Token();
                    next.End = offset;
                    result.Add(next);
                }
                close = offset;
                if (depth == 0 && offset != source.Length) throw Invalid();
                return result;
            }
        }

        public sealed class Record
        {
            public uint User;
            public string Original;
            public string Installed;
            public void Write(string path)
            {
                using (var file = new FileStream(path, FileMode.CreateNew, FileAccess.Write, FileShare.None))
                using (var writer = new BinaryWriter(file, Utf8))
                {
                    writer.Write(StateMarker);
                    writer.Write(User);
                    writer.Write(Original != null);
                    if (Original != null) writer.Write(Original);
                    writer.Write(Installed);
                }
            }
            public static Record Read(string path)
            {
                using (var file = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read))
                using (var reader = new BinaryReader(file, Utf8))
                {
                    if (file.Length > 64000 || reader.ReadString() != StateMarker) throw Invalid();
                    var result = new Record { User=reader.ReadUInt32() };
                    if (reader.ReadBoolean()) result.Original=reader.ReadString();
                    result.Installed=reader.ReadString();
                    if (result.User == 0 || file.Position != file.Length) throw Invalid();
                    return result;
                }
            }
        }

        sealed class Config
        {
            readonly string source;
            readonly Entry game;
            readonly Entry apps;
            readonly Entry options;
            public string Current { get { return options == null ? null : options.Value; } }

            public Config(string sourceText)
            {
                source=sourceText;
                int unused;
                var records = new Parser(source).Entries(0,out unused);
                foreach (string name in new[] { "UserLocalConfigStore", "Software", "Valve", "Steam", "apps" })
                {
                    apps=Find(records,name);
                    if (apps == null || apps.Children == null) throw Invalid();
                    records=apps.Children;
                }
                game=Find(records,AppId);
                if (game != null)
                {
                    if (game.Children == null) throw Invalid();
                    options=Find(game.Children,"LaunchOptions");
                    if (options != null && options.Children != null) throw Invalid();
                }
            }

            static Entry Find(IEnumerable<Entry> values, string key)
            {
                var choices = values.Where(item => String.Equals(item.Key,key,StringComparison.OrdinalIgnoreCase)).Take(2).ToArray();
                if (choices.Length > 1) throw Invalid();
                return choices.FirstOrDefault();
            }

            static string Quote(string value)
            {
                return "\"" + value.Replace("\\","\\\\").Replace("\"","\\\"").Replace("\t","\\t")
                                  .Replace("\n","\\n").Replace("\r","\\r") + "\"";
            }

            public string WithOptions(string value)
            {
                if (String.Equals(Current,value,StringComparison.Ordinal)) return source;
                if (options != null)
                {
                    if (value == null) return source.Remove(options.Start, options.End-options.Start);
                    return source.Substring(0,options.ValueStart) + Quote(value) + source.Substring(options.End);
                }
                string nl = source.Contains("\r\n") ? "\r\n" : "\n";
                string option = "\"LaunchOptions\"\t\t"+Quote(value);
                if (game != null) return source.Insert(game.Close,"\t"+option+nl+"\t\t\t\t\t");
                return source.Insert(apps.Close,
                     "\t\""+AppId+"\""+nl+"\t\t\t\t\t{"+nl+"\t\t\t\t\t\t"+option+nl+
                     "\t\t\t\t\t}"+nl+"\t\t\t\t");
            }
        }

        static IOException Invalid() { return new IOException("Setup could not recognize this Steam profile. No launch option was changed."); }

        internal static uint ActiveUser()
        {
            object active = Registry.GetValue(@"HKEY_CURRENT_USER\Software\Valve\Steam\ActiveProcess","ActiveUser",0);
            return active is int ? unchecked((uint)(int)active) : 0;
        }

        internal static string SteamRoot()
        {
            string directory = Registry.GetValue(@"HKEY_CURRENT_USER\Software\Valve\Steam","SteamPath","") as string;
            if (String.IsNullOrEmpty(directory) || !Directory.Exists(directory)) throw new IOException("Start Steam once so setup can find it.");
            return Path.GetFullPath(directory);
        }

        static uint OnlyLocalUser()
        {
            string users=Path.Combine(SteamRoot(),"userdata");
            var found=new List<uint>();
            foreach (string directory in Directory.EnumerateDirectories(users).Take(4096))
            {
                uint user;
                if (UInt32.TryParse(Path.GetFileName(directory),NumberStyles.None,CultureInfo.InvariantCulture,out user) &&
                    user!=0 && File.Exists(Path.Combine(directory,"config","localconfig.vdf")))
                    found.Add(user);
            }
            if (found.Count!=1)
                throw new IOException("Open Steam on the profile you play with, reopen setup, then quit Steam before continuing.");
            return found[0];
        }

        internal static string ProfilePath(uint user)
        {
            if (user==0) throw Invalid();
            string directory=SteamRoot();
            foreach (string piece in new[] { "userdata", user.ToString(CultureInfo.InvariantCulture), "config", "localconfig.vdf" })
            {
                directory=Path.Combine(directory,piece);
                if ((File.GetAttributes(directory)&FileAttributes.ReparsePoint)!=0) throw Invalid();
            }
            return directory;
        }

        internal static void RequireSteamClosed()
        {
            var processes = Process.GetProcessesByName("steam");
            try
            {
                if (processes.Length != 0)
                    throw new IOException("In Steam, choose Steam > Exit, then click the setup button again. This lets setup update Sigma's launch option safely.");
            }
            finally { foreach (var process in processes) process.Dispose(); }
        }

        static string Read(string path)
        {
            var file = new FileInfo(path);
            if (!file.Exists || file.Length > 64L*1024*1024) throw Invalid();
            return Utf8.GetString(File.ReadAllBytes(path));
        }

        internal static string Prefix(string bridge)
        {
            return "\""+bridge+"\" %command%";
        }

        internal static Record Plan(uint selected, string bridge)
        {
            RequireSteamClosed();
            uint user=selected==0?OnlyLocalUser():selected;
            var config=new Config(Read(ProfilePath(user)));
            var original=config.Current;
            if (original!=null && (original.IndexOf("%command%",StringComparison.OrdinalIgnoreCase)>=0 ||
                 original.IndexOf("ObliterationSteam.exe",StringComparison.OrdinalIgnoreCase)>=0))
                throw new IOException("Sigma already has a custom launch command. Setup left it in place.");
            return new Record { User=user, Original=original,
                Installed=Prefix(bridge)+(String.IsNullOrWhiteSpace(original)?"":" "+original) };
        }

        static void Save(string path, string before, string after, Action ensureClosed)
        {
            if (before==after) return;
            var temporary=Path.Combine(Path.GetDirectoryName(path),".Obliteration-"+Guid.NewGuid().ToString("N")+".tmp");
            try
            {
                using (var stream=new FileStream(temporary,FileMode.CreateNew,FileAccess.Write,FileShare.None))
                {
                    var data=Utf8.GetBytes(after);
                    stream.Write(data,0,data.Length);
                    stream.Flush(true);
                }
                ensureClosed();
                if (Read(path)!=before) throw new IOException("The Steam profile changed while setup was working.");
                File.Replace(temporary,path,null);
            }
            finally { if (File.Exists(temporary)) File.Delete(temporary); }
        }

        internal static void Apply(Record record)
        {
            RequireSteamClosed();
            ApplyToFile(ProfilePath(record.User),record,RequireSteamClosed);
        }

        internal static void ApplyToFile(string path, Record record, Action ensureClosed)
        {
            string before=Read(path);
            var config=new Config(before);
            if (config.Current!=record.Original) throw new IOException("Sigma's launch options changed during setup.");
            Save(path,before,config.WithOptions(record.Installed),ensureClosed);
        }

        internal static void Restore(Record record, string bridge)
        {
            RequireSteamClosed();
            RestoreFile(ProfilePath(record.User),record,bridge,RequireSteamClosed);
        }

        internal static void RestoreFile(string path, Record record, string bridge, Action ensureClosed)
        {
            if (record.Installed!=Prefix(bridge)+(String.IsNullOrWhiteSpace(record.Original)?"":" "+record.Original))
                throw Invalid();
            string before=Read(path);
            var config=new Config(before);
            if (config.Current==record.Installed)
                Save(path,before,config.WithOptions(record.Original),ensureClosed);
            else if (config.Current!=null && config.Current.IndexOf("ObliterationSteam.exe",StringComparison.OrdinalIgnoreCase)>=0)
                throw new IOException("Sigma's launch command has been edited. Clear the Obliteration command in Steam's Launch Options first.");
        }

        internal static bool RecoverRemovedFolder(uint selected, string bridge)
        {
            RequireSteamClosed();
            uint user=selected==0?OnlyLocalUser():selected;
            return RecoverRemovedFolderFile(ProfilePath(user),bridge,RequireSteamClosed);
        }

        internal static bool RecoverRemovedFolderFile(string path, string bridge, Action ensureClosed)
        {
            var before=Read(path);
            var config=new Config(before);
            var prefix=Prefix(bridge);
            var current=config.Current;
            if (current==null || (current!=prefix && !current.StartsWith(prefix+" ",StringComparison.Ordinal)))
                return false;
            // The owned option begins with the exact bridge and %command%.
            // Keep any flags the install appended after that prefix.
            var original=current.Length==prefix.Length?null:current.Substring(prefix.Length+1);
            Save(path,before,config.WithOptions(original),ensureClosed);
            return true;
        }

        // Read-only fixture and current Steam-profile validation.
        internal static string Preview(string before, string value)
        {
            return new Config(before).WithOptions(value);
        }
        internal static string Current(string before) { return new Config(before).Current; }
    }
}
