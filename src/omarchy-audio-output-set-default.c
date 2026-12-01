#include "common.h"

int main(int argc, char **argv) {
  if (argc < 3 || !argv[1][0] || !argv[2][0]) {
    fprintf(stderr, "Usage: omarchy-audio-output-set-default <node-id> <sink-name>\n");
    return 1;
  }
  const char *node_id = argv[1];
  const char *sink_name = argv[2];

  char *w_argv[] = {"wpctl", "set-default", (char *)node_id, NULL};
  run_cmd_alloc(w_argv, 2000, false, NULL);
  char *p_argv[] = {"pactl", "set-default-sink", (char *)sink_name, NULL};
  run_cmd_alloc(p_argv, 2000, false, NULL);

  char *list_argv[] = {"pactl", "list", "sink-inputs", NULL};
  char *out = NULL;
  if (run_cmd_alloc(list_argv, 2000, true, &out) == 0 && out) {
    char id[64] = "";
    char *sp = NULL;
    for (char *line = strtok_r(out, "\n", &sp); line; line = strtok_r(NULL, "\n", &sp)) {
      if (strncmp(line, "Sink Input #", 12) == 0) {
        snprintf(id, sizeof(id), "%.63s", line + 12);
      } else if (id[0]) {
        const char *pos = strstr(line, "application.name = \"");
        if (pos) {
          pos += 20;
          size_t len = strlen(pos);
          if (len > 0 && pos[len - 1] == '"') len--;
          if (!(len == 11 && strncmp(pos, "EasyEffects", 11) == 0)) {
            char *mv[] = {"pactl", "move-sink-input", id, (char *)sink_name, NULL};
            run_cmd_alloc(mv, 2000, false, NULL);
          }
          id[0] = '\0';
        }
      }
    }
  }
  free(out);
  return 0;
}
