#include "common.h"
#include <time.h>

static const double PRESETS[] = {1.0, 1.25, 1.6, 2.0, 3.0, 4.0};
static const char *PRESET_LABELS[] = {"1", "1.25", "1.6", "2", "3", "4"};

static void usage(FILE *fp) {
  fprintf(fp, "Usage: omarchy-hyprland-monitor-scaling [--monitor NAME] [up|down|SCALE]\n");
}

static void read_proc_cmdline(pid_t pid, char *out, size_t out_sz) {
  out[0] = '\0';
  if (pid <= 0) return;
  char path[64];
  snprintf(path, sizeof(path), "/proc/%d/cmdline", (int)pid);
  int fd = open(path, O_RDONLY);
  if (fd < 0) return;
  char raw[512];
  ssize_t n = read(fd, raw, sizeof(raw) - 1);
  close(fd);
  if (n <= 0) return;

  size_t j = 0;
  bool prev_space = true;
  for (ssize_t i = 0; i < n && j + 1 < out_sz; i++) {
    char c = raw[i];
    if (c == '\0' || c == '\t' || c == '\n' || c == ' ') {
      if (!prev_space) {
        out[j++] = ' ';
        prev_space = true;
      }
    } else {
      out[j++] = c;
      prev_space = false;
    }
  }
  while (j > 0 && out[j - 1] == ' ') j--;
  out[j] = '\0';
}

static pid_t get_ppid_of(pid_t pid) {
  char path[64], buf[512];
  snprintf(path, sizeof(path), "/proc/%d/stat", (int)pid);
  if (!read_small_file(path, buf, sizeof(buf))) return 0;
  char *rp = strrchr(buf, ')');
  if (!rp) return 0;
  char state = 0;
  int ppid = 0;
  if (sscanf(rp + 2, "%c %d", &state, &ppid) == 2) return (pid_t)ppid;
  return 0;
}

static void audit_scale_change(const char *requested, const char *monitor,
                               const char *cur_scale, const char *new_scale) {
  const char *sh = getenv("XDG_STATE_HOME");
  char dir[512], logp[600];
  if (sh && sh[0]) snprintf(dir, sizeof(dir), "%.450s/omarchy/monitors", sh);
  else snprintf(dir, sizeof(dir), "%.450s/.local/state/omarchy/monitors", get_home());
  snprintf(logp, sizeof(logp), "%s/scaling", dir);
  mkdir_p(dir);

  pid_t ppid = getppid();
  pid_t gppid = get_ppid_of(ppid);
  char pcmd[256], gcmd[256], tbuf[64];
  read_proc_cmdline(ppid, pcmd, sizeof(pcmd));
  read_proc_cmdline(gppid, gcmd, sizeof(gcmd));

  time_t now = time(NULL);
  struct tm tm_now;
  localtime_r(&now, &tm_now);
  strftime(tbuf, sizeof(tbuf), "%Y-%m-%dT%H:%M:%S%z", &tm_now);
  size_t tlen = strlen(tbuf);
  if (tlen >= 5 && (tbuf[tlen - 5] == '+' || tbuf[tlen - 5] == '-') &&
      tlen + 1 < sizeof(tbuf)) {
    memmove(&tbuf[tlen - 1], &tbuf[tlen - 2], 3);
    tbuf[tlen - 2] = ':';
  }

  FILE *fp = fopen(logp, "a");
  if (!fp) return;
  fprintf(fp,
          "at=%s\trequested=%s\tcurrent=%s\tnew=%s\tmonitor=%s\tpid=%d\tppid=%d\tparent=%s\tgppid=%d\tgrandparent=%s\n",
          tbuf, requested, cur_scale, new_scale, monitor, (int)getpid(), (int)ppid, pcmd,
          (int)gppid, gcmd);
  fclose(fp);
}

static const char *step_preset(double cur_scale, int width, int height, int dir) {
  double eff[6];
  const char *labels[6];
  double dists[6];
  int n = 0;

  for (int i = 0; i < 6; i++) {
    double e = compute_clean_scale(PRESETS[i], width, height);
    double d = fabs(PRESETS[i] - e);
    int found = -1;
    for (int j = 0; j < n; j++) {
      if (fabs(eff[j] - e) < 1e-8) {
        found = j;
        break;
      }
    }
    if (found < 0) {
      eff[n] = e;
      labels[n] = PRESET_LABELS[i];
      dists[n] = d;
      n++;
    } else if (d < dists[found]) {
      labels[found] = PRESET_LABELS[i];
      dists[found] = d;
    }
  }

  int best = 0;
  double best_diff = 1e9;
  for (int i = 0; i < n; i++) {
    double diff = fabs(cur_scale - eff[i]);
    if (diff < best_diff) {
      best_diff = diff;
      best = i;
    }
  }

  if (dir > 0) return labels[(best + 1 < n) ? best + 1 : n - 1];
  if (dir < 0) return labels[(best > 0) ? best - 1 : 0];
  return labels[best];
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

  const char *arg = (idx < argc) ? argv[idx] : "";
  if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
    usage(stdout);
    return 0;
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

  if (!arg[0]) {
    printf("%g\n", mons[mi].scaleVal);
    return 0;
  }

  const char *req_scale_str = NULL;
  const char *req_label = arg;
  if (strcmp(arg, "up") == 0) {
    req_scale_str = step_preset(mons[mi].scaleVal, mons[mi].width, mons[mi].height, 1);
  } else if (strcmp(arg, "down") == 0) {
    req_scale_str = step_preset(mons[mi].scaleVal, mons[mi].width, mons[mi].height, -1);
  } else if (valid_float_str(arg)) {
    double v = strtod(arg, NULL);
    if (v >= 1.0 && v <= 4.0) req_scale_str = arg;
  }

  if (!req_scale_str) {
    usage(stderr);
    return 1;
  }

  if (!valid_connector(mons[mi].name)) {
    fprintf(stderr, "Refusing unsafe monitor name\n");
    return 1;
  }

  char new_scale[64], mode[96], size[64];
  format_clean_scale(strtod(req_scale_str, NULL), mons[mi].width, mons[mi].height,
                     new_scale, sizeof(new_scale));
  snprintf(mode, sizeof(mode), "%dx%d@%s", mons[mi].width, mons[mi].height,
           mons[mi].refreshRateStr);
  snprintf(size, sizeof(size), "%dx%d", mons[mi].width, mons[mi].height);

  char *p_argv[] = {"omarchy-hyprland-monitor-persist", mons[mi].name, new_scale, NULL};
  run_cmd_capture(p_argv, NULL, 0);

  int others = 0;
  for (int i = 0; i < nm; i++) {
    if (i != mi) others++;
  }

  if (others > 0) {
    char *l_argv[] = {"omarchy-hyprland-monitor-layout", "--resized", mons[mi].name,
                      size, mons[mi].scale, size, new_scale, mode, NULL};
    run_cmd_capture(l_argv, NULL, 0);
  } else {
    char expr[512];
    snprintf(expr, sizeof(expr),
             "hl.monitor({ output = \"%s\", mode = \"%s\", position = \"auto\", scale = %s })",
             mons[mi].name, mode, new_scale);
    char *ev[] = {"hyprctl", "eval", expr, NULL};
    run_cmd_capture(ev, NULL, 0);
  }

  audit_scale_change(req_label, mons[mi].name, mons[mi].scale, new_scale);
  return 0;
}
