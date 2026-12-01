#include "common.h"

int main(int argc, char **argv) {
  signal(SIGPIPE, SIG_IGN);

  int opt_ws = 0;
  if (argc >= 2 && argv[1][0]) {
    opt_ws = atoi(argv[1]);
  }

  char mode[64];
  hypr_layout_current_mode(opt_ws, NULL, mode, sizeof(mode));
  printf("%s\n", mode);
  return 0;
}
