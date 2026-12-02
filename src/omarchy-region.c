#include "common.h"

int main(void) {
  const char *rfile = getenv("OMARCHY_REGION_FILE");
  if (!rfile || !rfile[0]) rfile = "/etc/omarchy/region";
  char buf[256] = "";
  if (file_exists(rfile)) read_small_file(rfile, buf, sizeof(buf));
  printf("%s\n", buf[0] ? buf : "global");
  return 0;
}
