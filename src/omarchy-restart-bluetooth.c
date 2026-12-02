#include "common.h"

int main(void) {
  printf("Unblocking bluetooth...\n\n");
  fflush(stdout);

  char *u[] = {"rfkill", "unblock", "bluetooth", NULL};
  run_cmd_status(u);

  char *l[] = {"rfkill", "list", "bluetooth", NULL};
  return run_cmd_status(l);
}
