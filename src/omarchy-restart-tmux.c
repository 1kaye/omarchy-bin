#include "common.h"

int main(void) {
  char *has[] = {"tmux", "has-session", NULL};
  if (run_cmd_alloc(has, 2000, false, NULL) == 0) {
    char conf[PATH_MAX];
    snprintf(conf, sizeof(conf), "%s/.config/tmux/tmux.conf", get_home());
    char *src[] = {"tmux", "source-file", conf, NULL};
    return run_cmd_status(src);
  }
  return 0;
}
