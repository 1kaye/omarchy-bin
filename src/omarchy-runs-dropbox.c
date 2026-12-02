#include "common.h"

int main(void) {
  char *cp[] = {"omarchy-cmd-present", "dropbox-cli", NULL};
  if (run_cmd_alloc(cp, 1000, false, NULL) == 0) {
    char *dc[] = {"dropbox-cli", "running", NULL};
    if (run_cmd_alloc(dc, 2000, false, NULL) == 0) return 0;
  }
  const char *name = "dropbox";
  return find_pids_by_comm(&name, 1, false, 0, NULL, 0) > 0 ? 0 : 1;
}
