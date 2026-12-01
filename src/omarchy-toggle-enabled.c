#include "common.h"

int main(int argc, char **argv) {
  if (argc < 2 || !argv[1][0]) return 1;
  char path[640];
  snprintf(path, sizeof(path), "%s/.local/state/omarchy/toggles/%s", get_home(), argv[1]);
  return file_exists(path) ? 0 : 1;
}
