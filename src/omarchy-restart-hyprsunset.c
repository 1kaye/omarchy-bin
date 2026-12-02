#include "common.h"

int main(void) {
  char *av[] = {"omarchy-restart-app", "hyprsunset", NULL};
  execvp(av[0], av);
  return 127;
}
