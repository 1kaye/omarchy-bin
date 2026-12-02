#include "common.h"

static bool wait_fcitx5_gone(uid_t uid) {
  const char *name = "fcitx5";
  for (int i = 0; i < 50; i++) {
    if (find_pids_by_comm(&name, 1, true, uid, NULL, 0) == 0) return true;
    usleep(100000);
  }
  return find_pids_by_comm(&name, 1, true, uid, NULL, 0) == 0;
}

int main(void) {
  uid_t uid = getuid();
  const char *name = "fcitx5";

  char *stop_av[] = {"systemctl", "--user", "stop", "omarchy-fcitx5.service",
                     NULL};
  if (run_cmd_status(stop_av) != 0) return 1;

  signal_pids_by_comm(&name, 1, true, uid, SIGTERM);
  if (!wait_fcitx5_gone(uid)) {
    if (run_cmd_status(stop_av) != 0) return 1;
    signal_pids_by_comm(&name, 1, true, uid, SIGTERM);
    wait_fcitx5_gone(uid);
  }

  if (find_pids_by_comm(&name, 1, true, uid, NULL, 0) > 0) {
    fprintf(stderr, "Fcitx did not stop; input service was not restarted.\n");
    return 1;
  }

  char *start_av[] = {"systemctl", "--user", "start", "omarchy-fcitx5.service",
                      NULL};
  return run_cmd_status(start_av);
}
