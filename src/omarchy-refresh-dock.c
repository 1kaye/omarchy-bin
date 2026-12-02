#include "common.h"

int main(void) {
  char cfg[PATH_MAX], bak[PATH_MAX];
  snprintf(cfg, sizeof(cfg), "%s/.config/omarchy/shell.json", get_home());
  snprintf(bak, sizeof(bak), "%s.bak.%lld", cfg, (long long)time(NULL));

  if (file_exists(cfg) && !path_exists(bak)) {
    char *cp[] = {"cp", "-f", cfg, bak, NULL};
    if (run_cmd_status(cp) != 0) return 1;
  }

  char *dav[] = {"omarchy-dock", "defaults", NULL};
  if (run_cmd_status(dav) != 0) return 1;

  if (file_exists(bak) && files_identical(cfg, bak)) unlink(bak);
  return 0;
}
