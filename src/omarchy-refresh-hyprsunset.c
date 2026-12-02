#include "common.h"

int main(void) {
  char *a1[] = {"omarchy-refresh-config", "hypr/hyprsunset.conf", NULL};
  run_cmd_status(a1);
  char *a2[] = {"omarchy-restart-hyprsunset", NULL};
  return run_cmd_status(a2);
}
