#include "common.h"

int main(void) {
  printf("Unblocking wifi...\n\n");
  fflush(stdout);

  char *u[] = {"rfkill", "unblock", "wifi", NULL};
  run_cmd_status(u);

  char *nm1[] = {"nmcli", "networking", "on", NULL};
  run_cmd_status(nm1);

  char *nm2[] = {"nmcli", "radio", "wifi", "on", NULL};
  run_cmd_status(nm2);

  char *nm3[] = {"nmcli", "device", "wifi", "rescan", NULL};
  run_cmd_alloc(nm3, 3000, false, NULL);

  char *l[] = {"rfkill", "list", "wifi", NULL};
  int lrc = run_cmd_status(l);
  if (lrc != 0) return lrc;

  char *raw[] = {"rfkill", "--raw", "--noheadings", "--output", "HARD",
                 "list",   "wifi",  NULL};
  char *out = NULL;
  int rrc = run_cmd_alloc(raw, 2000, true, &out);
  if (rrc != 0) {
    free(out);
    return rrc;
  }

  bool blocked = false;
  if (out) {
    char *line = out;
    while (line && *line) {
      char *nl = strchr(line, '\n');
      if (nl) *nl = '\0';
      if (strcmp(line, "blocked") == 0) {
        blocked = true;
        break;
      }
      if (!nl) break;
      line = nl + 1;
    }
  }
  free(out);

  if (blocked) {
    fprintf(stderr,
            "Wi-Fi is still hardware-blocked; software unblock cannot clear this state.\n");
    return 1;
  }
  return 0;
}
