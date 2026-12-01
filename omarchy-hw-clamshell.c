#include "common.h"

int main(void) {
  char *c1[] = {"omarchy-hw-laptop-closed", NULL};
  char *c2[] = {"omarchy-hw-external-monitors", NULL};
  return (run_cmd_capture(c1, NULL, 0) == 0 && run_cmd_capture(c2, NULL, 0) == 0) ? 0 : 1;
}
