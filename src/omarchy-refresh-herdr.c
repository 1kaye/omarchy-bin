#include "common.h"

int main(void) {
  char *a1[] = {"omarchy-refresh-config", "herdr/config.toml", NULL};
  run_cmd_status(a1);
  char *a2[] = {"omarchy-restart-herdr", NULL};
  return run_cmd_status(a2);
}
