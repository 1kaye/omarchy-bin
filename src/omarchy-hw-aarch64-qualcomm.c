#include "common.h"
#include <sys/utsname.h>

int main(void) {
  struct utsname uts;
  if (uname(&uts) != 0 || strcmp(uts.machine, "aarch64") != 0) return 1;

  char self[PATH_MAX] = "";
  char plat_cmd[PATH_MAX] = "omarchy-hw-platform";
  ssize_t rl = readlink("/proc/self/exe", self, sizeof(self) - 1);
  if (rl > 0) {
    self[rl] = '\0';
    char *dir = dirname(self);
    char cand[PATH_MAX];
    snprintf(cand, sizeof(cand), "%s/omarchy-hw-platform", dir);
    if (access(cand, X_OK) == 0) snprintf(plat_cmd, sizeof(plat_cmd), "%s", cand);
  }

  char *av[] = {plat_cmd, NULL};
  char plat[128] = "";
  if (run_cmd_capture(av, plat, sizeof(plat)) != 0) return 1;
  return strcmp(plat, "aarch64-qualcomm") == 0 ? 0 : 1;
}
