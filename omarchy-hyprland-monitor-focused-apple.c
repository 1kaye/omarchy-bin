#include "common.h"

int main(int argc, char **argv) {
  const char *monitor = (argc >= 2 && argv[1][0]) ? argv[1] : "";
  HyprMonitor mons[MAX_MONITORS];
  int n = hypr_get_monitors(false, mons, MAX_MONITORS);
  for (int i = 0; i < n; i++) {
    bool match = monitor[0] ? (strcmp(mons[i].name, monitor) == 0) : mons[i].focused;
    if (!match) continue;
    if (strcmp(mons[i].make, "Apple Computer Inc") == 0 &&
        (strstr(mons[i].model, "StudioDisplay") != NULL ||
         strstr(mons[i].model, "ProDisplayXDR") != NULL ||
         strstr(mons[i].model, "Studio XDR") != NULL)) {
      return 0;
    }
  }
  return 1;
}
