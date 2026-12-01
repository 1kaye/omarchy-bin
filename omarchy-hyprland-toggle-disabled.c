#include "common.h"

int main(int argc, char **argv) {
  if (argc < 2 || !argv[1][0]) return 0;
  char p[640];
  toggle_flag_path(argv[1], p, sizeof(p));
  return file_exists(p) ? 1 : 0;
}
