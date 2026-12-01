#include "common.h"

static void usage(FILE *fp) {
  fprintf(fp, "Usage: omarchy-hyprland-monitor-resolution [--monitor NAME] [WIDTHxHEIGHT[@RATE]]\n");
}

int main(int argc, char **argv) {
  const char *monitor_name = NULL;
  int idx = 1;
  if (idx < argc && strcmp(argv[idx], "--monitor") == 0) {
    if (idx + 1 >= argc || !argv[idx + 1][0]) {
      usage(stderr);
      return 1;
    }
    monitor_name = argv[idx + 1];
    idx += 2;
  }

  HyprMonitor mons[MAX_MONITORS];
  int nm = hypr_get_monitors(false, mons, MAX_MONITORS);
  int mi = -1;
  for (int i = 0; i < nm; i++) {
    if (monitor_name ? (strcmp(mons[i].name, monitor_name) == 0) : mons[i].focused) {
      mi = i;
      break;
    }
  }
  if (mi < 0) {
    fprintf(stderr, "No such monitor: %s\n", monitor_name ? monitor_name : "focused");
    return 1;
  }

  if (idx >= argc || !argv[idx][0]) {
    printf("%dx%d\n", mons[mi].width, mons[mi].height);
    return 0;
  }
  if (strcmp(argv[idx], "-h") == 0 || strcmp(argv[idx], "--help") == 0) {
    usage(stdout);
    return 0;
  }

  const char *req = argv[idx];
  if (!valid_mode_str(req)) {
    usage(stderr);
    return 1;
  }

  char size[64];
  const char *at = strchr(req, '@');
  double req_rate = -1.0;
  if (at) {
    size_t slen = (size_t)(at - req);
    if (slen >= sizeof(size)) return 1;
    memcpy(size, req, slen);
    size[slen] = '\0';
    if (!valid_float_str(at + 1)) {
      usage(stderr);
      return 1;
    }
    req_rate = strtod(at + 1, NULL);
  } else {
    snprintf(size, sizeof(size), "%s", req);
  }

  if (!valid_connector(mons[mi].name)) {
    fprintf(stderr, "Refusing unsafe monitor name\n");
    return 1;
  }

  double best_rate = -1.0;
  for (int i = 0; i < mons[mi].availableModeCount; i++) {
    const char *m = mons[mi].availableModes[i];
    const char *mat = strchr(m, '@');
    if (!mat) continue;
    size_t mslen = (size_t)(mat - m);
    if (mslen != strlen(size) || strncmp(m, size, mslen) != 0) continue;
    const char *hz = strstr(mat + 1, "Hz");
    if (!hz || hz[2] != '\0') continue;
    double mr = strtod(mat + 1, NULL);
    if (req_rate >= 0.0 && fabs(mr - req_rate) >= 0.01) continue;
    if (mr > best_rate) best_rate = mr;
  }

  if (best_rate < 0.0) {
    fprintf(stderr, "%s does not support %s\n", mons[mi].name, req);
    return 1;
  }

  double rounded_rate = floor(best_rate * 100.0 + 0.5) / 100.0;
  char mode[96];
  snprintf(mode, sizeof(mode), "%s@%g", size, rounded_rate);

  int new_w = atoi(size);
  const char *xptr = strchr(size, 'x');
  int new_h = xptr ? atoi(xptr + 1) : 0;

  char new_scale[64];
  format_clean_scale(mons[mi].scaleVal, new_w, new_h, new_scale, sizeof(new_scale));

  char *p_argv[] = {"omarchy-hyprland-monitor-persist", mons[mi].name, new_scale, mode, NULL};
  run_cmd_capture(p_argv, NULL, 0);

  int others = 0;
  for (int i = 0; i < nm; i++) {
    if (i != mi) others++;
  }

  if (others > 0) {
    char old_size[64];
    snprintf(old_size, sizeof(old_size), "%dx%d", mons[mi].width, mons[mi].height);
    char *l_argv[] = {"omarchy-hyprland-monitor-layout", "--resized", mons[mi].name,
                      old_size, mons[mi].scale, size, new_scale, mode, NULL};
    run_cmd_capture(l_argv, NULL, 0);
  } else {
    char expr[512];
    snprintf(expr, sizeof(expr),
             "hl.monitor({ output = \"%s\", mode = \"%s\", position = \"auto\", scale = %s })",
             mons[mi].name, mode, new_scale);
    char *ev[] = {"hyprctl", "eval", expr, NULL};
    run_cmd_capture(ev, NULL, 0);
  }

  return 0;
}
