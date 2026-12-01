#include "common.h"

int main(void) {
  HyprMonitor mons[MAX_MONITORS];
  int n = hypr_get_monitors(true, mons, MAX_MONITORS);
  if (n < 0) return 2;
  for (int i = 0; i < n; i++) {
    if (!is_internal_prefix(mons[i].name) &&
        strcmp(mons[i].name, "FALLBACK") != 0 && !mons[i].disabled) {
      return 0;
    }
  }
  return 1;
}
