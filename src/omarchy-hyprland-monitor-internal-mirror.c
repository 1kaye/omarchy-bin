#include "common.h"

static bool external_active(void) {
  char *argv[] = {"omarchy-hyprland-monitor-external-active", NULL};
  return run_cmd_capture(argv, NULL, 0) == 0;
}

static bool file_nonempty(const char *path) {
  struct stat st;
  return stat(path, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0;
}

/* [OMARCHY-CUSTOM-KEEP: mirror-dismiss-popups-before-reload]
 * Upstream quickshell (Qt6 QWaylandWindow::setGeometry) can segfault when a
 * mapped XDG popup/panel (such as omarchy.monitor) is mid-configure while an
 * external output is torn down into mirror mode, which in turn can trigger a
 * cascading Hyprland abort in titlebars.so during CLayerSurface::onUnmap.
 * Dismiss open shell popups and wait out PopupCard's 120ms close animation
 * before reloading Hyprland to switch monitor mirror state. */
static void dismiss_popups_before_reload(void) {
  char *m[] = {"omarchy-shell", "-q", "omarchy.monitor", "close", NULL};
  char *menu[] = {"omarchy-shell", "-q", "omarchy.menu", "close", NULL};
  run_cmd_alloc(m, 1000, false, NULL);
  run_cmd_alloc(menu, 1000, false, NULL);
  usleep(250000);
}

int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr, "Usage: omarchy-hyprland-monitor-internal-mirror {on|off|toggle|recover}\n");
    return 1;
  }
  const char *sub = argv[1];
  const char *toggle = "internal-monitor-mirror";
  const char *disable_toggle = "internal-monitor-disable";

  char flag_file[640], disable_file[640], flag_dir[640];
  snprintf(flag_dir, sizeof(flag_dir), "%s/.local/state/omarchy/toggles/hypr", get_home());
  toggle_flag_path(toggle, flag_file, sizeof(flag_file));
  toggle_flag_path(disable_toggle, disable_file, sizeof(disable_file));

  if (strcmp(sub, "recover") == 0) {
    if (!external_active() && file_exists(flag_file)) {
      char *t_off[] = {"omarchy-hyprland-toggle", (char *)toggle, "off", NULL};
      run_cmd_capture(t_off, NULL, 0);
    }
    return 0;
  }

  bool is_toggle = (strcmp(sub, "toggle") == 0);
  bool want_off = (strcmp(sub, "off") == 0) || (is_toggle && file_nonempty(flag_file));
  bool want_on = (strcmp(sub, "on") == 0) || (is_toggle && !file_nonempty(flag_file));

  if (want_off) {
    if (file_exists(flag_file)) {
      HyprMonitor mons[MAX_MONITORS];
      int nm = hypr_get_monitors(false, mons, MAX_MONITORS);
      char mirrored[MAX_MONITORS][128];
      int mcount = 0;
      for (int i = 0; i < nm; i++) {
        if (mons[i].mirrorOf[0] && strcmp(mons[i].mirrorOf, "none") != 0 &&
            valid_connector(mons[i].name)) {
          snprintf(mirrored[mcount++], sizeof(mirrored[0]), "%.127s", mons[i].name);
        }
      }

      dismiss_popups_before_reload();

      /* [OMARCHY-CUSTOM-KEEP: extend-reset-mirrored-wl-output]
       * Work around a Hyprland bug where un-mirroring via config reload restores
       * the monitor in hyprctl without re-advertising its wl_output global,
       * leaving the external display black with zero layer surfaces (no wallpaper,
       * bar, or dock). Disabling the mirrored output briefly before reloading
       * forces a clean onConnect and fresh wl_output on reload. */
      if (mcount > 0) {
        char expr[2048];
        size_t pos = 0;
        expr[0] = '\0';
        for (int i = 0; i < mcount; i++) {
          pos += (size_t)snprintf(expr + pos, sizeof(expr) - pos,
                                  "hl.monitor({ output = \"%s\", disabled = true }) ",
                                  mirrored[i]);
        }
        char *ev[] = {"hyprctl", "eval", expr, NULL};
        run_cmd_capture(ev, NULL, 0);
        usleep(150000);
      }

      char *t_off[] = {"omarchy-hyprland-toggle", (char *)toggle, "off", NULL};
      run_cmd_capture(t_off, NULL, 0);
    }
    return 0;
  }

  if (want_on) {
    HyprMonitor mons[MAX_MONITORS];
    int nm = hypr_get_monitors(false, mons, MAX_MONITORS);
    char externals[MAX_MONITORS][128];
    int ext_count = 0;
    for (int i = 0; i < nm; i++) {
      if (!is_internal_prefix(mons[i].name)) {
        snprintf(externals[ext_count++], sizeof(externals[0]), "%.127s", mons[i].name);
      }
    }
    if (ext_count == 0) {
      notify_i18n("monitor.noExternalForMirror");
      return 1;
    }

    char internal[128] = "";
    char *get_lap[] = {"omarchy-hyprland-monitor-laptop", NULL};
    run_cmd_capture(get_lap, internal, sizeof(internal));
    if (!internal[0]) {
      notify_i18n("monitor.noLaptopToMirror");
      return 1;
    }
    if (!valid_connector(internal)) {
      notify_i18n("monitor.unsafeName");
      return 1;
    }
    for (int i = 0; i < ext_count; i++) {
      if (!valid_connector(externals[i])) {
        notify_i18n("monitor.unsafeName");
        return 1;
      }
    }

    /* [OMARCHY-CUSTOM-KEEP: mirror-atomic-write-single-reload]
     * Remove disable flag without triggering a premature back-to-back reload,
     * check file_nonempty() (st_size > 0), and write the generated .lua via a
     * hidden temp file (mkstemp + fsync + rename) so Hyprland's config watcher
     * never reads a 0-byte or half-written file. */
    bool had_disable = file_exists(disable_file);
    if (had_disable) unlink(disable_file);

    if (!file_nonempty(flag_file)) {
      mkdir_p(flag_dir);
      /* Write to a hidden temp file (not *.lua) and rename atomically so
       * Hyprland's config watcher never reads a 0-byte or half-written file. */
      char tmp_file[700];
      snprintf(tmp_file, sizeof(tmp_file), "%s/.internal-monitor-mirror.tmp.XXXXXX", flag_dir);
      int fd = mkstemp(tmp_file);
      if (fd < 0) return 1;
      FILE *fp = fdopen(fd, "w");
      if (!fp) {
        close(fd);
        unlink(tmp_file);
        return 1;
      }
      for (int i = 0; i < ext_count; i++) {
        fprintf(fp,
                "hl.monitor({ output = \"%s\", mode = \"preferred\", "
                "position = \"auto\", scale = 1, mirror = \"%s\" })\n",
                externals[i], internal);
      }
      fflush(fp);
      fsync(fileno(fp));
      fclose(fp);
      chmod(tmp_file, 0644);
      if (rename(tmp_file, flag_file) != 0) {
        unlink(tmp_file);
        return 1;
      }

      dismiss_popups_before_reload();
      char *r[] = {"omarchy-restart-hyprctl", NULL};
      run_cmd_capture(r, NULL, 0);
    } else if (had_disable) {
      dismiss_popups_before_reload();
      char *r[] = {"omarchy-restart-hyprctl", NULL};
      run_cmd_capture(r, NULL, 0);
    }
    return 0;
  }

  fprintf(stderr, "Usage: omarchy-hyprland-monitor-internal-mirror {on|off|toggle|recover}\n");
  return 1;
}
