CC      := musl-gcc
CFLAGS  := -static -Os -s -Wall -Wextra -Isrc
LDFLAGS := -lm
BINDIR  := $(HOME)/.local/bin
SRCDIR  := src

TOOLS := \
	omarchy-brightness-display \
	omarchy-brightness-display-apple \
	omarchy-brightness-display-ddc \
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
	omarchy-idle-screensaver \
	omarchy-launch-shell \
	omarchy-monitor-state \
	omarchy-notification-wait \
	omarchy-osd \
	omarchy-restart-hyprctl \
	omarchy-system-lid-inhibit \
	omarchy-system-sleep-lock \
	omarchy-system-sleep-monitor \
	omarchy-toggle-enabled

.PHONY: all clean $(TOOLS)

all: $(TOOLS)

$(TOOLS): %: $(SRCDIR)/%.c $(SRCDIR)/common.h
	@mkdir -p "$(BINDIR)"
	$(CC) $(CFLAGS) $< -o "$(BINDIR)/$@.new" $(LDFLAGS)
	@mv -f "$(BINDIR)/$@.new" "$(BINDIR)/$@"

clean:
	rm -f $(addprefix $(BINDIR)/,$(TOOLS))
