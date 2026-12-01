#include "common.h"

int main(int argc, char **argv) {
  if (argc < 3 || !argv[1][0] || !argv[2][0]) {
    fprintf(stderr, "Usage: omarchy-audio-input-set-default <node-id> <source-name>\n");
    return 1;
  }
  const char *node_id = argv[1];
  const char *source_name = argv[2];

  char *w_argv[] = {"wpctl", "set-default", (char *)node_id, NULL};
  run_cmd_capture(w_argv, NULL, 0);
  char *p_argv[] = {"pactl", "set-default-source", (char *)source_name, NULL};
  run_cmd_capture(p_argv, NULL, 0);

  char *list_argv[] = {"pactl", "list", "source-outputs", NULL};
  char *out = NULL;
  if (run_cmd_alloc(list_argv, 0, true, &out) == 0 && out) {
    char id[64] = "";
    bool is_filter = false;
    char *sp = NULL;
    for (char *line = strtok_r(out, "\n", &sp); line; line = strtok_r(NULL, "\n", &sp)) {
      if (strncmp(line, "Source Output #", 15) == 0) {
        if (id[0] && !is_filter) {
          char *mv[] = {"pactl", "move-source-output", id, (char *)source_name, NULL};
          run_cmd_capture(mv, NULL, 0);
        }
        snprintf(id, sizeof(id), "%.63s", line + 15);
        is_filter = false;
      } else {
        const char *t = line;
        while (*t == ' ' || *t == '\t') t++;
        if (strncmp(t, "node.link-group = ", 18) == 0) is_filter = true;
      }
    }
    if (id[0] && !is_filter) {
      char *mv[] = {"pactl", "move-source-output", id, (char *)source_name, NULL};
      run_cmd_capture(mv, NULL, 0);
    }
  }
  free(out);
  return 0;
}
