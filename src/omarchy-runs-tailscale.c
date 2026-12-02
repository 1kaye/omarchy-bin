#include "common.h"

int main(void) {
  char *cp[] = {"omarchy-cmd-present", "tailscale", NULL};
  if (run_cmd_alloc(cp, 1000, false, NULL) == 0) {
    char *ts[] = {"tailscale", "status", "--json", NULL};
    if (run_cmd_alloc(ts, 2000, false, NULL) == 0) return 0;
  }
  char *sc[] = {"systemctl", "is-active", "--quiet", "tailscaled.service",
                NULL};
  if (run_cmd_alloc(sc, 2000, false, NULL) == 0) return 0;

  const char *name = "tailscaled";
  return find_pids_by_comm(&name, 1, false, 0, NULL, 0) > 0 ? 0 : 1;
}
