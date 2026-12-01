#include "common.h"

static bool contains_ci(const char *hay, const char *needle) {
  if (!needle[0]) return true;
  size_t nlen = strlen(needle);
  for (const char *p = hay; *p; p++) {
    if (strncasecmp(p, needle, nlen) == 0) return true;
  }
  return false;
}

int main(int argc, char **argv) {
  if (argc < 2) return 2;
  const char *pat = argv[1];
  const char *files[2] = {"/sys/class/dmi/id/product_name",
                          "/sys/class/dmi/id/product_family"};
  char buf[512];
  for (int i = 0; i < 2; i++) {
    if (read_small_file(files[i], buf, sizeof(buf)) && contains_ci(buf, pat)) {
      return 0;
    }
  }
  return 1;
}
