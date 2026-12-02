#include "common.h"

int main(void) {
  const char *name = "opencode";
  signal_pids_by_comm(&name, 1, false, 0, SIGUSR2);
  return 0;
}
