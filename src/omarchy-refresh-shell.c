#include "common.h"

int main(void) {
  char *a1[] = {"omarchy-refresh-config", "omarchy/shell.json", NULL};
  if (run_cmd_status(a1) != 0) return 1;

  char *a2[] = {"omarchy-bar", "defaults", NULL};
  if (run_cmd_status(a2) != 0) return 1;

  char *a3[] = {"omarchy-restart-shell", NULL};
  return run_cmd_status(a3);
}
