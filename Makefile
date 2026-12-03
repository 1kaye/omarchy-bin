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
	omarchy-audio-output-sink \
	omarchy-audio-output-volume \
	omarchy-brightness-display \
	omarchy-brightness-display-ddc \
	omarchy-clipboard-capture \
	omarchy-clipboard-persist \
	omarchy-clipboard-sweep \
	omarchy-crash-watch \
	omarchy-drive-automount \
	omarchy-hw-clamshell \
	omarchy-hw-display \
	omarchy-hw-external-monitors \
	omarchy-hw-laptop \
	omarchy-hw-laptop-closed \
	omarchy-hyprland-monitor-clamshell \
	omarchy-hyprland-monitor-external-active \
	omarchy-hyprland-monitor-focused \
	omarchy-hyprland-monitor-identity \
	omarchy-hyprland-monitor-internal \
	omarchy-hyprland-monitor-internal-mirror \
	omarchy-hyprland-monitor-laptop \
	omarchy-hyprland-monitor-modeless \
	omarchy-hyprland-monitor-watch \
	omarchy-hyprland-reload-guard \
	omarchy-hyprland-toggle \
	omarchy-hyprland-workspace-layout-toggle \
	omarchy-i18n \
	omarchy-idle-screensaver \
	omarchy-launch-shell \
	omarchy-notification-send \
	omarchy-notification-wait \
	omarchy-osd \
	omarchy-restart-hyprctl \
	omarchy-shell \
	omarchy-system-lid-inhibit \
	omarchy-system-sleep-lock \
	omarchy-system-sleep-monitor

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
