#include "common.h"

int main(int argc, char **argv) {
  const char *output = (argc >= 2) ? argv[1] : "";
  const char *scale = (argc >= 3) ? argv[2] : "";
  const char *mode_in = (argc >= 4) ? argv[3] : "";
  const char *pos_in = (argc >= 5) ? argv[4] : "";
  const char *tr_in = (argc >= 6) ? argv[5] : "";

  if (!output[0] || !scale[0]) {
    fprintf(stderr,
            "Usage: omarchy-hyprland-monitor-persist OUTPUT SCALE [MODE] [POSITION] [TRANSFORM]\n");
    return 1;
  }

  if (!valid_connector(output) || !valid_float_str(scale) ||
      (mode_in[0] && !valid_mode_str(mode_in)) ||
      (pos_in[0] && !valid_xy_str(pos_in)) ||
      (tr_in[0] && (strlen(tr_in) != 1 || tr_in[0] < '0' || tr_in[0] > '7'))) {
    fprintf(stderr, "Refusing to save an unsafe monitor setting\n");
    return 1;
  }

  const char *sh = getenv("XDG_STATE_HOME");
  char dir[512], settings[600], tmp_path[640];
  if (sh && sh[0]) {
    snprintf(dir, sizeof(dir), "%.450s/omarchy/monitors", sh);
  } else {
    snprintf(dir, sizeof(dir), "%.450s/.local/state/omarchy/monitors", get_home());
  }
  snprintf(settings, sizeof(settings), "%s/settings", dir);
  snprintf(tmp_path, sizeof(tmp_path), "%s/settings.XXXXXX", dir);

  char identity[256] = "";
  char *id_argv[] = {"omarchy-hyprland-monitor-identity", (char *)output, NULL};
  run_cmd_capture(id_argv, identity, sizeof(identity));

  mkdir_p(dir);

  char mode[128], position[128], transform[16];
  snprintf(mode, sizeof(mode), "%s", mode_in);
  snprintf(position, sizeof(position), "%s", pos_in);
  snprintf(transform, sizeof(transform), "%s", tr_in);

  int tfd = mkstemp(tmp_path);
  if (tfd < 0) return 1;
  FILE *out_fp = fdopen(tfd, "w");
  if (!out_fp) {
    close(tfd);
    unlink(tmp_path);
    return 1;
  }

  FILE *in_fp = fopen(settings, "r");
  if (in_fp) {
    char line[1024];
    while (fgets(line, sizeof(line), in_fp)) {
      char copy[1024];
      snprintf(copy, sizeof(copy), "%s", line);
      size_t l = strlen(copy);
      while (l > 0 && (copy[l - 1] == '\n' || copy[l - 1] == '\r')) copy[--l] = '\0';

      char *cols[16];
      int ncols = 0;
      char *p = copy;
      while (ncols < 16) {
        cols[ncols++] = p;
        char *tab = strchr(p, '\t');
        if (!tab) break;
        *tab = '\0';
        p = tab + 1;
      }

      if (ncols > 0 && strcmp(cols[ncols - 1], identity) == 0) {
        if (!mode[0] && ncols >= 1) snprintf(mode, sizeof(mode), "%s", cols[0]);
        if (!position[0] && ncols >= 2) snprintf(position, sizeof(position), "%s", cols[1]);
        if (!transform[0] && ncols > 4) snprintf(transform, sizeof(transform), "%s", cols[3]);
        continue;
      }
      fputs(line, out_fp);
    }
    fclose(in_fp);
  }

  fprintf(out_fp, "%s\t%s\t%s\t%s\t%s\n", mode, position, scale, transform, identity);
  fclose(out_fp);
  rename(tmp_path, settings);

  char *ev[] = {"hyprctl", "eval",
                "if o.monitor_settings and o.monitor_settings.update_gdk_scale then o.monitor_settings.update_gdk_scale() end",
                NULL};
  run_cmd_capture(ev, NULL, 0);
  return 0;
}
