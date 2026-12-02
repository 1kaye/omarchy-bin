#include "common.h"

int main(void) {
  char *a1[] = {"omarchy-refresh-config", "tmux/tmux.conf", NULL};
  run_cmd_status(a1);
  char *a2[] = {"omarchy-restart-tmux", NULL};
  return run_cmd_status(a2);
}
