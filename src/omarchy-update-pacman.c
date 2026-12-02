#include "common.h"

int main(int argc, char **argv) {
  struct stat lst;
  bool use_scope =
      (lstat("/run/systemd/system", &lst) == 0 && S_ISDIR(lst.st_mode));

  const char *lc = getenv("LC_ALL");
  char lc_arg[256];

  char **av = calloc((size_t)argc + 10, sizeof(char *));
  if (!av) return 127;

  int i = 0;
  av[i++] = "sudo";
  av[i++] = "env";
  av[i++] = "OMARCHY_UPDATE_PACMAN=1";
  if (lc && lc[0]) {
    snprintf(lc_arg, sizeof(lc_arg), "LC_ALL=%s", lc);
    av[i++] = lc_arg;
  }
  if (use_scope) {
    av[i++] = "systemd-run";
    av[i++] = "--scope";
    av[i++] = "--quiet";
    av[i++] = "--collect";
  }
  av[i++] = "pacman";
  for (int k = 1; k < argc; k++) av[i++] = argv[k];
  av[i] = NULL;

  execvp("sudo", av);
  free(av);
  return 127;
}
