#include "common.h"

int main(void) {
  const char *name = "helix";
  signal_pids_by_comm(&name, 1, false, 0, SIGUSR1);
  return 0;
}
