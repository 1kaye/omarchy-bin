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
| `omarchy-drive-automount` | ~13.3 MB (3 procs: `bash` + `gdbus`) | **~56 KB** (1 proc, raw netlink) |
| `omarchy-hyprland-monitor-watch` | ~12.0 MB (3 procs: `bash` + `socat`) | **~96 KB** (1 proc, raw `AF_UNIX`) |
| `omarchy-system-sleep-monitor` | ~12.0 MB (3 procs: `systemd-inhibit` + `bash` + `dbus-monitor`) | **~88 KB** (1 proc, raw system D-Bus) |
| `omarchy-hyprland-monitor-clamshell` | ~110 ms (`bash` + `awk` + `sed` + `jq`) | **~5 ms** (pure C, no `jq`/`awk`/`sed`) |

~69 MB of idle background daemons squished down to **~348 KB**. Worth it? Probably not. Satisfying? Extremely.

## Structure

Every tool is its own standalone `.c` file under [`src/`](src/) matching `/usr/share/omarchy/bin/` 1-to-1, plus a shared [`src/common.h`](src/common.h) and [`Makefile`](Makefile).
That way when `omarchy update` changes a single upstream script, you can update or delete just that one binary without breaking anything else.

- **Rewritten so far:** 37 `/usr/share/omarchy/bin` scripts + 1 shell service (`screensaver.py`) = **38 static binaries**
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

### 2. Sleep lock systemd drop-in

`omarchy-sleep-lock.service` hardcodes `/usr/bin/omarchy-system-sleep-monitor`. Override it with a user drop-in at **`~/.config/systemd/user/omarchy-sleep-lock.service.d/override.conf`**:

```ini
[Service]
ExecStart=
ExecStart=%h/.local/bin/omarchy-system-sleep-monitor
```

Then reload and restart the service:

```bash
systemctl --user daemon-reload
systemctl --user restart omarchy-sleep-lock.service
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
