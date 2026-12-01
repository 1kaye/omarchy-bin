#include "common.h"

static void emit_entry(const char *name, const char *fronted, int port_count,
                       bool available) {
  if (!name[0]) return;
  if (fronted[0] && strcmp(name, fronted) == 0) {
    printf("%s\t0\n", name);
  } else {
    printf("%s\t%d\n", name, (port_count == 0 || available) ? 1 : 0);
  }
}

int main(int argc, char **argv) {
  bool is_sources = (argc >= 2 && strcmp(argv[1], "sources") == 0);
  const char *kind = is_sources ? "sources" : "sinks";
  const char *header = is_sources ? "Source #" : "Sink #";
  size_t hlen = strlen(header);

  char fronted[256] = "";
  if (!is_sources) {
    char *ft[] = {"omarchy-audio-tuning", "fronted-sink", NULL};
    run_cmd_capture(ft, fronted, sizeof(fronted));
  }

  char *list_argv[] = {"pactl", "list", (char *)kind, NULL};
  char *out = NULL;
  if (run_cmd_alloc(list_argv, 0, true, &out) == 0 && out) {
    char name[256] = "";
    bool in_ports = false, available = false;
    int port_count = 0;

    char *sp = NULL;
    for (char *line = strtok_r(out, "\n", &sp); line; line = strtok_r(NULL, "\n", &sp)) {
      if (strncmp(line, header, hlen) == 0) {
        emit_entry(name, fronted, port_count, available);
        name[0] = '\0';
        in_ports = false;
        port_count = 0;
        available = false;
        continue;
      }

      const char *t = line;
      while (*t == ' ' || *t == '\t') t++;

      if (strncmp(t, "Name:", 5) == 0) {
        sscanf(t + 5, " %255s", name);
      } else if (strcmp(t, "Ports:") == 0) {
        in_ports = true;
      } else if (in_ports && strncmp(line, "\tActive Port:", 13) == 0) {
        in_ports = false;
      } else if (in_ports && line[0] == '\t' && line[1] == '\t') {
        port_count++;
        if (strstr(line, "not available") == NULL) available = true;
      }
    }
    emit_entry(name, fronted, port_count, available);
  }
  free(out);
  return 0;
}
