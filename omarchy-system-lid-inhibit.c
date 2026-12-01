#include "common.h"

int main(void) {
  const char *unit = "omarchy-lid-inhibit.service";
  const char *drm = getenv("OMARCHY_DRM_PATH");
  if (!drm || !drm[0]) drm = "/sys/class/drm";
  const char *cg_path = getenv("OMARCHY_CGROUP_PATH");
  if (!cg_path || !cg_path[0]) cg_path = "/proc/self/cgroup";

  char uncounted[16][64];
  int ucount = 0;

  DIR *d = opendir(drm);
  if (d) {
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL && ucount < 16) {
      if (strncmp(ent->d_name, "card", 4) != 0) continue;
      const char *dash = strchr(ent->d_name, '-');
      if (!dash) continue;
      const char *conn = dash + 1;
      if (strncmp(conn, "USB-", 4) != 0 && strncmp(conn, "Unknown-", 8) != 0 &&
          strncmp(conn, "DVI-A-", 6) != 0 && strncmp(conn, "Composite-", 10) != 0) {
        continue;
      }
      char sp[512], sbuf[64];
      snprintf(sp, sizeof(sp), "%s/%s/status", drm, ent->d_name);
      if (read_small_file(sp, sbuf, sizeof(sbuf)) && strcmp(sbuf, "connected") == 0) {
        snprintf(uncounted[ucount++], sizeof(uncounted[0]), "%.63s", conn);
      }
    }
    closedir(d);
  }

  bool in_use = false;
  if (ucount > 0) {
    HyprMonitor mons[MAX_MONITORS];
    int nm = hypr_get_monitors(true, mons, MAX_MONITORS);
    if (nm < 0) return 0;
    for (int i = 0; i < nm && !in_use; i++) {
      if (mons[i].disabled) continue;
      for (int j = 0; j < ucount; j++) {
        if (strcmp(mons[i].name, uncounted[j]) == 0) {
          in_use = true;
          break;
        }
      }
    }
  }

  bool wanted = false;
  char *hw_lap[] = {"omarchy-hw-laptop", NULL};
  if (in_use && run_cmd_capture(hw_lap, NULL, 0) == 0) {
    char da[128];
    char *argv[] = {"busctl", "get-property", "org.freedesktop.login1",
                    "/org/freedesktop/login1", "org.freedesktop.login1.Manager",
                    "HandleLidSwitchDocked", NULL};
    if (run_cmd_capture(argv, da, sizeof(da)) != 0 || !da[0]) return 0;
    if (strcmp(da, "s \"ignore\"") == 0) wanted = true;
  }

  char *check_argv[] = {"systemctl", "--user", "is-active", "--quiet", (char *)unit, NULL};
  bool held = (run_cmd_capture(check_argv, NULL, 0) == 0);

  if (wanted && !held) {
    char cg[512] = "";
    char prop_binds[320] = "", prop_after[320] = "";
    bool has_bind = false;
    if (read_small_file(cg_path, cg, sizeof(cg)) && strstr(cg, "/user@") &&
        strstr(cg, ".service/")) {
      const char *slash = strrchr(cg, '/');
      const char *u = slash ? slash + 1 : cg;
      if (ends_with(u, ".scope") || ends_with(u, ".service")) {
        char escaped[256];
        size_t j = 0;
        for (const char *q = u; *q && j + 2 < sizeof(escaped); q++) {
          if (*q == '\\') escaped[j++] = '\\';
          escaped[j++] = *q;
        }
        escaped[j] = '\0';
        snprintf(prop_binds, sizeof(prop_binds), "--property=BindsTo=%s", escaped);
        snprintf(prop_after, sizeof(prop_after), "--property=After=%s", escaped);
        has_bind = true;
      }
    }

    char *sargv[24];
    int k = 0;
    sargv[k++] = "systemd-run";
    sargv[k++] = "--user";
    sargv[k++] = "--quiet";
    sargv[k++] = "--collect";
    sargv[k++] = "--unit=omarchy-lid-inhibit.service";
    sargv[k++] = "--description=Omarchy clamshell lid inhibitor";
    sargv[k++] = "--property=PartOf=graphical-session.target";
    if (has_bind) {
      sargv[k++] = prop_binds;
      sargv[k++] = prop_after;
    }
    sargv[k++] = "systemd-inhibit";
    sargv[k++] = "--no-ask-password";
    sargv[k++] = "--what=handle-lid-switch";
    sargv[k++] = "--mode=block";
    sargv[k++] = "--who=Omarchy";
    sargv[k++] = "--why=External display in use";
    sargv[k++] = "sleep";
    sargv[k++] = "infinity";
    sargv[k] = NULL;
    run_cmd_capture(sargv, NULL, 0);
  } else if (!wanted && held) {
    char *stop_argv[] = {"systemctl", "--user", "stop", (char *)unit, NULL};
    run_cmd_capture(stop_argv, NULL, 0);
  }
  return 0;
}
