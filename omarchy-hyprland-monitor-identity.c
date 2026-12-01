#include "common.h"

int main(int argc, char **argv) {
  if (argc < 2 || !argv[1][0]) {
    fprintf(stderr, "Usage: omarchy-hyprland-monitor-identity OUTPUT\n");
    return 1;
  }
  const char *output = argv[1];
  const char *sh = getenv("XDG_STATE_HOME");
  char ws_path[640];
  if (sh && sh[0]) {
    snprintf(ws_path, sizeof(ws_path), "%s/omarchy/monitors/workspaces", sh);
  } else {
    snprintf(ws_path, sizeof(ws_path), "%s/.local/state/omarchy/monitors/workspaces",
             get_home());
  }

  char id[256] = "";
  FILE *fp = fopen(ws_path, "r");
  if (fp) {
    char line[1024];
    while (fgets(line, sizeof(line), fp)) {
      size_t l = strlen(line);
      while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = '\0';
      char *t1 = strchr(line, '\t');
      if (!t1) continue;
      char *c2 = t1 + 1;
      char *t2 = strchr(c2, '\t');
      if (!t2) continue;
      *t2 = '\0';
      if (strcmp(c2, output) == 0) {
        char *c3 = t2 + 1;
        char *t3 = strchr(c3, '\t');
        if (t3) *t3 = '\0';
        snprintf(id, sizeof(id), "%s", c3);
        break;
      }
    }
    fclose(fp);
  }

  if (!id[0]) {
    HyprMonitor mons[MAX_MONITORS];
    int n = hypr_get_monitors(true, mons, MAX_MONITORS);
    for (int i = 0; i < n; i++) {
      if (strcmp(mons[i].name, output) == 0 && mons[i].description[0]) {
        snprintf(id, sizeof(id), "%s", mons[i].description);
        break;
      }
    }
  }

  if (!id[0]) snprintf(id, sizeof(id), "%s", output);
  for (char *q = id; *q; q++) {
    if (*q == '\t' || *q == '\n') *q = ' ';
  }
  printf("%s\n", id);
  return 0;
}
