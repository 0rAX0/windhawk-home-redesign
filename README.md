# Windhawk Home Redesign (prototype)

![The redesigned home page: enabled mods as cards with screenshots, area filters and a search box](docs/home.jpg)

A [Windhawk](https://windhawk.net) mod that replaces the home page of the 2.0 beta:

- **Enabled** mods first, then **Disabled** as a compact list, then **Featured**
- One search box for installed and online mods
- Filter pills by area (File Explorer, Taskbar, Start menu, ...)
- Update badges, and the first readme screenshot on each card
- A responsive grid
- **Windows 11 style**, **Screenshots** and **Featured** switches in the mod's Settings tab

Groups and multi-select aren't included: use **Classic view**.

## Settings

![The mod's Settings tab with switches for Windows 11 style, Screenshots and Featured mods](docs/settings.webp)

## Install

Needs Windhawk 2.0 beta. In an administrator PowerShell, from this folder:

```powershell
& 'C:\Program Files\Windhawk\windhawk-cli.exe' mod install --file .\home-redesign.wh.cpp
```

To turn it off:

```powershell
& 'C:\Program Files\Windhawk\windhawk-cli.exe' mod disable local@windhawk-home-redesign
```

## Limits

- It relies on the app's internal commands, so a Windhawk update can break it.
- Mods don't declare a category, so the pills are guessed from each mod's name,
  description and target processes (English only).

## Testing without Windhawk

`test/make-harness.py` builds `test/harness.html`, which runs the mod's page
against a fake shell, using your own installed mods:

```powershell
& 'C:\Program Files\Windhawk\windhawk-cli.exe' --json mod list | Set-Content -Encoding utf8 $env:TEMP\mods.json
```

```powershell
python -I .\test\make-harness.py $env:TEMP\mods.json
```

The generated page lists your installed mods, so it's left out of git.
