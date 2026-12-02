#include "common.h"

int main(void) {
  char *a1[] = {"omarchy-refresh-config", "chromium-flags.conf", NULL};
  run_cmd_status(a1);

  char *a2[] = {"omarchy-install-chromium-copy-url", NULL};
  run_cmd_status(a2);

  char *a3[] = {"omarchy-install-chromium-ytdlp", NULL};
  run_cmd_status(a3);

  int status = 0;
  char *a4[] = {"omarchy-install-camera", NULL};
  int rc = run_cmd_status(a4);
  if (rc != 0) status = rc;

  char *a5[] = {"omarchy-install-video-decode", NULL};
  rc = run_cmd_status(a5);
  if (rc != 0) status = rc;

  return status;
}
