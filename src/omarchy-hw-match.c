#include "common.h"
#include <regex.h>

int main(int argc, char **argv) {
  const char *pat = (argc >= 2) ? argv[1] : "";
  regex_t re;
  if (regcomp(&re, pat, REG_ICASE | REG_NOSUB) != 0) {
    return 2;
  }

  const char *files[2] = {"/sys/class/dmi/id/product_name",
                          "/sys/class/dmi/id/product_family"};
  char buf[512];
  int rc = 1;
  for (int i = 0; i < 2; i++) {
    if (read_small_file(files[i], buf, sizeof(buf)) &&
        regexec(&re, buf, 0, NULL, 0) == 0) {
      rc = 0;
      break;
    }
  }
  regfree(&re);
  return rc;
}
