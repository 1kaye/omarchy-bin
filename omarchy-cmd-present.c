#include "common.h"

int main(int argc, char **argv) {
  for (int i = 1; i < argc; i++) {
    if (!cmd_in_path(argv[i])) return 1;
  }
  return 0;
}
