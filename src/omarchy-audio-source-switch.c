#include "common.h"

int main(int argc, char **argv) {
  const char *dir = (argc >= 2 && argv[1][0]) ? argv[1] : "next";
  if (strcmp(dir, "next") == 0) {
    char *a[] = {"omarchy-shell", "media", "sourceSwitch", NULL};
    execvp(a[0], a);
    return 127;
  } else if (strcmp(dir, "previous") == 0) {
    char *a[] = {"omarchy-shell", "media", "sourceSwitchPrevious", NULL};
    execvp(a[0], a);
    return 127;
  }
  fprintf(stderr, "Usage: omarchy-audio-source-switch [next|previous]\n");
  return 1;
}
