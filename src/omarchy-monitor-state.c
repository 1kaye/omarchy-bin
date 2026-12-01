#include "common.h"

int main(void) {
  HyprMonitor mons[MAX_MONITORS];
  int nm = hypr_get_monitors(true, mons, MAX_MONITORS);
  if (nm < 0) nm = 0;

  /* Resolve mirrorOf id -> monitor name */
  for (int i = 0; i < nm; i++) {
    if (mons[i].mirrorOf[0] && strcmp(mons[i].mirrorOf, "none") != 0 &&
        is_numeric(mons[i].mirrorOf)) {
      int mid = atoi(mons[i].mirrorOf);
      for (int j = 0; j < nm; j++) {
        if (mons[j].id == mid) {
          snprintf(mons[i].mirrorOf, sizeof(mons[i].mirrorOf), "%s", mons[j].name);
          break;
        }
      }
    }
  }

  /* Read brightness of all enabled displays in parallel */
  pid_t pids[MAX_MONITORS];
  int fds[MAX_MONITORS];
  char brightness[MAX_MONITORS][32];
  for (int i = 0; i < nm; i++) {
    pids[i] = -1;
    fds[i] = -1;
    brightness[i][0] = '\0';
    if (mons[i].disabled || !valid_connector(mons[i].name)) continue;
    int pfd[2];
    if (pipe(pfd) < 0) continue;
    pid_t pid = fork();
    if (pid == 0) {
      close(pfd[0]);
      int devnull = open("/dev/null", O_RDWR);
      if (devnull >= 0) {
        dup2(devnull, STDIN_FILENO);
        dup2(devnull, STDERR_FILENO);
        if (devnull > STDERR_FILENO) close(devnull);
      }
      dup2(pfd[1], STDOUT_FILENO);
      close(pfd[1]);
      execlp("omarchy-brightness-display", "omarchy-brightness-display",
             "--monitor", mons[i].name, (char *)NULL);
      _exit(127);
    } else if (pid > 0) {
      close(pfd[1]);
      pids[i] = pid;
      fds[i] = pfd[0];
    } else {
      close(pfd[0]);
      close(pfd[1]);
    }
  }

  for (int i = 0; i < nm; i++) {
    if (fds[i] >= 0) {
      char buf[64];
      ssize_t n = read(fds[i], buf, sizeof(buf) - 1);
      if (n > 0) {
        buf[n] = '\0';
        char *nl = strchr(buf, '\n');
        if (nl) *nl = '\0';
        size_t l = strlen(buf);
        while (l > 0 && buf[l - 1] == '\r') buf[--l] = '\0';
        snprintf(brightness[i], sizeof(brightness[0]), "%s", buf);
      }
      close(fds[i]);
    }
    if (pids[i] > 0) {
      while (waitpid(pids[i], NULL, 0) < 0 && errno == EINTR) {
      }
    }
  }

  int focused_idx = -1;
  const char *internal_any = "";
  const char *external_any = "";
  const char *internal_enabled = "";
  const char *mirrored = "";

  for (int i = 0; i < nm; i++) {
    bool is_int = is_internal_prefix(mons[i].name);
    if (focused_idx < 0 && mons[i].focused) focused_idx = i;
    if (!internal_any[0] && is_int) internal_any = mons[i].name;
    if (!external_any[0] && !is_int) external_any = mons[i].name;
    if (!internal_enabled[0] && is_int && !mons[i].disabled) internal_enabled = mons[i].name;
    if (!mirrored[0] && mons[i].mirrorOf[0] && strcmp(mons[i].mirrorOf, "none") != 0) {
      mirrored = is_int ? mons[i].mirrorOf : mons[i].name;
    }
  }

  /* Line 1: focused brightness */
  if (focused_idx >= 0) printf("%s\n", brightness[focused_idx]);
  else printf("\n");

  /* Lines 2-5: internal, external, internal enabled, mirrored */
  printf("%s\n%s\n%s\n%s\n", internal_any, external_any, internal_enabled, mirrored);

  /* Line 6: focused monitor name */
  printf("%s\n", (focused_idx >= 0) ? mons[focused_idx].name : "");

  /* Line 7: focused monitor scale */
  if (focused_idx >= 0 && mons[focused_idx].scale[0]) {
    printf("%g\n", mons[focused_idx].scaleVal);
  } else {
    printf("\n");
  }

  /* Line 8: compact JSON array */
  putchar('[');
  for (int i = 0; i < nm; i++) {
    if (i > 0) putchar(',');
    fputs("{\"name\":", stdout);
    print_json_escaped(stdout, mons[i].name);
    fputs(",\"make\":", stdout);
    print_json_escaped(stdout, mons[i].make);
    fputs(",\"model\":", stdout);
    print_json_escaped(stdout, mons[i].model);
    printf(",\"enabled\":%s,\"focused\":%s,\"width\":%d,\"height\":%d,"
           "\"physicalWidth\":%d,\"physicalHeight\":%d,\"refreshRate\":%s,"
           "\"scale\":%s,\"x\":%d,\"y\":%d,\"transform\":%d,\"mirrorOf\":",
           mons[i].disabled ? "false" : "true",
           mons[i].focused ? "true" : "false",
           mons[i].width, mons[i].height,
           mons[i].physicalWidth, mons[i].physicalHeight,
           mons[i].refreshRateStr[0] ? mons[i].refreshRateStr : "0",
           mons[i].scale[0] ? mons[i].scale : "1",
           mons[i].x, mons[i].y, mons[i].transform);
    print_json_escaped(stdout, mons[i].mirrorOf[0] ? mons[i].mirrorOf : "none");
    fputs(",\"availableModes\":[", stdout);
    for (int m = 0; m < mons[i].availableModeCount; m++) {
      if (m > 0) putchar(',');
      print_json_escaped(stdout, mons[i].availableModes[m]);
    }
    fputs("],\"brightness\":", stdout);
    if (is_numeric(brightness[i])) printf("%s", brightness[i]);
    else fputs("null", stdout);
    putchar('}');
  }
  fputs("]\n", stdout);

  /* Line 9: whether internal-monitor-mirror toggle is enabled */
  char tf[640];
  toggle_flag_path("internal-monitor-mirror", tf, sizeof(tf));
  if (file_exists(tf)) printf("on\n");
  else printf("\n");

  return 0;
}
