# Obliteration

Obliteration adds NG2-style dismemberment, wounded enemies, and obliteration techniques to the Steam version of Ninja Gaiden Sigma.

## Build from source

You'll need the [MSYS2 UCRT64](https://www.msys2.org/) GCC toolchain and the 64-bit .NET Framework C# compiler that comes with Windows. 

From PowerShell in this folder, run:
```powershell
git clone --depth 1 --branch v1.3.4 https://github.com/TsudaKageyu/minhook.git deps/minhook
.\build.ps1 -MinHookRoot .\deps\minhook -CompilerRoot C:\msys64\ucrt64\bin
```

Change `-CompilerRoot` to where you installed MSYS2. The files land in `build/`. To play, you'll also need the runtime data from the matching mod release.

- [`src/native/`](src/native) — the combat DLL used by both editions
- [`src/launcher/`](src/launcher) — the standalone Steam launcher
- [`src/setup/`](src/setup) — the installer and uninstaller

## Credits

[gamboozino](https://github.com/gamboozino/ng2recomp) for the NG2 recompilation we used for gameplay research
[Tsuda Kageyu and contributors](https://github.com/TsudaKageyu/minhook) for MinHook
[tianmuxia](https://www.nexusmods.com/ninjagaidenmastercollection/mods/34?tab=files) for Tmx NgLoader. 

I used OpenAI's Codex extensively to develop and test the mod by the way.
Ninja Gaiden is the work of Team Ninja and Koei Tecmo. Third-party notices are in [`licenses/`](licenses).
