# omarchy-bin

Static C (`musl-gcc`) rewrites of Omarchy's shell scripts.

## Why?

Why not?

I opened `btop`, saw a bash script + `gdbus` + `socat` + `systemd-inhibit` casually eating **4–13 MB of my RAM each** just to sit there doing nothing, and took it personally lol.

So I rewrote them in C and statically linked them with `musl-gcc`.

## Results (the petty flex)

| Daemon | Stock Omarchy | `omarchy-bin` (static musl) |
|---|---|---|
| `omarchy-idle-screensaver` (`screensaver.py`) | ~31.5 MB (`python3` + PyGObject + Gio/GLib) | **~108 KB** (1 proc, raw session D-Bus) |
| `omarchy-hyprland-monitor-watch` (docked) | ~18.2 MB (2× `bash` + `socat` + `gdbus`) | **~180 KB** (raw `AF_UNIX` + raw system D-Bus, no `gdbus`/`socat`) |
| `omarchy-drive-automount` | ~13.3 MB (3 procs: `bash` + `gdbus`) | **~56 KB** (1 proc, raw netlink) |
| `omarchy-system-sleep-monitor` | ~12.0 MB (3 procs: `systemd-inhibit` + `bash` + `dbus-monitor`) | **~88 KB** (1 proc, raw system D-Bus) |
| `omarchy-crash-watch` (`omarchy-crash-watch.service`) | ~7.6 MB (2× `bash` + `jq` per event) | **~168 KB** (pure C JSON parser, no `bash`/`jq`/`awk`) |
| `omarchy-launch-shell` | ~4.0 MB (`bash` supervisor) | **~60 KB** (static C supervisor) |
| `omarchy-hyprland-monitor-clamshell` | ~110 ms (`bash` + `awk` + `sed` + `jq`) | **~5 ms** (pure C, no `jq`/`awk`/`sed`) |

~86+ MB of idle bash/Python/gdbus/socat overhead squished down to **~660 KB**. Worth it? Probably not. Satisfying? Extremely.

## Structure

- [`src/`](src/) holds standalone 1-to-1 `.c` rewrites matching `/usr/share/omarchy/bin/` scripts, plus a shared [`src/common.h`](src/common.h) and [`Makefile`](Makefile).
- [`custom/`](custom/) holds non-`/usr/share/omarchy/bin/` C tools (shell service rewrites and custom Hyprland helpers).

That way when `omarchy update` changes a single upstream script, you can update or delete just that one binary without breaking anything else.

- **Rewritten `/usr/share/omarchy/bin` scripts (`src/`):** 114
- **Non-`bin` C tools (`custom/`):** 5 (`omarchy-idle-screensaver` + 3× `omarchy-clipboard-*` shell helpers + `full-width-toggle` Hyprland helper)
- **Not rewritten yet:** see [`REMAINING.md`](REMAINING.md)

## Build & Install

Requires `musl` (`pacman -S musl`):

```bash
# Build all binaries into ~/.local/bin/
make -j$(nproc)

# Rebuild a single tool
make omarchy-drive-automount

# Revert a single tool back to stock Omarchy
rm ~/.local/bin/<tool-name>
```

## Safe Override (No `/usr/share/omarchy/` Edits)

Nothing in `/usr/share/omarchy/` is touched, so `omarchy update` won't wipe anything.

### 1. Hyprland `PATH` override

Omarchy's default `envs.lua` forces `/usr/share/omarchy/bin` to the front of `PATH`. Add this to the bottom of **`~/.config/hypr/hyprland.lua`** (after `require("default.hypr.omarchy")`):

```lua
-- Keep ~/.local/bin ahead of /usr/share/omarchy/bin so personal overrides
-- take precedence cleanly.
do
  local local_bin = (os.getenv("HOME") or "") .. "/.local/bin"
  local omarchy_bin = (os.getenv("OMARCHY_PATH") or "/usr/share/omarchy") .. "/bin"
  local kept = { local_bin, omarchy_bin }
  for entry in (os.getenv("PATH") or "/usr/local/bin:/usr/bin"):gmatch("[^:]+") do
    if entry ~= local_bin and entry ~= omarchy_bin then
      table.insert(kept, entry)
    end
  end
  hl.env("PATH", table.concat(kept, ":"))
end
```

Then reload Hyprland (or reboot for startup daemons to pick it up):

```bash
hyprctl reload
```

### 2. Systemd user drop-ins (`sleep-lock` & `crash-watch`)

`omarchy-sleep-lock.service` and `omarchy-crash-watch.service` hardcode `/usr/bin/...`. Override them with user drop-ins:

**`~/.config/systemd/user/omarchy-sleep-lock.service.d/override.conf`**:

```ini
[Service]
ExecStart=
ExecStart=%h/.local/bin/omarchy-system-sleep-monitor
```

**`~/.config/systemd/user/omarchy-crash-watch.service.d/override.conf`**:

```ini
[Service]
ExecStart=
ExecStart=%h/.local/bin/omarchy-crash-watch
```

Then reload and restart both services:

```bash
systemctl --user daemon-reload
systemctl --user restart omarchy-sleep-lock.service omarchy-crash-watch.service
```

### 3. Idle screensaver inhibitor (`omarchy.idle` plugin)

Clone the built-in idle service plugin so upgrades never overwrite it:

```bash
omarchy plugin clone omarchy.idle
```

Then in **`~/.config/omarchy/plugins/<username>.idle/Service.qml`**, replace the `screensaverInhibitService` command:

```qml
command: [Quickshell.env("HOME") + "/.local/bin/omarchy-idle-screensaver"]
```

And restart the shell:

```bash
omarchy restart shell
```

### 4. Clipboard `wl-paste` watcher helpers (`omarchy.clipboard` plugin)

Clone the built-in clipboard plugin so `wl-paste --watch` runs static C instead of `bash` + `perl` + `python3`:

```bash
omarchy plugin clone omarchy.clipboard
```

Then in **`~/.config/omarchy/plugins/<username>.clipboard/Clipboard.qml`**, point `captureScript`, `persistScript`, and `sweepScript` at `~/.local/bin/omarchy-clipboard-{capture,persist,sweep}`, and restart the shell (`omarchy restart shell`).

### 5. Custom Hyprland helper: `full-width-toggle` (`SUPER + ALT + F`)

Unlike the 1-to-1 `/usr/share/omarchy/bin` rewrites above, `full-width-toggle` is a **custom Hyprland helper** (upstream Omarchy binds `SUPER + ALT + F` directly to `hl.dsp.window.fullscreen({ mode = "maximized" })`, which locks focus movement in `scrolling` mode).

Rebind it in **`~/.config/hypr/bindings.lua`**:

```lua
o.rebind("SUPER + ALT + F", "Full width", "full-width-toggle")
```
