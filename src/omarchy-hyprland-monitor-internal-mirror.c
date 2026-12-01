#include "common.h"

static bool external_active(void) {
  char *argv[] = {"omarchy-hyprland-monitor-external-active", NULL};
  return run_cmd_capture(argv, NULL, 0) == 0;
}

int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr, "Usage: omarchy-hyprland-monitor-internal-mirror {on|off|toggle|recover}\n");
    return 1;
  }
  const char *sub = argv[1];
  const char *toggle = "internal-monitor-mirror";
  const char *disable_toggle = "internal-monitor-disable";

  char flag_file[640], flag_dir[640];
  snprintf(flag_dir, sizeof(flag_dir), "%s/.local/state/omarchy/toggles/hypr", get_home());
  toggle_flag_path(toggle, flag_file, sizeof(flag_file));

  if (strcmp(sub, "recover") == 0) {
    if (!external_active() && file_exists(flag_file)) {
      char *t_off[] = {"omarchy-hyprland-toggle", (char *)toggle, "off", NULL};
      run_cmd_capture(t_off, NULL, 0);
    }
    return 0;
  }

  bool is_toggle = (strcmp(sub, "toggle") == 0);
  bool want_off = (strcmp(sub, "off") == 0) || (is_toggle && file_exists(flag_file));
  bool want_on = (strcmp(sub, "on") == 0) || (is_toggle && !file_exists(flag_file));

  if (want_off) {
    if (file_exists(flag_file)) {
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

    char *d_off[] = {"omarchy-hyprland-toggle", (char *)disable_toggle, "off", NULL};
    run_cmd_capture(d_off, NULL, 0);

    if (!file_exists(flag_file)) {
      mkdir_p(flag_dir);
      FILE *fp = fopen(flag_file, "w");
      if (fp) {
        for (int i = 0; i < ext_count; i++) {
          fprintf(fp,
                  "hl.monitor({ output = \"%s\", mode = \"preferred\", "
                  "position = \"auto\", scale = 1, mirror = \"%s\" })\n",
                  externals[i], internal);
        }
        fclose(fp);
      }
      char *r[] = {"omarchy-restart-hyprctl", NULL};
      run_cmd_capture(r, NULL, 0);
    }
    return 0;
  }

  fprintf(stderr, "Usage: omarchy-hyprland-monitor-internal-mirror {on|off|toggle|recover}\n");
  return 1;
}
