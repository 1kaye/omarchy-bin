#include "common.h"

static void usage(FILE *fp) {
  fprintf(fp, "Usage: omarchy-hyprland-monitor-rotate [--monitor NAME] [0|90|180|270]\n");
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

  int old_transform = mons[mi].transform;
  if (idx >= argc || !argv[idx][0]) {
    if (old_transform < 4) printf("%d\n", old_transform * 90);
    else printf("flipped\n");
    return 0;
  }
  if (strcmp(argv[idx], "-h") == 0 || strcmp(argv[idx], "--help") == 0) {
    usage(stdout);
    return 0;
  }

  int transform = -1;
  if (strcmp(argv[idx], "0") == 0) transform = 0;
  else if (strcmp(argv[idx], "90") == 0) transform = 1;
  else if (strcmp(argv[idx], "180") == 0) transform = 2;
  else if (strcmp(argv[idx], "270") == 0) transform = 3;
  else {
    usage(stderr);
    return 1;
  }

  if (!valid_connector(mons[mi].name)) {
    fprintf(stderr, "Refusing unsafe monitor name\n");
    return 1;
  }

  char tr_str[8], mode[96], old_size[64], new_size[64];
  snprintf(tr_str, sizeof(tr_str), "%d", transform);
  snprintf(mode, sizeof(mode), "%dx%d@%s", mons[mi].width, mons[mi].height,
           mons[mi].refreshRateStr);
  snprintf(old_size, sizeof(old_size), "%dx%d", mons[mi].width, mons[mi].height);
  if ((old_transform % 2) != (transform % 2)) {
    snprintf(new_size, sizeof(new_size), "%dx%d", mons[mi].height, mons[mi].width);
  } else {
    snprintf(new_size, sizeof(new_size), "%dx%d", mons[mi].width, mons[mi].height);
  }

  char *p_argv[] = {"omarchy-hyprland-monitor-persist", mons[mi].name, mons[mi].scale,
                    "", "", tr_str, NULL};
  run_cmd_capture(p_argv, NULL, 0);

  int others = 0;
  for (int i = 0; i < nm; i++) {
    if (i != mi) others++;
  }

  if (others > 0) {
    char *l_argv[] = {"omarchy-hyprland-monitor-layout", "--resized", mons[mi].name,
                      old_size, mons[mi].scale, new_size, mons[mi].scale, mode, tr_str, NULL};
    run_cmd_capture(l_argv, NULL, 0);
  } else {
    char expr[512];
    snprintf(expr, sizeof(expr),
             "hl.monitor({ output = \"%s\", mode = \"%s\", position = \"auto\", scale = %s, transform = %d })",
             mons[mi].name, mode, mons[mi].scale, transform);
    char *ev[] = {"hyprctl", "eval", expr, NULL};
    run_cmd_capture(ev, NULL, 0);
  }
  return 0;
}
