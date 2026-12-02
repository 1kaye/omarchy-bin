CC      := musl-gcc
CFLAGS  := -Os -flto -pipe \
           -ffunction-sections -fdata-sections \
           -fno-asynchronous-unwind-tables -fno-unwind-tables \
           -Wall -Wextra -Wshadow -Wstrict-prototypes -Isrc
LDFLAGS := -static -s -flto -Wl,--gc-sections
LDLIBS  := -lm

BINDIR    := $(HOME)/.local/bin
SRCDIR    := src
CUSTOMDIR := custom
HDRS      := $(wildcard $(SRCDIR)/*.h)

TOOLS := \
	full-width-toggle \
	omarchy \
	omarchy-apply-pacman \
	omarchy-audio-input-mute \
	omarchy-audio-input-set-default \
	omarchy-audio-mv7plus \
	omarchy-audio-output-set-default \
	omarchy-audio-output-sink \
	omarchy-audio-output-switch \
	omarchy-audio-output-volume \
	omarchy-audio-sink-availability \
	omarchy-audio-source-switch \
	omarchy-audio-tuning \
	omarchy-bar \
	omarchy-boot-backend \
	omarchy-brightness-display \
	omarchy-brightness-display-apple \
	omarchy-brightness-display-ddc \
	omarchy-brightness-keyboard-mute \
	omarchy-channel-current \
	omarchy-chromium-add-feature \
	omarchy-clipboard-capture \
	omarchy-clipboard-persist \
	omarchy-clipboard-sweep \
	omarchy-cmd-browser-handoff \
	omarchy-cmd-default-browser \
	omarchy-cmd-present \
	omarchy-crash-watch \
	omarchy-display-text-size \
	omarchy-dock \
	omarchy-drive-automount \
	omarchy-drive-unlock \
	omarchy-hook \
	omarchy-hook-install \
	omarchy-hw-aarch64-qualcomm \
	omarchy-hw-clamshell \
	omarchy-hw-display \
	omarchy-hw-external-monitors \
	omarchy-hw-laptop \
	omarchy-hw-laptop-closed \
	omarchy-hw-match \
	omarchy-hw-platform \
	omarchy-hw-touchpad \
	omarchy-hw-touchscreen \
	omarchy-hyprland-focus-app \
	omarchy-hyprland-monitor-clamshell \
	omarchy-hyprland-monitor-external-active \
	omarchy-hyprland-monitor-focused \
	omarchy-hyprland-monitor-focused-apple \
	omarchy-hyprland-monitor-identity \
	omarchy-hyprland-monitor-internal \
	omarchy-hyprland-monitor-internal-mirror \
	omarchy-hyprland-monitor-laptop \
	omarchy-hyprland-monitor-layout \
	omarchy-hyprland-monitor-modeless \
	omarchy-hyprland-monitor-persist \
	omarchy-hyprland-monitor-resolution \
	omarchy-hyprland-monitor-rotate \
	omarchy-hyprland-monitor-scaling \
	omarchy-hyprland-monitor-watch \
	omarchy-hyprland-reload-guard \
	omarchy-hyprland-session-locked \
	omarchy-hyprland-toggle \
	omarchy-hyprland-toggle-disabled \
	omarchy-hyprland-toggle-enabled \
	omarchy-hyprland-workspace-layout-current \
	omarchy-hyprland-workspace-layout-toggle \
	omarchy-i18n \
	omarchy-idle-screensaver \
	omarchy-install-camera \
	omarchy-install-chromium-copy-url \
	omarchy-install-chromium-ytdlp \
	omarchy-install-video-decode \
	omarchy-launch-browser \
	omarchy-launch-shell \
	omarchy-monitor-state \
	omarchy-notification-send \
	omarchy-notification-wait \
	omarchy-osd \
	omarchy-plugin-catalog \
	omarchy-refresh-applications \
	omarchy-refresh-chromium \
	omarchy-refresh-config \
	omarchy-refresh-dock \
	omarchy-refresh-herdr \
	omarchy-refresh-herdr-app \
	omarchy-refresh-hyprland \
	omarchy-refresh-hyprsunset \
	omarchy-refresh-limine \
	omarchy-refresh-pacman \
	omarchy-refresh-shell \
	omarchy-refresh-tmux \
	omarchy-region \
	omarchy-restart-app \
	omarchy-restart-audio \
	omarchy-restart-bluetooth \
	omarchy-restart-browser \
	omarchy-restart-btop \
	omarchy-restart-helix \
	omarchy-restart-herdr \
	omarchy-restart-hyprctl \
	omarchy-restart-hyprsunset \
	omarchy-restart-opencode \
	omarchy-restart-shell \
	omarchy-restart-terminal \
	omarchy-restart-tmux \
	omarchy-restart-trackpad \
	omarchy-restart-wifi \
	omarchy-restart-xcompose \
	omarchy-runs-browser \
	omarchy-runs-dropbox \
	omarchy-runs-tailscale \
	omarchy-shell \
	omarchy-system-lid-inhibit \
	omarchy-system-sleep-lock \
	omarchy-system-sleep-monitor \
	omarchy-toggle-enabled \
	omarchy-toggle-input-device \
	omarchy-update-pacman \
	omarchy-version-channel

BINS := $(addprefix $(BINDIR)/,$(TOOLS))

.PHONY: all clean $(TOOLS)

all: $(BINS)

$(TOOLS): %: $(BINDIR)/%

$(BINDIR):
	@mkdir -p "$@"

define COMPILE_BIN
	$(CC) $(CFLAGS) $< $(LDFLAGS) -o "$@.new" $(LDLIBS)
	@mv -f "$@.new" "$@"
endef

$(BINDIR)/%: $(SRCDIR)/%.c $(HDRS) | $(BINDIR)
	$(COMPILE_BIN)

$(BINDIR)/%: $(CUSTOMDIR)/%.c $(HDRS) | $(BINDIR)
	$(COMPILE_BIN)

clean:
	rm -f $(BINS)
