CC      := musl-gcc
CFLAGS  := -Os -flto -pipe \
           -ffunction-sections -fdata-sections \
           -fno-asynchronous-unwind-tables -fno-unwind-tables \
           -Wall -Wextra -Wshadow -Wstrict-prototypes -Isrc
LDFLAGS := -static -s -flto -Wl,--gc-sections
LDLIBS  := -lm

BINDIR  := $(HOME)/.local/bin
SRCDIR  := src

TOOLS := \
	full-width-toggle \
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
	omarchy-brightness-display \
	omarchy-brightness-display-apple \
	omarchy-brightness-display-ddc \
	omarchy-brightness-keyboard-mute \
	omarchy-cmd-present \
	omarchy-crash-watch \
	omarchy-display-text-size \
	omarchy-drive-automount \
	omarchy-drive-unlock \
	omarchy-hw-clamshell \
	omarchy-hw-display \
	omarchy-hw-external-monitors \
	omarchy-hw-laptop \
	omarchy-hw-laptop-closed \
	omarchy-hw-match \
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
	omarchy-hyprland-toggle \
	omarchy-hyprland-toggle-disabled \
	omarchy-hyprland-toggle-enabled \
	omarchy-hyprland-workspace-layout-current \
	omarchy-hyprland-workspace-layout-toggle \
	omarchy-idle-screensaver \
	omarchy-launch-shell \
	omarchy-monitor-state \
	omarchy-notification-wait \
	omarchy-osd \
	omarchy-restart-audio \
	omarchy-restart-hyprctl \
	omarchy-system-lid-inhibit \
	omarchy-system-sleep-lock \
	omarchy-system-sleep-monitor \
	omarchy-toggle-enabled

BINS := $(addprefix $(BINDIR)/,$(TOOLS))

.PHONY: all clean $(TOOLS)

all: $(BINS)

$(TOOLS): %: $(BINDIR)/%

$(BINDIR):
	@mkdir -p "$@"

$(BINDIR)/%: $(SRCDIR)/%.c $(SRCDIR)/common.h | $(BINDIR)
	$(CC) $(CFLAGS) $< $(LDFLAGS) -o "$@.new" $(LDLIBS)
	@mv -f "$@.new" "$@"

clean:
	rm -f $(BINS)
