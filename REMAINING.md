# Remaining `/usr/share/omarchy/bin` Scripts

Snapshot comparing `/usr/share/omarchy/bin/` against `~/.local/src/omarchy-bin/src/`.

- **Total upstream (`/usr/share/omarchy/bin`):** 671
- **Rewritten in C (`/usr/share/omarchy/bin`):** 56
- **Extra shell service rewrites:** 1 (`omarchy-idle-screensaver`)
- **Custom Hyprland helpers (non-upstream `bin`):** 1 (`full-width-toggle`)
- **Remaining upstream scripts:** 615

## Already Rewritten (57)

- [x] `omarchy-audio-input-mute`
- [x] `omarchy-audio-input-set-default`
- [x] `omarchy-audio-mv7plus`
- [x] `omarchy-audio-output-set-default`
- [x] `omarchy-audio-output-sink`
- [x] `omarchy-audio-output-switch`
- [x] `omarchy-audio-output-volume`
- [x] `omarchy-audio-sink-availability`
- [x] `omarchy-audio-source-switch`
- [x] `omarchy-audio-tuning`
- [x] `omarchy-brightness-display`
- [x] `omarchy-brightness-display-apple`
- [x] `omarchy-brightness-display-ddc`
- [x] `omarchy-brightness-keyboard-mute`
- [x] `omarchy-cmd-present`
- [x] `omarchy-crash-watch`
- [x] `omarchy-display-text-size`
- [x] `omarchy-drive-automount`
- [x] `omarchy-drive-unlock`
- [x] `omarchy-hw-clamshell`
- [x] `omarchy-hw-display`
- [x] `omarchy-hw-external-monitors`
- [x] `omarchy-hw-laptop`
- [x] `omarchy-hw-laptop-closed`
- [x] `omarchy-hw-match`
- [x] `omarchy-hyprland-monitor-clamshell`
- [x] `omarchy-hyprland-monitor-external-active`
- [x] `omarchy-hyprland-monitor-focused`
- [x] `omarchy-hyprland-monitor-focused-apple`
- [x] `omarchy-hyprland-monitor-identity`
- [x] `omarchy-hyprland-monitor-internal`
- [x] `omarchy-hyprland-monitor-internal-mirror`
- [x] `omarchy-hyprland-monitor-laptop`
- [x] `omarchy-hyprland-monitor-layout`
- [x] `omarchy-hyprland-monitor-modeless`
- [x] `omarchy-hyprland-monitor-persist`
- [x] `omarchy-hyprland-monitor-resolution`
- [x] `omarchy-hyprland-monitor-rotate`
- [x] `omarchy-hyprland-monitor-scaling`
- [x] `omarchy-hyprland-monitor-watch`
- [x] `omarchy-hyprland-reload-guard`
- [x] `omarchy-hyprland-toggle`
- [x] `omarchy-hyprland-toggle-disabled`
- [x] `omarchy-hyprland-toggle-enabled`
- [x] `omarchy-hyprland-workspace-layout-current`
- [x] `omarchy-hyprland-workspace-layout-toggle` *(custom cycle: scrolling → dwindle → floating)*
- [x] `omarchy-idle-screensaver` *(shell service)*
- [x] `omarchy-launch-shell`
- [x] `omarchy-monitor-state`
- [x] `omarchy-notification-wait`
- [x] `omarchy-osd`
- [x] `omarchy-restart-audio`
- [x] `omarchy-restart-hyprctl`
- [x] `omarchy-system-lid-inhibit`
- [x] `omarchy-system-sleep-lock`
- [x] `omarchy-system-sleep-monitor`
- [x] `omarchy-toggle-enabled`

## Custom Hyprland Helpers (1, non-upstream `bin`)

- [x] `full-width-toggle` *(scrolling-safe `SUPER + ALT + F` toggle; upstream uses inline `hl.dsp.window.fullscreen` dispatcher)*

## Not Rewritten Yet (615)

### `omarchy` (1)

- [ ] `omarchy`

### `omarchy-agent` (51)

- [ ] `omarchy-agent`
- [ ] `omarchy-agent-account-add`
- [ ] `omarchy-agent-account-copy`
- [ ] `omarchy-agent-account-dispatch`
- [ ] `omarchy-agent-account-exec`
- [ ] `omarchy-agent-account-home`
- [ ] `omarchy-agent-account-list`
- [ ] `omarchy-agent-account-remove`
- [ ] `omarchy-agent-account-rename`
- [ ] `omarchy-agent-account-state`
- [ ] `omarchy-agent-account-threshold`
- [ ] `omarchy-agent-account-transfer`
- [ ] `omarchy-agent-account-use`
- [ ] `omarchy-agent-crash`
- [ ] `omarchy-agent-instructions`
- [ ] `omarchy-agent-integrate-herdr`
- [ ] `omarchy-agent-launcher`
- [ ] `omarchy-agent-logo`
- [ ] `omarchy-agent-look-app`
- [ ] `omarchy-agent-look-page`
- [ ] `omarchy-agent-look-plugin`
- [ ] `omarchy-agent-look-theme`
- [ ] `omarchy-agent-make`
- [ ] `omarchy-agent-pi-defaults`
- [ ] `omarchy-agent-prompt`
- [ ] `omarchy-agent-resume`
- [ ] `omarchy-agent-skills-link`
- [ ] `omarchy-agent-usage-agy`
- [ ] `omarchy-agent-usage-claude`
- [ ] `omarchy-agent-usage-codex`
- [ ] `omarchy-agent-usage-copilot`
- [ ] `omarchy-agent-usage-cursor`
- [ ] `omarchy-agent-usage-deepseek`
- [ ] `omarchy-agent-usage-devin`
- [ ] `omarchy-agent-usage-fireworks`
- [ ] `omarchy-agent-usage-grok`
- [ ] `omarchy-agent-usage-grokbot`
- [ ] `omarchy-agent-usage-hermes`
- [ ] `omarchy-agent-usage-kimchi`
- [ ] `omarchy-agent-usage-kimi`
- [ ] `omarchy-agent-usage-local`
- [ ] `omarchy-agent-usage-minimax`
- [ ] `omarchy-agent-usage-muse`
- [ ] `omarchy-agent-usage-ollama`
- [ ] `omarchy-agent-usage-opencode`
- [ ] `omarchy-agent-usage-openrouter`
- [ ] `omarchy-agent-usage-qwen`
- [ ] `omarchy-agent-usage-synthetic`
- [ ] `omarchy-agent-usage-update`
- [ ] `omarchy-agent-usage-vibe`
- [ ] `omarchy-agent-usage-zai`

### `omarchy-apply` (8)

- [ ] `omarchy-apply-fingerprint-pam`
- [ ] `omarchy-apply-gpu-memory`
- [ ] `omarchy-apply-hardware`
- [ ] `omarchy-apply-high-memory`
- [ ] `omarchy-apply-lock`
- [ ] `omarchy-apply-n1x-gpu-memory`
- [ ] `omarchy-apply-pacman`
- [ ] `omarchy-apply-system`

### `omarchy-ascii` (1)

- [ ] `omarchy-ascii`

### `omarchy-bar` (2)

- [ ] `omarchy-bar`
- [ ] `omarchy-bar-text-color`

### `omarchy-battery` (4)

- [ ] `omarchy-battery-limit`
- [ ] `omarchy-battery-low`
- [ ] `omarchy-battery-present`
- [ ] `omarchy-battery-status`

### `omarchy-bluetooth` (3)

- [ ] `omarchy-bluetooth`
- [ ] `omarchy-bluetooth-device`
- [ ] `omarchy-bluetooth-power`

### `omarchy-boot` (7)

- [ ] `omarchy-boot-backend`
- [ ] `omarchy-boot-cmdline`
- [ ] `omarchy-boot-notify`
- [ ] `omarchy-boot-rebuild`
- [ ] `omarchy-boot-switch`
- [ ] `omarchy-boot-sync`
- [ ] `omarchy-boot-sync-initcpio`

### `omarchy-branding` (4)

- [ ] `omarchy-branding-about`
- [ ] `omarchy-branding-about-animation`
- [ ] `omarchy-branding-about-cpu`
- [ ] `omarchy-branding-screensaver`

### `omarchy-brightness` (1)

- [ ] `omarchy-brightness-keyboard`

### `omarchy-camera` (5)

- [ ] `omarchy-camera`
- [ ] `omarchy-camera-guard`
- [ ] `omarchy-camera-relay`
- [ ] `omarchy-camera-relay-daemon`
- [ ] `omarchy-camera-tuning`

### `omarchy-capture` (9)

- [ ] `omarchy-capture-qr`
- [ ] `omarchy-capture-region`
- [ ] `omarchy-capture-screenrecording`
- [ ] `omarchy-capture-screenrecording-process`
- [ ] `omarchy-capture-screenrecording-with-webcam`
- [ ] `omarchy-capture-screenshot`
- [ ] `omarchy-capture-text`
- [ ] `omarchy-capture-webcam-list`
- [ ] `omarchy-capture-webcam-resize`

### `omarchy-channel` (2)

- [ ] `omarchy-channel-current`
- [ ] `omarchy-channel-set`

### `omarchy-chromium` (3)

- [ ] `omarchy-chromium-add-feature`
- [ ] `omarchy-chromium-copy-url-host`
- [ ] `omarchy-chromium-ytdlp-host`

### `omarchy-clipboard` (3)

- [ ] `omarchy-clipboard-open`
- [ ] `omarchy-clipboard-paste-file`
- [ ] `omarchy-clipboard-paste-text`

### `omarchy-cmd` (5)

- [ ] `omarchy-cmd-browser-handoff`
- [ ] `omarchy-cmd-default-browser`
- [ ] `omarchy-cmd-editor-mimetypes`
- [ ] `omarchy-cmd-missing`
- [ ] `omarchy-cmd-terminal-cwd`

### `omarchy-crash` (1)

- [ ] `omarchy-crash-mute`

### `omarchy-default` (7)

- [ ] `omarchy-default-agent`
- [ ] `omarchy-default-browser`
- [ ] `omarchy-default-browser-offer-chrome`
- [ ] `omarchy-default-browser-switch-to-chrome`
- [ ] `omarchy-default-dictation`
- [ ] `omarchy-default-editor`
- [ ] `omarchy-default-terminal`

### `omarchy-dev` (13)

- [ ] `omarchy-dev-add-migration`
- [ ] `omarchy-dev-benchmark-cli`
- [ ] `omarchy-dev-benchmark-theme-switcher`
- [ ] `omarchy-dev-font`
- [ ] `omarchy-dev-install-ydoo`
- [ ] `omarchy-dev-link`
- [ ] `omarchy-dev-notification-demo`
- [ ] `omarchy-dev-pack-chrome-extensions`
- [ ] `omarchy-dev-pkg-test`
- [ ] `omarchy-dev-status`
- [ ] `omarchy-dev-theme-preview`
- [ ] `omarchy-dev-ui-preview`
- [ ] `omarchy-dev-unlink`

### `omarchy-device` (4)

- [ ] `omarchy-device-gpu-hybrid`
- [ ] `omarchy-device-keyboard-toprow`
- [ ] `omarchy-device-touchpad`
- [ ] `omarchy-device-touchscreen`

### `omarchy-dictation` (5)

- [ ] `omarchy-dictation`
- [ ] `omarchy-dictation-hex`
- [ ] `omarchy-dictation-superwhisper`
- [ ] `omarchy-dictation-use`
- [ ] `omarchy-dictation-voxtype`

### `omarchy-disk` (1)

- [ ] `omarchy-disk-speedtest`

### `omarchy-dns` (1)

- [ ] `omarchy-dns`

### `omarchy-dock` (1)

- [ ] `omarchy-dock`

### `omarchy-done` (1)

- [ ] `omarchy-done`

### `omarchy-drive` (3)

- [ ] `omarchy-drive-info`
- [ ] `omarchy-drive-password`
- [ ] `omarchy-drive-select`

### `omarchy-file` (1)

- [ ] `omarchy-file-select`

### `omarchy-font` (4)

- [ ] `omarchy-font-cjk`
- [ ] `omarchy-font-current`
- [ ] `omarchy-font-list`
- [ ] `omarchy-font-set`

### `omarchy-games` (7)

- [ ] `omarchy-games-retro-cores`
- [ ] `omarchy-games-retro-install`
- [ ] `omarchy-games-vibes-copy`
- [ ] `omarchy-games-vibes-install`
- [ ] `omarchy-games-vibes-launch`
- [ ] `omarchy-games-vibes-remove`
- [ ] `omarchy-games-vibes-update`

### `omarchy-git` (1)

- [ ] `omarchy-git-url-check`

### `omarchy-hibernation` (4)

- [ ] `omarchy-hibernation-available`
- [ ] `omarchy-hibernation-encrypted`
- [ ] `omarchy-hibernation-remove`
- [ ] `omarchy-hibernation-setup`

### `omarchy-hook` (2)

- [ ] `omarchy-hook`
- [ ] `omarchy-hook-install`

### `omarchy-hw` (39)

- [ ] `omarchy-hw-aarch64`
- [ ] `omarchy-hw-aarch64-apple`
- [ ] `omarchy-hw-aarch64-gb10`
- [ ] `omarchy-hw-aarch64-n1x`
- [ ] `omarchy-hw-aarch64-qualcomm`
- [ ] `omarchy-hw-apple-silicon`
- [ ] `omarchy-hw-asus-expertbook-b9406`
- [ ] `omarchy-hw-asus-rog`
- [ ] `omarchy-hw-asus-zenbook-ux5406aa`
- [ ] `omarchy-hw-dell-xps-haptic-touchpad`
- [ ] `omarchy-hw-dell-xps-oled`
- [ ] `omarchy-hw-elgato-camlink-4k`
- [ ] `omarchy-hw-facetimehd`
- [ ] `omarchy-hw-fingerprint`
- [ ] `omarchy-hw-framework16`
- [ ] `omarchy-hw-hybrid-gpu`
- [ ] `omarchy-hw-intel`
- [ ] `omarchy-hw-intel-ptl`
- [ ] `omarchy-hw-intel-sof`
- [ ] `omarchy-hw-match-device-tree`
- [ ] `omarchy-hw-n1x`
- [ ] `omarchy-hw-nvidia`
- [ ] `omarchy-hw-nvidia-display`
- [ ] `omarchy-hw-nvidia-gsp`
- [ ] `omarchy-hw-nvidia-without-gsp`
- [ ] `omarchy-hw-pci`
- [ ] `omarchy-hw-platform`
- [ ] `omarchy-hw-razer`
- [ ] `omarchy-hw-recover-internal-monitor`
- [ ] `omarchy-hw-software-rendering`
- [ ] `omarchy-hw-surface`
- [ ] `omarchy-hw-touchpad`
- [ ] `omarchy-hw-touchscreen`
- [ ] `omarchy-hw-vm`
- [ ] `omarchy-hw-vulkan`
- [ ] `omarchy-hw-wait-camera-access`
- [ ] `omarchy-hw-wait-soundwire`
- [ ] `omarchy-hw-webcam`
- [ ] `omarchy-hw-x86`

### `omarchy-hyprland` (20)

- [ ] `omarchy-hyprland-animations-off`
- [ ] `omarchy-hyprland-corners`
- [ ] `omarchy-hyprland-focus-app`
- [ ] `omarchy-hyprland-monitor-config-upgrade`
- [ ] `omarchy-hyprland-session-lock-stranded`
- [ ] `omarchy-hyprland-session-locked`
- [ ] `omarchy-hyprland-software-rendering`
- [ ] `omarchy-hyprland-window-close-all`
- [ ] `omarchy-hyprland-window-gaps-toggle`
- [ ] `omarchy-hyprland-window-minimize`
- [ ] `omarchy-hyprland-window-pop`
- [ ] `omarchy-hyprland-window-single-square-aspect-toggle`
- [ ] `omarchy-hyprland-window-tile`
- [ ] `omarchy-hyprland-window-tiled-fullscreen-toggle`
- [ ] `omarchy-hyprland-window-transparency`
- [ ] `omarchy-hyprland-window-transparency-toggle`
- [ ] `omarchy-hyprland-window-width`
- [x] `omarchy-hyprland-workspace-layout-current`
- [ ] `omarchy-hyprland-workspace-layout-default`
- [x] `omarchy-hyprland-workspace-layout-toggle`

### `omarchy-i18n` (1)

- [ ] `omarchy-i18n`

### `omarchy-icons` (9)

- [ ] `omarchy-icons-current`
- [ ] `omarchy-icons-extras`
- [ ] `omarchy-icons-install`
- [ ] `omarchy-icons-list`
- [ ] `omarchy-icons-preview`
- [ ] `omarchy-icons-remove`
- [ ] `omarchy-icons-set`
- [ ] `omarchy-icons-switcher`
- [ ] `omarchy-icons-update`

### `omarchy-input` (1)

- [ ] `omarchy-input-method`

### `omarchy-install` (52)

- [ ] `omarchy-install-ai-chatgpt`
- [ ] `omarchy-install-ai-claude`
- [ ] `omarchy-install-ai-cli`
- [ ] `omarchy-install-ai-herdr`
- [ ] `omarchy-install-ai-hermes`
- [ ] `omarchy-install-ai-openclaw`
- [ ] `omarchy-install-ai-t3-code`
- [ ] `omarchy-install-and-launch`
- [ ] `omarchy-install-app`
- [ ] `omarchy-install-browser`
- [ ] `omarchy-install-browser-extensions`
- [ ] `omarchy-install-camera`
- [ ] `omarchy-install-chromium-claude`
- [ ] `omarchy-install-chromium-copy-url`
- [ ] `omarchy-install-chromium-system-title-bar`
- [ ] `omarchy-install-chromium-ytdlp`
- [ ] `omarchy-install-cli-basecamp`
- [ ] `omarchy-install-cli-hey`
- [ ] `omarchy-install-dev-env`
- [ ] `omarchy-install-dictation-hex`
- [ ] `omarchy-install-dictation-superwhisper`
- [ ] `omarchy-install-dictation-voxtype`
- [ ] `omarchy-install-docker-dbs`
- [ ] `omarchy-install-editor-emacs`
- [ ] `omarchy-install-editor-helix`
- [ ] `omarchy-install-editor-vscode`
- [ ] `omarchy-install-editor-zed`
- [ ] `omarchy-install-font`
- [ ] `omarchy-install-gaming-battlenet`
- [ ] `omarchy-install-gaming-geforce-now`
- [ ] `omarchy-install-gaming-gpu-lib32`
- [ ] `omarchy-install-gaming-heroic`
- [ ] `omarchy-install-gaming-lutris`
- [ ] `omarchy-install-gaming-retroarch`
- [ ] `omarchy-install-gaming-steam`
- [ ] `omarchy-install-gaming-tools`
- [ ] `omarchy-install-gaming-xbox-cloud`
- [ ] `omarchy-install-gaming-xbox-controllers`
- [ ] `omarchy-install-hermes-cli`
- [ ] `omarchy-install-openclaw-cli`
- [ ] `omarchy-install-preinstalls`
- [ ] `omarchy-install-service-1password`
- [ ] `omarchy-install-service-dropbox`
- [ ] `omarchy-install-service-microsoft`
- [ ] `omarchy-install-service-nordvpn`
- [ ] `omarchy-install-service-once`
- [ ] `omarchy-install-service-signal`
- [ ] `omarchy-install-service-sunshine`
- [ ] `omarchy-install-service-tailscale`
- [ ] `omarchy-install-t3code-app`
- [ ] `omarchy-install-terminal`
- [ ] `omarchy-install-video-decode`

### `omarchy-installed` (2)

- [ ] `omarchy-installed-service-dropbox`
- [ ] `omarchy-installed-service-tailscale`

### `omarchy-kernel` (1)

- [ ] `omarchy-kernel`

### `omarchy-language` (1)

- [ ] `omarchy-language`

### `omarchy-launch` (27)

- [ ] `omarchy-launch-1password`
- [ ] `omarchy-launch-about`
- [ ] `omarchy-launch-battlenet`
- [ ] `omarchy-launch-browser`
- [ ] `omarchy-launch-browser-prewarm`
- [ ] `omarchy-launch-discord-community`
- [ ] `omarchy-launch-docker-tui`
- [ ] `omarchy-launch-editor`
- [ ] `omarchy-launch-files`
- [ ] `omarchy-launch-files-cwd`
- [ ] `omarchy-launch-floating-terminal-with-presentation`
- [ ] `omarchy-launch-manual`
- [ ] `omarchy-launch-nautilus`
- [ ] `omarchy-launch-nautilus-cwd`
- [ ] `omarchy-launch-openclaw`
- [ ] `omarchy-launch-or-focus`
- [ ] `omarchy-launch-or-focus-tui`
- [ ] `omarchy-launch-or-focus-webapp`
- [ ] `omarchy-launch-screensaver`
- [ ] `omarchy-launch-signal`
- [ ] `omarchy-launch-spotify`
- [ ] `omarchy-launch-terminal`
- [ ] `omarchy-launch-terminal-herdr`
- [ ] `omarchy-launch-terminal-tmux`
- [ ] `omarchy-launch-tui`
- [ ] `omarchy-launch-versions`
- [ ] `omarchy-launch-webapp`

### `omarchy-lifecycle` (1)

- [ ] `omarchy-lifecycle-dispatch`

### `omarchy-locale` (2)

- [ ] `omarchy-locale-generate`
- [ ] `omarchy-locale-session`

### `omarchy-menu` (15)

- [ ] `omarchy-menu`
- [ ] `omarchy-menu-clipboard`
- [ ] `omarchy-menu-emoji`
- [ ] `omarchy-menu-emoji-insert`
- [ ] `omarchy-menu-file`
- [ ] `omarchy-menu-herdr-keybindings`
- [ ] `omarchy-menu-images`
- [ ] `omarchy-menu-input`
- [ ] `omarchy-menu-keybindings`
- [ ] `omarchy-menu-plugin`
- [ ] `omarchy-menu-region-formats`
- [ ] `omarchy-menu-select`
- [ ] `omarchy-menu-share`
- [ ] `omarchy-menu-timezone`
- [ ] `omarchy-menu-tmux-keybindings`

### `omarchy-migrate` (2)

- [ ] `omarchy-migrate`
- [ ] `omarchy-migrate-notify`

### `omarchy-mise` (2)

- [ ] `omarchy-mise-default-tools`
- [ ] `omarchy-mise-install`

### `omarchy-models` (3)

- [ ] `omarchy-models`
- [ ] `omarchy-models-launchers`
- [ ] `omarchy-models-warmup`

### `omarchy-n1x` (1)

- [ ] `omarchy-n1x-probe`

### `omarchy-network` (9)

- [ ] `omarchy-network-band`
- [ ] `omarchy-network-captive-portal`
- [ ] `omarchy-network-ethernet`
- [ ] `omarchy-network-password`
- [ ] `omarchy-network-qr`
- [ ] `omarchy-network-speedtest`
- [ ] `omarchy-network-status`
- [ ] `omarchy-network-wifi`
- [ ] `omarchy-network-wifi-connected`

### `omarchy-notification` (5)

- [ ] `omarchy-notification-battery`
- [ ] `omarchy-notification-dismiss`
- [ ] `omarchy-notification-send`
- [ ] `omarchy-notification-time`
- [ ] `omarchy-notification-weather`

### `omarchy-openclaw` (1)

- [ ] `omarchy-openclaw-onboard`

### `omarchy-pkg` (11)

- [ ] `omarchy-pkg-add`
- [ ] `omarchy-pkg-add-curated`
- [ ] `omarchy-pkg-aur-accessible`
- [ ] `omarchy-pkg-aur-add`
- [ ] `omarchy-pkg-aur-install`
- [ ] `omarchy-pkg-defaults`
- [ ] `omarchy-pkg-drop`
- [ ] `omarchy-pkg-install`
- [ ] `omarchy-pkg-missing`
- [ ] `omarchy-pkg-present`
- [ ] `omarchy-pkg-remove`

### `omarchy-plugin` (9)

- [ ] `omarchy-plugin-add`
- [ ] `omarchy-plugin-catalog`
- [ ] `omarchy-plugin-clone`
- [ ] `omarchy-plugin-disable`
- [ ] `omarchy-plugin-enable`
- [ ] `omarchy-plugin-list`
- [ ] `omarchy-plugin-remove`
- [ ] `omarchy-plugin-update`
- [ ] `omarchy-plugin-validate`

### `omarchy-power` (1)

- [ ] `omarchy-power-present`

### `omarchy-powerprofiles` (4)

- [ ] `omarchy-powerprofiles-floor`
- [ ] `omarchy-powerprofiles-init`
- [ ] `omarchy-powerprofiles-list`
- [ ] `omarchy-powerprofiles-set`

### `omarchy-provision` (5)

- [ ] `omarchy-provision-first-run`
- [ ] `omarchy-provision-hardware`
- [ ] `omarchy-provision-next-boot`
- [ ] `omarchy-provision-owner`
- [ ] `omarchy-provision-user`

### `omarchy-realtime` (1)

- [ ] `omarchy-realtime-repair`

### `omarchy-refresh` (12)

- [ ] `omarchy-refresh-applications`
- [ ] `omarchy-refresh-chromium`
- [ ] `omarchy-refresh-config`
- [ ] `omarchy-refresh-dock`
- [ ] `omarchy-refresh-herdr`
- [ ] `omarchy-refresh-herdr-app`
- [ ] `omarchy-refresh-hyprland`
- [ ] `omarchy-refresh-hyprsunset`
- [ ] `omarchy-refresh-limine`
- [ ] `omarchy-refresh-pacman`
- [ ] `omarchy-refresh-shell`
- [ ] `omarchy-refresh-tmux`

### `omarchy-region` (5)

- [ ] `omarchy-region`
- [ ] `omarchy-region-cn`
- [ ] `omarchy-region-formats`
- [ ] `omarchy-region-global`
- [ ] `omarchy-region-set`

### `omarchy-reinstall` (3)

- [ ] `omarchy-reinstall`
- [ ] `omarchy-reinstall-configs`
- [ ] `omarchy-reinstall-pkgs`

### `omarchy-reminder` (1)

- [ ] `omarchy-reminder`

### `omarchy-remove` (40)

- [ ] `omarchy-remove-ai-amp`
- [ ] `omarchy-remove-ai-antigravity`
- [ ] `omarchy-remove-ai-chatgpt`
- [ ] `omarchy-remove-ai-claude`
- [ ] `omarchy-remove-ai-cli`
- [ ] `omarchy-remove-ai-grok-bot`
- [ ] `omarchy-remove-ai-hermes`
- [ ] `omarchy-remove-ai-lm-studio`
- [ ] `omarchy-remove-ai-ollama`
- [ ] `omarchy-remove-ai-openclaw`
- [ ] `omarchy-remove-ai-perplexity`
- [ ] `omarchy-remove-ai-t3-code`
- [ ] `omarchy-remove-browser`
- [ ] `omarchy-remove-dev-env`
- [ ] `omarchy-remove-dictation-hex`
- [ ] `omarchy-remove-dictation-superwhisper`
- [ ] `omarchy-remove-dictation-voxtype`
- [ ] `omarchy-remove-gaming-battlenet`
- [ ] `omarchy-remove-gaming-geforce-now`
- [ ] `omarchy-remove-gaming-heroic`
- [ ] `omarchy-remove-gaming-lutris`
- [ ] `omarchy-remove-gaming-minecraft`
- [ ] `omarchy-remove-gaming-moonlight`
- [ ] `omarchy-remove-gaming-retroarch`
- [ ] `omarchy-remove-gaming-steam`
- [ ] `omarchy-remove-gaming-tools`
- [ ] `omarchy-remove-gaming-xbox-cloud`
- [ ] `omarchy-remove-gaming-xbox-controllers`
- [ ] `omarchy-remove-launcher-entry`
- [ ] `omarchy-remove-preinstalls`
- [ ] `omarchy-remove-security-fido2`
- [ ] `omarchy-remove-security-fingerprint`
- [ ] `omarchy-remove-security-sshd`
- [ ] `omarchy-remove-security-sudoless-docker`
- [ ] `omarchy-remove-service-1password`
- [ ] `omarchy-remove-service-dropbox`
- [ ] `omarchy-remove-service-microsoft`
- [ ] `omarchy-remove-service-ssh-agent`
- [ ] `omarchy-remove-service-sunshine`
- [ ] `omarchy-remove-service-tailscale`

### `omarchy-restart` (15)

- [ ] `omarchy-restart-app`
- [ ] `omarchy-restart-bluetooth`
- [ ] `omarchy-restart-browser`
- [ ] `omarchy-restart-btop`
- [ ] `omarchy-restart-gum`
- [ ] `omarchy-restart-helix`
- [ ] `omarchy-restart-herdr`
- [ ] `omarchy-restart-hyprsunset`
- [ ] `omarchy-restart-opencode`
- [ ] `omarchy-restart-shell`
- [ ] `omarchy-restart-terminal`
- [ ] `omarchy-restart-tmux`
- [ ] `omarchy-restart-trackpad`
- [ ] `omarchy-restart-wifi`
- [ ] `omarchy-restart-xcompose`

### `omarchy-rollcall` (1)

- [ ] `omarchy-rollcall`

### `omarchy-security` (1)

- [ ] `omarchy-security-functions`

### `omarchy-setup` (11)

- [ ] `omarchy-setup-git`
- [ ] `omarchy-setup-hostname`
- [ ] `omarchy-setup-input`
- [ ] `omarchy-setup-keyboard`
- [ ] `omarchy-setup-security-fido2`
- [ ] `omarchy-setup-security-fingerprint`
- [ ] `omarchy-setup-security-fingerprint-enroll`
- [ ] `omarchy-setup-security-passwordless-login`
- [ ] `omarchy-setup-security-ssh-agent`
- [ ] `omarchy-setup-security-sshd`
- [ ] `omarchy-setup-security-sudoless-docker`

### `omarchy-shell` (2)

- [ ] `omarchy-shell`
- [ ] `omarchy-shell-config`

### `omarchy-show` (2)

- [ ] `omarchy-show-done`
- [ ] `omarchy-show-logo`

### `omarchy-sleep` (1)

- [ ] `omarchy-sleep-disabled`

### `omarchy-snapshot` (1)

- [ ] `omarchy-snapshot`

### `omarchy-state` (1)

- [ ] `omarchy-state`

### `omarchy-sudo` (3)

- [ ] `omarchy-sudo-docker`
- [ ] `omarchy-sudo-keepalive`
- [ ] `omarchy-sudo-passwordless`

### `omarchy-system` (11)

- [ ] `omarchy-system`
- [ ] `omarchy-system-factory-reset`
- [ ] `omarchy-system-factory-reset-finish`
- [ ] `omarchy-system-lid-close`
- [ ] `omarchy-system-lock`
- [ ] `omarchy-system-login`
- [ ] `omarchy-system-login-recover`
- [ ] `omarchy-system-sleep-facetimehd`
- [ ] `omarchy-system-stats`
- [ ] `omarchy-system-wait-drm`
- [ ] `omarchy-system-wake`

### `omarchy-tailscale` (2)

- [ ] `omarchy-tailscale-receive`
- [ ] `omarchy-tailscale-send`

### `omarchy-theme` (51)

- [ ] `omarchy-theme-available`
- [ ] `omarchy-theme-bg-boot-intro`
- [ ] `omarchy-theme-bg-cache`
- [ ] `omarchy-theme-bg-current`
- [ ] `omarchy-theme-bg-generate`
- [ ] `omarchy-theme-bg-install`
- [ ] `omarchy-theme-bg-intro`
- [ ] `omarchy-theme-bg-next`
- [ ] `omarchy-theme-bg-set`
- [ ] `omarchy-theme-bg-switcher`
- [ ] `omarchy-theme-color`
- [ ] `omarchy-theme-colors-from-alacritty`
- [ ] `omarchy-theme-current`
- [ ] `omarchy-theme-default`
- [ ] `omarchy-theme-dir`
- [ ] `omarchy-theme-extras`
- [ ] `omarchy-theme-icon-palette`
- [ ] `omarchy-theme-install`
- [ ] `omarchy-theme-list`
- [ ] `omarchy-theme-osc`
- [ ] `omarchy-theme-refresh`
- [ ] `omarchy-theme-remove`
- [ ] `omarchy-theme-set`
- [ ] `omarchy-theme-set-browser`
- [ ] `omarchy-theme-set-browser-policy`
- [ ] `omarchy-theme-set-claude`
- [ ] `omarchy-theme-set-fcitx5`
- [ ] `omarchy-theme-set-foot`
- [ ] `omarchy-theme-set-glass`
- [ ] `omarchy-theme-set-gnome`
- [ ] `omarchy-theme-set-herdr-app`
- [ ] `omarchy-theme-set-herdr-machines`
- [ ] `omarchy-theme-set-hermes`
- [ ] `omarchy-theme-set-hunk`
- [ ] `omarchy-theme-set-icons`
- [ ] `omarchy-theme-set-keyboard`
- [ ] `omarchy-theme-set-keyboard-asus-rog`
- [ ] `omarchy-theme-set-keyboard-f16`
- [ ] `omarchy-theme-set-keyboard-razer`
- [ ] `omarchy-theme-set-obsidian`
- [ ] `omarchy-theme-set-pi`
- [ ] `omarchy-theme-set-qt`
- [ ] `omarchy-theme-set-splash`
- [ ] `omarchy-theme-set-splash-colors`
- [ ] `omarchy-theme-set-splash-icon`
- [ ] `omarchy-theme-set-t3code`
- [ ] `omarchy-theme-set-templates`
- [ ] `omarchy-theme-set-tmux`
- [ ] `omarchy-theme-set-vscode`
- [ ] `omarchy-theme-switcher`
- [ ] `omarchy-theme-update`

### `omarchy-toggle` (15)

- [ ] `omarchy-toggle`
- [ ] `omarchy-toggle-animations`
- [ ] `omarchy-toggle-bar`
- [ ] `omarchy-toggle-crash-capture`
- [ ] `omarchy-toggle-fullscreen-desktop`
- [ ] `omarchy-toggle-hybrid-gpu`
- [ ] `omarchy-toggle-idle`
- [ ] `omarchy-toggle-input-device`
- [ ] `omarchy-toggle-nightlight`
- [ ] `omarchy-toggle-notification-silencing`
- [ ] `omarchy-toggle-screensaver`
- [ ] `omarchy-toggle-suspend`
- [ ] `omarchy-toggle-theme-sync`
- [ ] `omarchy-toggle-touchpad`
- [ ] `omarchy-toggle-touchscreen`

### `omarchy-transcode` (2)

- [ ] `omarchy-transcode`
- [ ] `omarchy-transcode-ascii`

### `omarchy-tray` (1)

- [ ] `omarchy-tray-context-menu`

### `omarchy-tui` (3)

- [ ] `omarchy-tui-install`
- [ ] `omarchy-tui-remove`
- [ ] `omarchy-tui-remove-all`

### `omarchy-update` (25)

- [ ] `omarchy-update`
- [ ] `omarchy-update-analyze-logs`
- [ ] `omarchy-update-aur-pkgs`
- [ ] `omarchy-update-available`
- [ ] `omarchy-update-boot`
- [ ] `omarchy-update-boot-splash`
- [ ] `omarchy-update-confirm`
- [ ] `omarchy-update-dev`
- [ ] `omarchy-update-firmware`
- [ ] `omarchy-update-keyring`
- [ ] `omarchy-update-lock`
- [ ] `omarchy-update-mise`
- [ ] `omarchy-update-orphan-pkgs`
- [ ] `omarchy-update-pacman`
- [ ] `omarchy-update-pacman-guard`
- [ ] `omarchy-update-pkg-prune`
- [ ] `omarchy-update-qualcomm-device-trees`
- [ ] `omarchy-update-requires-free-space`
- [ ] `omarchy-update-restart`
- [ ] `omarchy-update-status`
- [ ] `omarchy-update-stay-awake`
- [ ] `omarchy-update-system-pkgs`
- [ ] `omarchy-update-system-pkgs-when-conflicted`
- [ ] `omarchy-update-time`
- [ ] `omarchy-update-user-notify`

### `omarchy-upgrade` (1)

- [ ] `omarchy-upgrade-to-quattro`

### `omarchy-version` (4)

- [ ] `omarchy-version`
- [ ] `omarchy-version-branch`
- [ ] `omarchy-version-channel`
- [ ] `omarchy-version-pkgs`

### `omarchy-voxtype` (2)

- [ ] `omarchy-voxtype-config`
- [ ] `omarchy-voxtype-model`

### `omarchy-weather` (3)

- [ ] `omarchy-weather-icon`
- [ ] `omarchy-weather-location`
- [ ] `omarchy-weather-status`

### `omarchy-webapp` (6)

- [ ] `omarchy-webapp-handler-hey`
- [ ] `omarchy-webapp-handler-zoom`
- [ ] `omarchy-webapp-install`
- [ ] `omarchy-webapp-remove`
- [ ] `omarchy-webapp-remove-all`
- [ ] `omarchy-webapp-window-class`

### `omarchy-windows` (2)

- [ ] `omarchy-windows-key`
- [ ] `omarchy-windows-vm`
