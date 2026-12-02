#include "common.h"

int main(void) {
  const char *om = getenv("OMARCHY_PATH");
  if (om && strcmp(om, "/usr/share/omarchy") != 0) {
    printf("dev\n");
    return 0;
  }

  char *dev_av[] = {"pacman", "-Q", "omarchy-dev", "omarchy-settings-dev", NULL};
  if (run_cmd_alloc(dev_av, 3000, false, NULL) == 0) {
    printf("edge\n");
    return 0;
  }

  char *rel_av[] = {"pacman", "-Q", "omarchy", "omarchy-settings", NULL};
  if (run_cmd_alloc(rel_av, 3000, false, NULL) == 0) {
    char *vc_av[] = {"omarchy-version-channel", NULL};
    char buf[128] = "";
    run_cmd_capture(vc_av, buf, sizeof(buf));
    char first[64] = "";
    sscanf(buf, "%63s", first);
    if (strcmp(first, "stable") == 0) printf("stable\n");
    else if (strcmp(first, "rc") == 0) printf("rc\n");
    else printf("unknown\n");
    return 0;
  }

  printf("unknown\n");
  return 0;
}
