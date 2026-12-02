#include "common.h"

int main(int argc, char **argv) {
  if (argc < 2) return 1;

  const char *name = argv[1];
  signal_pids_by_comm(&name, 1, false, 0, SIGTERM);

  char **av = calloc((size_t)argc + 3, sizeof(char *));
  if (!av) return 1;
  av[0] = "uwsm-app";
  av[1] = "--";
  for (int i = 1; i < argc; i++) av[1 + i] = argv[i];
  av[1 + argc] = NULL;

  pid_t pid = spawn_detached(av, true);
  free(av);
  return pid < 0 ? 1 : 0;
}
