#include "common.h"

int main(void) {
  char alacritty_cfg[PATH_MAX];
  snprintf(alacritty_cfg, sizeof(alacritty_cfg),
           "%s/.config/alacritty/alacritty.toml", get_home());
  if (file_exists(alacritty_cfg)) {
    utimensat(AT_FDCWD, alacritty_cfg, NULL, 0);
  }

  const char *kitty = "kitty";
  signal_pids_by_comm(&kitty, 1, false, 0, SIGUSR1);

  const char *ghostty = "ghostty";
  signal_pids_by_comm(&ghostty, 1, false, 0, SIGUSR2);
  return 0;
}
