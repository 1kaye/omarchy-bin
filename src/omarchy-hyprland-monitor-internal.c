#include "common.h"

static void wake_dpms(void) {
  char *argv[] = {"hyprctl", "dispatch", "hl.dsp.dpms({ action = \"enable\" })", NULL};
  run_cmd_capture(argv, NULL, 0);
}

static bool external_active(void) {
  char *argv[] = {"omarchy-hyprland-monitor-external-active", NULL};
  return run_cmd_capture(argv, NULL, 0) == 0;
}

int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr, "Usage: omarchy-hyprland-monitor-internal {on|off|toggle|recover}\n");
    return 1;
  }
  const char *sub = argv[1];
  const char *toggle = "internal-monitor-disable";
  const char *mirror = "internal-monitor-mirror";

  char flag_file[640], mirror_file[640], flag_dir[640];
  snprintf(flag_dir, sizeof(flag_dir), "%s/.local/state/omarchy/toggles/hypr", get_home());
  toggle_flag_path(toggle, flag_file, sizeof(flag_file));
  toggle_flag_path(mirror, mirror_file, sizeof(mirror_file));

  if (strcmp(sub, "recover") == 0) {
    if (external_active()) return 0;
    if (!file_exists(flag_file)) return 0;
    char *t_off[] = {"omarchy-hyprland-toggle", (char *)toggle, "off", NULL};
    run_cmd_capture(t_off, NULL, 0);
    wake_dpms();
    return 0;
  }

  bool is_toggle = (strcmp(sub, "toggle") == 0);
  bool want_on = (strcmp(sub, "on") == 0) || (is_toggle && file_exists(flag_file));
  bool want_off = (strcmp(sub, "off") == 0) || (is_toggle && !file_exists(flag_file));

  if (want_on) {
    if (file_exists(flag_file)) {
      char *t_off[] = {"omarchy-hyprland-toggle", (char *)toggle, "off", NULL};
      run_cmd_capture(t_off, NULL, 0);
      notify_i18n("monitor.laptopEnabled");
    }
    wake_dpms();
    return 0;
  }

  if (want_off) {
    char internal[128] = "";
    char *get_lap[] = {"omarchy-hyprland-monitor-laptop", NULL};
    run_cmd_capture(get_lap, internal, sizeof(internal));
    if (!internal[0]) {
      notify_i18n("monitor.noLaptopDisplay");
      return 1;
    }
    if (!valid_connector(internal)) {
      notify_i18n("monitor.unsafeName");
      return 1;
    }
    if (!external_active()) {
      notify_i18n("monitor.onlyDisplay");
      return 1;
    }
    if (!file_exists(flag_file) && !file_exists(mirror_file)) {
      /* [OMARCHY-CUSTOM-KEEP: internal-disable-atomic-write]
       * Write generated Lua to a hidden temp file (mkstemp + fsync + rename)
       * so Hyprland's config watcher never reads a 0-byte or half-written file. */
      mkdir_p(flag_dir);
      char tmp_file[700];
      snprintf(tmp_file, sizeof(tmp_file), "%s/.internal-monitor-disable.tmp.XXXXXX", flag_dir);
      int fd = mkstemp(tmp_file);
      if (fd >= 0) {
        FILE *fp = fdopen(fd, "w");
        if (fp) {
          fprintf(fp, "hl.monitor({ output = \"%s\", disabled = true })\n", internal);
          fflush(fp);
          fsync(fileno(fp));
          fclose(fp);
          chmod(tmp_file, 0644);
          rename(tmp_file, flag_file);
        } else {
          close(fd);
          unlink(tmp_file);
        }
      }
      notify_i18n("monitor.laptopDisabled");
      char *r[] = {"omarchy-restart-hyprctl", NULL};
      run_cmd_capture(r, NULL, 0);
    }
    return 0;
  }

  fprintf(stderr, "Usage: omarchy-hyprland-monitor-internal {on|off|toggle|recover}\n");
  return 1;
}
