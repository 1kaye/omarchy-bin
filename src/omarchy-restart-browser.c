#include "common.h"

int main(int argc, char **argv) {
  bool reopen = false;
  const char *arg1 = (argc >= 2) ? argv[1] : "";

  char *runs_av[] = {"omarchy-runs-browser", NULL};
  if (run_cmd_alloc(runs_av, 2000, false, NULL) == 0) {
    if (strcmp(arg1, "--force") == 0) {
      reopen = true;
    } else if (strcmp(arg1, "--quiet") == 0) {
      return 0;
    } else {
      char *i18n_av[] = {"omarchy-i18n", "browser.restartCloseWindows", NULL};
      char *msg = NULL;
      run_cmd_alloc(i18n_av, 2000, false, &msg);
      char *nav[] = {"omarchy-notification-send", "-g",
                     "\xf3\xb0\x96\x9f", msg ? msg : "browser.restartCloseWindows",
                     NULL};
      run_cmd_alloc(nav, 3000, false, NULL);
      free(msg);
      return 0;
    }
  }

  static const char *const browsers[] = {"chrome", "chromium", "brave",
                                         "msedge", "firefox"};
  uid_t uid = getuid();
  if (signal_pids_by_comm(browsers, 5, true, uid, SIGTERM) > 0) {
    for (int i = 0; i < 50; i++) {
      if (find_pids_by_comm(browsers, 5, true, uid, NULL, 0) == 0) break;
      usleep(200000);
    }
    if (find_pids_by_comm(browsers, 5, true, uid, NULL, 0) > 0) return 1;
  }

  char *sys_av[] = {"systemctl", "--user", "restart",
                    "omarchy-browser-prewarm.service", NULL};
  run_cmd_alloc(sys_av, 5000, false, NULL);

  if (reopen) {
    char *lav[] = {"omarchy-launch-browser", NULL};
    spawn_detached(lav, true);
  }
  return 0;
}
