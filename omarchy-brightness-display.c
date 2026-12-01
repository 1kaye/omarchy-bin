#include "common.h"
#include <sys/file.h>

static bool parse_brightnessctl_pct(const char *out, int *pct) {
  if (!out || !out[0]) return false;
  char line[256];
  const char *nl = strchr(out, '\n');
  size_t len = nl ? (size_t)(nl - out) : strlen(out);
  if (len >= sizeof(line)) len = sizeof(line) - 1;
  memcpy(line, out, len);
  line[len] = '\0';

  char *p = line;
  for (int i = 0; i < 3; i++) {
    p = strchr(p, ',');
    if (!p) return false;
    p++;
  }
  char *comma = strchr(p, ',');
  if (comma) *comma = '\0';
  size_t plen = strlen(p);
  if (plen > 0 && p[plen - 1] == '%') p[--plen] = '\0';
  if (!is_numeric(p)) return false;
  *pct = atoi(p);
  return true;
}

static bool backlight_brightness(const char *dev, int *pct) {
  char out[256];
  char *argv[] = {"brightnessctl", "-d", (char *)dev, "-m", NULL};
  if (run_cmd_capture(argv, out, sizeof(out)) != 0) return false;
  return parse_brightnessctl_pct(out, pct);
}

static bool monitor_may_have_ddc(const char *monitor) {
  FILE *fp = fopen("/usr/share/omarchy-platform/displays.conf", "r");
  if (!fp) return true;
  bool require_node = false;
  char line[256];
  while (fgets(line, sizeof(line), fp)) {
    char d[64], arg[64];
    int n = sscanf(line, " %63s %63s", d, arg);
    if (n == 1 && strcmp(d, "ddc-require-connector-ddc") == 0) {
      require_node = true;
      break;
    }
  }
  fclose(fp);
  if (!require_node) return true;

  DIR *dir = opendir("/sys/class/drm");
  if (!dir) return false;
  struct dirent *ent;
  bool found = false;
  while ((ent = readdir(dir)) != NULL) {
    if (strncmp(ent->d_name, "card", 4) != 0) continue;
    const char *dash = strchr(ent->d_name, '-');
    if (!dash || strcmp(dash + 1, monitor) != 0) continue;
    char ddc_path[512];
    snprintf(ddc_path, sizeof(ddc_path), "/sys/class/drm/%s/ddc", ent->d_name);
    if (path_exists(ddc_path)) {
      found = true;
      break;
    }
  }
  closedir(dir);
  return found;
}

static void spawn_bg(char *const argv[]) {
  pid_t pid = fork();
  if (pid == 0) {
    int devnull = open("/dev/null", O_RDWR);
    if (devnull >= 0) {
      dup2(devnull, STDIN_FILENO);
      dup2(devnull, STDOUT_FILENO);
      dup2(devnull, STDERR_FILENO);
      if (devnull > STDERR_FILENO) close(devnull);
    }
    execvp(argv[0], argv);
    _exit(127);
  }
}

int main(int argc, char **argv) {
  bool no_osd = false;
  char monitor[128] = "";
  int idx = 1;

  while (idx < argc) {
    if (strcmp(argv[idx], "--no-osd") == 0) {
      no_osd = true;
      idx++;
    } else if (strcmp(argv[idx], "--monitor") == 0) {
      if (idx + 1 >= argc) return 1;
      snprintf(monitor, sizeof(monitor), "%s", argv[idx + 1]);
      idx += 2;
    } else {
      break;
    }
  }

  if (!monitor[0]) {
    char *gf[] = {"omarchy-hyprland-monitor-focused", NULL};
    run_cmd_capture(gf, monitor, sizeof(monitor));
  }

  bool is_internal = is_internal_prefix(monitor);
  bool is_apple = false;
  if (!is_internal) {
    char *ap[] = {"omarchy-hyprland-monitor-focused-apple", monitor, NULL};
    is_apple = (run_cmd_capture(ap, NULL, 0) == 0);
  }
  bool is_ddc = (monitor[0] && !is_internal && !is_apple && monitor_may_have_ddc(monitor));
  bool is_backlight = (!monitor[0] || is_internal);

  if (idx >= argc) {
    if (is_apple) {
      char *a[] = {"omarchy-brightness-display-apple", NULL};
      execvp(a[0], a);
      return 127;
    }
    if (is_ddc) {
      char *d[] = {"omarchy-brightness-display-ddc", monitor, NULL};
      execvp(d[0], d);
      return 127;
    }
    if (!is_backlight) return 1;

    char dev[128] = "";
    char *hd[] = {"omarchy-hw-display", NULL};
    if (run_cmd_capture(hd, dev, sizeof(dev)) != 0 || !dev[0]) return 1;
    int pct = 0;
    if (!backlight_brightness(dev, &pct)) return 1;
    printf("%d\n", pct);
    return 0;
  }

  const char *step = argv[idx];
  if (strcmp(step, "off") == 0) {
    char *bat[] = {"omarchy-shell", "-q", "battery", "screen", "off", NULL};
    spawn_bg(bat);
    char *dp[] = {"hyprctl", "dispatch", "hl.dsp.dpms({ action = \"disable\" })", NULL};
    run_cmd_capture(dp, NULL, 0);
    return 0;
  } else if (strcmp(step, "on") == 0) {
    char *bat[] = {"omarchy-shell", "-q", "battery", "screen", "on", NULL};
    spawn_bg(bat);
    HyprMonitor mons[MAX_MONITORS];
    int nm = hypr_get_monitors(false, mons, MAX_MONITORS);
    int enabled_cnt = 0;
    bool all_lit = true;
    for (int i = 0; i < nm; i++) {
      if (!mons[i].disabled) {
        enabled_cnt++;
        if (!mons[i].dpmsStatus) all_lit = false;
      }
    }
    if (enabled_cnt > 0 && all_lit) return 0;
    char *dp[] = {"hyprctl", "dispatch", "hl.dsp.dpms({ action = \"enable\" })", NULL};
    run_cmd_capture(dp, NULL, 0);
    return 0;
  }

  const char *rdir = getenv("XDG_RUNTIME_DIR");
  char lockp[320];
  snprintf(lockp, sizeof(lockp), "%.240s/omarchy-brightness-display.lock",
           (rdir && rdir[0]) ? rdir : "/tmp");
  int lfd = open(lockp, O_CREAT | O_RDWR | O_CLOEXEC, 0600);
  if (lfd >= 0 && flock(lfd, LOCK_EX | LOCK_NB) < 0) {
    close(lfd);
    return 0;
  }

  int rc = 0;
  if (is_apple) {
    if (no_osd) {
      char *a[] = {"omarchy-brightness-display-apple", "--no-osd", (char *)step, NULL};
      rc = run_cmd_capture(a, NULL, 0);
    } else {
      char *a[] = {"omarchy-brightness-display-apple", (char *)step, NULL};
      rc = run_cmd_capture(a, NULL, 0);
    }
  } else if (is_ddc) {
    char bstr[32] = "";
    char *d[] = {"omarchy-brightness-display-ddc", monitor, (char *)step, NULL};
    if (run_cmd_capture(d, bstr, sizeof(bstr)) != 0) {
      rc = 1;
    } else if (!no_osd) {
      char *o[] = {"omarchy-osd", "-i", "brightness", "-p", bstr, NULL};
      run_cmd_capture(o, NULL, 0);
    }
  } else if (!is_backlight) {
    rc = 1;
  } else {
    char dev[128] = "";
    char *hd[] = {"omarchy-hw-display", NULL};
    int cur = 0;
    if (run_cmd_capture(hd, dev, sizeof(dev)) != 0 || !dev[0] ||
        !backlight_brightness(dev, &cur)) {
      rc = 1;
    } else {
      char target_step[64];
      if (strcmp(step, "+5%") == 0) {
        int t = (cur < 5) ? (cur + 1) : (cur + 5);
        if (t > 100) t = 100;
        snprintf(target_step, sizeof(target_step), "%d%%", t);
      } else if (strcmp(step, "5%-") == 0) {
        int t = (cur <= 5) ? (cur - 1) : (cur - 5);
        if (t < 1) t = 1;
        snprintf(target_step, sizeof(target_step), "%d%%", t);
      } else {
        snprintf(target_step, sizeof(target_step), "%s", step);
      }

      char set_out[256] = "";
      char *bc[] = {"brightnessctl", "-d", dev, "-m", "set", target_step, NULL};
      run_cmd_capture(bc, set_out, sizeof(set_out));

      if (!no_osd) {
        int np = 0;
        if (!parse_brightnessctl_pct(set_out, &np)) backlight_brightness(dev, &np);
        char pstr[16];
        snprintf(pstr, sizeof(pstr), "%d", np);
        char *o[] = {"omarchy-osd", "-i", "brightness", "-p", pstr, NULL};
        run_cmd_capture(o, NULL, 0);
      }
    }
  }

  if (lfd >= 0) close(lfd);
  return rc;
}
