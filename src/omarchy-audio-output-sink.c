#include "common.h"

static void sink_name_from_id(const char *id, char *out, size_t out_sz) {
  out[0] = '\0';
  char *argv[] = {"pactl", "list", "sinks", "short", NULL};
  char *s = NULL;
  if (run_cmd_alloc(argv, 0, true, &s) == 0 && s) {
    char *sp = NULL;
    for (char *line = strtok_r(s, "\n", &sp); line; line = strtok_r(NULL, "\n", &sp)) {
      char c1[32], c2[256];
      if (sscanf(line, "%31s %255s", c1, c2) == 2 && strcmp(c1, id) == 0) {
        snprintf(out, out_sz, "%s", c2);
        break;
      }
    }
  }
  free(s);
}

static bool sink_exists_short(const char *name) {
  char *argv[] = {"pactl", "list", "sinks", "short", NULL};
  char *s = NULL;
  bool found = false;
  if (run_cmd_alloc(argv, 0, true, &s) == 0 && s) {
    char *sp = NULL;
    for (char *line = strtok_r(s, "\n", &sp); line; line = strtok_r(NULL, "\n", &sp)) {
      char c1[32], c2[256];
      if (sscanf(line, "%31s %255s", c1, c2) == 2 && strcmp(c2, name) == 0) {
        found = true;
        break;
      }
    }
  }
  free(s);
  return found;
}

int main(int argc, char **argv) {
  char sink_buf[256] = "";
  const char *sink = (argc >= 2 && argv[1][0]) ? argv[1] : NULL;
  if (!sink) {
    char *gd[] = {"pactl", "get-default-sink", NULL};
    run_cmd_capture(gd, sink_buf, sizeof(sink_buf));
    sink = sink_buf;
  }

  if (!sink[0] || strncmp(sink, "alsa_output.", 12) == 0 ||
      strncmp(sink, "bluez_output.", 13) == 0) {
    printf("%s\n", sink);
    return 0;
  }

  char output[256];
  if (strncmp(sink, "effect_input.", 13) == 0) {
    snprintf(output, sizeof(output), "effect_output.%s", sink + 13);
  } else {
    snprintf(output, sizeof(output), "%s", sink);
  }

  char selected[64] = "", fallback[64] = "";
  char *si_argv[] = {"pactl", "list", "sink-inputs", NULL};
  char *si_out = NULL;
  if (run_cmd_alloc(si_argv, 0, true, &si_out) == 0 && si_out) {
    char target[64] = "";
    char *sp = NULL;
    size_t sink_len = strlen(sink);
    for (char *line = strtok_r(si_out, "\n", &sp); line; line = strtok_r(NULL, "\n", &sp)) {
      if (strncmp(line, "Sink Input #", 12) == 0) {
        target[0] = '\0';
        continue;
      }
      const char *t = line;
      while (*t == ' ' || *t == '\t') t++;
      if (strncmp(t, "Sink:", 5) == 0) {
        sscanf(t + 5, " %63s", target);
      } else {
        const char *np = strstr(line, "node.name = \"");
        if (np) {
          np += 13;
          char nbuf[256];
          size_t nl = strlen(np);
          if (nl > 0 && np[nl - 1] == '"') nl--;
          if (nl >= sizeof(nbuf)) nl = sizeof(nbuf) - 1;
          memcpy(nbuf, np, nl);
          nbuf[nl] = '\0';
          if (target[0]) {
            if (strcmp(nbuf, output) == 0 ||
                (strcmp(output, sink) == 0 && strncmp(nbuf, sink, sink_len) == 0)) {
              snprintf(selected, sizeof(selected), "%s", target);
              break;
            }
            if (!fallback[0] && strncmp(nbuf, sink, sink_len) == 0) {
              snprintf(fallback, sizeof(fallback), "%s", target);
            }
          }
        } else if (strcmp(sink, "easyeffects_sink") == 0 && target[0] &&
                   strstr(line, "application.name = \"EasyEffects\"") != NULL) {
          snprintf(selected, sizeof(selected), "%s", target);
          break;
        }
      }
    }
  }
  free(si_out);

  const char *downstream = selected[0] ? selected : fallback;
  if (downstream[0]) {
    char resolved[256];
    sink_name_from_id(downstream, resolved, sizeof(resolved));
    if (resolved[0]) {
      printf("%s\n", resolved);
      return 0;
    }
  }

  if (strcmp(sink, "easyeffects_sink") == 0) {
    char linked[256] = "";
    char *pw[] = {"pw-link", "-l", NULL};
    char *pw_out = NULL;
    if (run_cmd_alloc(pw, 0, true, &pw_out) == 0 && pw_out) {
      char src[256] = "";
      char *sp = NULL;
      for (char *line = strtok_r(pw_out, "\n", &sp); line; line = strtok_r(NULL, "\n", &sp)) {
        if (line[0] != ' ' && line[0] != '\t') {
          snprintf(src, sizeof(src), "%s", line);
        } else {
          const char *arrow = strstr(line, "|->");
          if (arrow && strncmp(src, "ee_", 3) == 0) {
            char port[256];
            if (sscanf(arrow + 3, " %255s", port) == 1 &&
                (strncmp(port, "alsa_output.", 12) == 0 ||
                 strncmp(port, "bluez_output.", 13) == 0)) {
              char *pb = strstr(port, ":playback_");
              if (pb) {
                *pb = '\0';
                snprintf(linked, sizeof(linked), "%s", port);
                break;
              }
            }
          }
        }
      }
    }
    free(pw_out);

    if (!linked[0]) {
      const char *xch = getenv("XDG_CONFIG_HOME");
      char cfg_base[512], eerc[640];
      if (xch && xch[0]) snprintf(cfg_base, sizeof(cfg_base), "%s", xch);
      else snprintf(cfg_base, sizeof(cfg_base), "%s/.config", get_home());
      snprintf(eerc, sizeof(eerc), "%.500s/easyeffects/db/easyeffectsrc", cfg_base);
      FILE *fp = fopen(eerc, "r");
      if (fp) {
        char line[512];
        while (fgets(line, sizeof(line), fp)) {
          if (strncmp(line, "outputDevice=", 13) == 0) {
            char *v = line + 13;
            size_t vl = strlen(v);
            while (vl > 0 && (v[vl - 1] == '\n' || v[vl - 1] == '\r')) v[--vl] = '\0';
            if (v[0] && sink_exists_short(v)) {
              snprintf(linked, sizeof(linked), "%s", v);
            }
            break;
          }
        }
        fclose(fp);
      }
    }

    if (linked[0]) {
      printf("%s\n", linked);
      return 0;
    }
  }

  printf("%s\n", sink);
  return 0;
}
