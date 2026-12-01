#include "common.h"

#define MAX_SINKS 64

typedef struct {
  int index;
  char name[256];
  char desc[256];
  char prop_desc[256];
  char vol_pct[32];
  int port_count;
  bool any_port_avail;
} AudioSink;

static const char *skip_ws(const char *p) {
  while (*p && isspace((unsigned char)*p)) p++;
  return p;
}

static const char *skip_json_value(const char *p) {
  p = skip_ws(p);
  if (*p == '"') {
    char dummy[8];
    p = parse_json_str(p, dummy, sizeof(dummy));
    return *p ? p + 1 : p;
  }
  if (*p == '{' || *p == '[') {
    char open_c = *p;
    char close_c = (open_c == '{') ? '}' : ']';
    int d = 0;
    bool in_s = false, esc = false;
    for (; *p; p++) {
      if (in_s) {
        if (esc) esc = false;
        else if (*p == '\\') esc = true;
        else if (*p == '"') in_s = false;
      } else {
        if (*p == '"') in_s = true;
        else if (*p == open_c) d++;
        else if (*p == close_c) {
          if (--d == 0) return p + 1;
        }
      }
    }
    return p;
  }
  while (*p && *p != ',' && *p != '}' && *p != ']') p++;
  return p;
}

static void sanitize_desc(char *s) {
  for (; *s; s++) {
    if (*s == '\t' || *s == '\r' || *s == '\n') *s = ' ';
  }
}

static int parse_pactl_sinks(const char *json, AudioSink *out, int max_out) {
  const char *p = skip_ws(json);
  if (*p != '[') return 0;
  p++;

  int count = 0;
  while (*p) {
    p = skip_ws(p);
    if (*p == ',') {
      p++;
      continue;
    }
    if (*p == ']' || *p == '\0') break;
    if (*p != '{') break;
    p++;

    AudioSink s;
    memset(&s, 0, sizeof(s));

    while (*p) {
      p = skip_ws(p);
      if (*p == ',') {
        p++;
        continue;
      }
      if (*p == '}' || *p == '\0') {
        if (*p == '}') p++;
        break;
      }
      if (*p != '"') {
        p++;
        continue;
      }

      char key[64];
      p = parse_json_str(p, key, sizeof(key));
      if (*p == '"') p++;
      p = skip_ws(p);
      if (*p != ':') continue;
      p = skip_ws(p + 1);

      if (strcmp(key, "index") == 0) {
        s.index = atoi(p);
        p = skip_json_value(p);
      } else if (strcmp(key, "name") == 0 && *p == '"') {
        p = parse_json_str(p, s.name, sizeof(s.name));
        if (*p == '"') p++;
      } else if (strcmp(key, "description") == 0 && *p == '"') {
        p = parse_json_str(p, s.desc, sizeof(s.desc));
        if (*p == '"') p++;
      } else if (strcmp(key, "properties") == 0 && *p == '{') {
        const char *end = skip_json_value(p);
        const char *q = strstr(p, "\"device.description\"");
        if (q && q < end) {
          q = skip_ws(q + 20);
          if (*q == ':') {
            q = skip_ws(q + 1);
            if (*q == '"') parse_json_str(q, s.prop_desc, sizeof(s.prop_desc));
          }
        }
        p = end;
      } else if (strcmp(key, "volume") == 0 && *p == '{') {
        const char *end = skip_json_value(p);
        const char *q = strstr(p, "\"value_percent\"");
        if (q && q < end) {
          q = skip_ws(q + 15);
          if (*q == ':') {
            q = skip_ws(q + 1);
            if (*q == '"') {
              parse_json_str(q, s.vol_pct, sizeof(s.vol_pct));
              size_t vl = strlen(s.vol_pct);
              if (vl > 0 && s.vol_pct[vl - 1] == '%') s.vol_pct[vl - 1] = '\0';
            }
          }
        }
        p = end;
      } else if (strcmp(key, "ports") == 0 && *p == '[') {
        const char *end = skip_json_value(p);
        const char *q = p + 1;
        while (q < end) {
          q = skip_ws(q);
          if (*q == '{') {
            const char *pend = skip_json_value(q);
            s.port_count++;
            const char *av = strstr(q, "\"availability\"");
            if (!av || av >= pend) {
              s.any_port_avail = true;
            } else {
              av = skip_ws(av + 14);
              if (*av == ':') {
                av = skip_ws(av + 1);
                char av_val[64] = "";
                if (*av == '"') parse_json_str(av, av_val, sizeof(av_val));
                if (strcmp(av_val, "not available") != 0) s.any_port_avail = true;
              }
            }
            q = pend;
          } else if (*q == ']' || *q == '\0') {
            break;
          } else {
            q++;
          }
        }
        p = end;
      } else {
        p = skip_json_value(p);
      }
    }

    if (s.name[0] && count < max_out) {
      out[count++] = s;
    }
  }
  return count;
}

int main(void) {
  char fronted[256] = "";
  char *ft[] = {"omarchy-audio-tuning", "fronted-sink", NULL};
  run_cmd_capture(ft, fronted, sizeof(fronted));

  char cur_sink[256] = "";
  char *gd[] = {"pactl", "get-default-sink", NULL};
  char *gd_out = NULL;
  if (run_cmd_alloc(gd, 2000, false, &gd_out) == 0 && gd_out) {
    snprintf(cur_sink, sizeof(cur_sink), "%s", gd_out);
  }
  free(gd_out);

  char *ls_argv[] = {"pactl", "-f", "json", "list", "sinks", NULL};
  char *json = NULL;
  AudioSink all[MAX_SINKS];
  int total = 0;
  if (run_cmd_alloc(ls_argv, 2000, true, &json) == 0 && json) {
    total = parse_pactl_sinks(json, all, MAX_SINKS);
  }
  free(json);

  AudioSink *avail[MAX_SINKS];
  int navail = 0;
  for (int i = 0; i < total; i++) {
    bool ok_port = (all[i].port_count == 0 || all[i].any_port_avail);
    bool ok_front = (!fronted[0] || strcmp(all[i].name, fronted) != 0);
    if (ok_port && ok_front) {
      avail[navail++] = &all[i];
    }
  }

  if (navail == 0) {
    char msg[256] = "";
    char *i18n[] = {"omarchy-i18n", "audio.noDevices", NULL};
    run_cmd_capture(i18n, msg, sizeof(msg));
    char *osd[] = {"omarchy-osd", "-m", msg, NULL};
    run_cmd_capture(osd, NULL, 0);
    return 1;
  }

  int cur_idx = -1;
  for (int i = 0; i < navail; i++) {
    if (strcmp(avail[i]->name, cur_sink) == 0) {
      cur_idx = i;
      break;
    }
  }
  AudioSink *next = avail[(cur_idx >= 0) ? ((cur_idx + 1) % navail) : 0];

  char desc[256];
  if (next->desc[0]) snprintf(desc, sizeof(desc), "%s", next->desc);
  else if (next->prop_desc[0]) snprintf(desc, sizeof(desc), "%s", next->prop_desc);
  else snprintf(desc, sizeof(desc), "%s", next->name);
  sanitize_desc(desc);

  char eff_sink[256] = "";
  char *eff_argv[] = {"omarchy-audio-output-sink", next->name, NULL};
  run_cmd_capture(eff_argv, eff_sink, sizeof(eff_sink));
  if (!eff_sink[0]) snprintf(eff_sink, sizeof(eff_sink), "%s", next->name);

  int next_vol = -1;
  char *gv[] = {"pactl", "get-sink-volume", eff_sink, NULL};
  char *vout = NULL;
  if (run_cmd_alloc(gv, 2000, true, &vout) == 0 && vout) {
    char *nl = strchr(vout, '\n');
    if (nl) *nl = '\0';
    char *pc = strchr(vout, '%');
    if (pc && pc > vout) {
      const char *st = pc - 1;
      while (st > vout && isdigit((unsigned char)st[-1])) st--;
      if (isdigit((unsigned char)*st)) next_vol = atoi(st);
    }
  }
  free(vout);
  if (next_vol < 0) {
    next_vol = next->vol_pct[0] ? atoi(next->vol_pct) : 0;
  }

  bool is_muted = false;
  char *gm[] = {"pactl", "get-sink-mute", eff_sink, NULL};
  char *mout = NULL;
  if (run_cmd_alloc(gm, 2000, true, &mout) == 0 && mout &&
      strstr(mout, "yes") != NULL) {
    is_muted = true;
  }
  free(mout);

  const char *icon_state = "high";
  if (is_muted || next_vol == 0) icon_state = "muted";
  else if (next_vol <= 33) icon_state = "low";
  else if (next_vol <= 66) icon_state = "medium";

  if (strcmp(next->name, cur_sink) != 0) {
    char idx_s[16];
    snprintf(idx_s, sizeof(idx_s), "%d", next->index);
    char *sd[] = {"omarchy-audio-output-set-default", idx_s, next->name, NULL};
    run_cmd_capture(sd, NULL, 0);
  }

  char icon[32];
  snprintf(icon, sizeof(icon), "volume-%s", icon_state);
  char *osd[] = {"omarchy-osd", "-i", icon, "-m", desc, NULL};
  run_cmd_capture(osd, NULL, 0);
  return 0;
}
