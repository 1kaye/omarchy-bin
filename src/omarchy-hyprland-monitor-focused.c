#include "common.h"

int main(void) {
  HyprMonitor mons[MAX_MONITORS];
  int n = hypr_get_monitors(false, mons, MAX_MONITORS);
  for (int i = 0; i < n; i++) {
    if (mons[i].focused) {
      printf("%s\n", mons[i].name);
      return 0;
    }
  }
  return 0;
}
