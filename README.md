# Browser Profiles — Xfce panel plugin

A button on the Xfce panel that starts browsers with separate, isolated profiles:
each profile has its own bookmarks, history, cookies, passwords and extensions.

- **Left click** — menu of active profiles. Clicking a profile starts its browser
  with that profile. If the browser already runs with this profile, a new window
  opens in it.
- **Right click** — `Settings` and `About`.
- **Ctrl + right click** — the standard panel menu (Move, Remove, Panel Preferences).

In `Settings` a profile is created in two steps: pick one of the browsers found on
the system, then enter the name shown in the menu. Profiles can be renamed, hidden
from the menu (the `Active` checkbox), reordered, have their folder opened, and be
removed with or without their data. While a browser keeps a profile open, its data
cannot be deleted.

## Where data is stored

Following the [XDG Base Directory](https://specifications.freedesktop.org/basedir-spec/latest/)
specification:

| What | Where | Why |
|---|---|---|
| Profile list | `~/.config/xfce4-browser-profiles/profiles.ini` | `~/.config` (`$XDG_CONFIG_HOME`) is for settings |
| Profile data | `~/.local/share/xfce4-browser-profiles/<uuid>/` | `~/.local/share` (`$XDG_DATA_HOME`) is for user data |

`~/.cache` does not fit: it is meant for files that can be deleted without loss,
and cleaners (BleachBit and the like) wipe it. A browser profile with passwords
and bookmarks is data, not cache. Profile folders are created with mode `0700`.

The section name in `profiles.ini` matches the data folder name:

```ini
[0b5c3c4e-4f0a-4d6e-9a2b-1c2d3e4f5a6b]
Name=Work
Browser=firefox-esr
Active=true
```

## Browsers

Browsers are detected from their `.desktop` files (the same ones the applications
menu uses). That is why Debian's `/usr/bin/firefox`, which only calls
`firefox-esr`, does not show up as a second browser.

| Family | Browsers | Started with |
|---|---|---|
| Firefox | Firefox, Firefox ESR, Developer Edition, Nightly, LibreWolf, Waterfox, Floorp, Zen | `firefox --profile <folder>` |
| Chromium | Google Chrome (stable/beta/dev), Chromium, Brave, Microsoft Edge, Vivaldi, Opera, Yandex Browser | `chrome --user-data-dir=<folder>` |

When editing a profile, the browser can only be changed within its family:
Firefox and Chromium profile formats are not compatible.

Flatpak browsers are not supported: their sandbox cannot see the profile folder.
Snap browsers cannot see hidden folders in `~` either.

## Building and installing

The panel headers are needed (once):

```sh
sudo apt install build-essential libxfce4panel-2.0-dev
```

Build, test and install for the current user (no root needed):

```sh
make
make check
make install        # into ~/.local
xfce4-panel -r      # the panel picks up the new plugin
```

Then: `Panel → Panel Preferences → Items → +` → **Browser Profiles**.

`make install` puts the files where xfce4-panel 4.20 looks for them:

- `~/.local/lib/x86_64-linux-gnu/xfce4/panel/plugins/libbrowser-profiles.so`
- `~/.local/share/xfce4/panel/plugins/browser-profiles.desktop`
- `~/.local/share/icons/hicolor/scalable/apps/xfce4-browser-profiles.svg`

System-wide install: `sudo make install PREFIX=/usr`.

### Development: `make deploy`

One command builds the plugin, installs it and loads the new version into the
running panel:

```sh
make deploy
```

- It builds first: if the code does not compile, the working version stays on the panel.
- Plugin already on a panel: only its process restarts. The panel does this by
  itself, without asking, when a plugin process ends with `SIGUSR1`. The tray and
  the other panel items are not touched.
- Plugin not on a panel: it is added right after the system tray (or at the end
  of the first panel when there is no tray), then the panel restarts.
- The module file is replaced by rename, so the running copy is not damaged.

The logic lives in `tools/panel.sh`.

### Uninstalling

`make uninstall` takes the plugin off all panels and removes the installed files.
Profiles and their data stay in place.

## Keyboard shortcut

The profile menu can be opened by a command, for example bound to a key combination:

```sh
xfce4-panel --plugin-event=browser-profiles:popup:bool:true
```

## Layout

| File | Purpose |
|---|---|
| `src/plugin.c` | panel button, menus, Settings/About |
| `src/settings.c` | Settings window and profile dialogs |
| `src/profiles.c` | `profiles.ini`, profile folders, safe deletion |
| `src/browsers.c` | browser list, detection of installed ones, launching, "profile in use" check |
| `tools/panel.sh` | adding to the panel, restarting the plugin, removing from the panel (for `make deploy` and `make uninstall`) |
| `tests/test-core.c` | tests for profile storage, browser detection and launching (in a separate XDG environment with fake browsers) |

The plugin runs in its own process (`X-XFCE-Internal=false`): if it crashes, the
panel keeps working.

## Author and license

Copyright © 2026 Soya Yaos <hi@soyayaos.com> (see `AUTHORS`).

The code is licensed under the GNU General Public License, version 2 or any later
version (`GPL-2.0-or-later`), like the Xfce plugins. The full text is in `COPYING`.

The icon `data/xfce4-browser-profiles.svg` is dedicated to the public domain under
`CC0-1.0`: it can be used anywhere, for any purpose, without conditions. The full
text is in `COPYING.CC0`.
