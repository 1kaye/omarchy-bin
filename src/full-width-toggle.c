/*
 * full-width-toggle:
 * Toggle full-width window without locking focus navigation in Hyprland scrolling mode.
 * - On "scrolling" workspaces (tiled windows): toggles column width between configured
 *   scrolling:column_width (e.g. 0.49) and 1.0 via colresize (keeps fullscreen = 0 so
 *   SUPER+LEFT/RIGHT/UP/DOWN continue switching windows normally).
 * - On other layouts ("dwindle", "floating") or floating windows: toggles maximized state.
 */
#include "common.h"

static bool json_find_key(const char *json, const char *key, const char **val_out) {
  size_t klen = strlen(key);
  int depth = 0;
  for (const char *p = json; *p; p++) {
    char c = *p;
    if (c == '{') {
      depth++;
      continue;
    }
    if (c == '}') {
      if (depth > 0) depth--;
      continue;
    }
    if (c == '"') {
      const char *ks = p + 1;
      const char *ke = ks;
      while (*ke && *ke != '"') {
        if (*ke == '\\' && ke[1]) ke++;
        ke++;
      }
      size_t kl = (size_t)(ke - ks);
      const char *a = *ke ? ke + 1 : ke;
      while (*a && isspace((unsigned char)*a)) a++;
      if (depth == 1 && *a == ':' && kl == klen && strncmp(ks, key, klen) == 0) {
        a++;
        while (*a && isspace((unsigned char)*a)) a++;
        *val_out = a;
        return true;
      }
      p = *ke ? ke : ke - 1;
    }
  }
  return false;
}

static bool json_get_int_field(const char *json, const char *key, int *out) {
  const char *v = NULL;
  if (!json_find_key(json, key, &v)) return false;
  if (*v != '-' && !isdigit((unsigned char)*v)) return false;
  *out = atoi(v);
  return true;
}

static bool json_get_double_field(const char *json, const char *key, double *out) {
  const char *v = NULL;
  if (!json_find_key(json, key, &v)) return false;
  if (*v != '-' && !isdigit((unsigned char)*v)) return false;
  *out = strtod(v, NULL);
  return true;
}

static bool json_get_bool_field(const char *json, const char *key, bool *out) {
  const char *v = NULL;
  if (!json_find_key(json, key, &v)) return false;
  if (strncmp(v, "true", 4) == 0) {
    *out = true;
    return true;
  }
  if (strncmp(v, "false", 5) == 0) {
    *out = false;
    return true;
  }
  return false;
}

static bool json_get_str_field(const char *json, const char *key, char *out, size_t sz) {
  const char *v = NULL;
  if (!json_find_key(json, key, &v) || *v != '"') return false;
  parse_json_str(v, out, sz);
  return true;
}

static bool json_get_size_width(const char *json, int *out_w) {
  const char *v = NULL;
  if (!json_find_key(json, "size", &v) || *v != '[') return false;
  v++;
  while (*v && isspace((unsigned char)*v)) v++;
  if (!isdigit((unsigned char)*v) && *v != '-') return false;
  *out_w = atoi(v);
  return true;
}

static bool read_layout_mode_file(const char *path, char *out, size_t sz) {
  char buf[512];
  if (!read_small_file(path, buf, sizeof(buf))) return false;
  const char *m = strstr(buf, "mode");
  if (!m) return false;
  m = strchr(m, '"');
  if (!m) return false;
  m++;
  size_t i = 0;
  while (m[i] && m[i] != '"' && isalpha((unsigned char)m[i]) && i + 1 < sz) {
    out[i] = m[i];
    i++;
  }
  out[i] = '\0';
  return i > 0;
}

static void resolve_current_layout(char *out, size_t sz) {
  out[0] = '\0';
  int ws_id = -1;
  char tiled[64] = "";

  char *ws_json = hypr_ipc_query(NULL, NULL, "j/activeworkspace");
  if (ws_json) {
    json_get_int_field(ws_json, "id", &ws_id);
    json_get_str_field(ws_json, "tiledLayout", tiled, sizeof(tiled));
    free(ws_json);
  }

  /* Live tiledLayout from Hyprland is authoritative for scrolling vs dwindle.
   * State files only distinguish Omarchy's virtual "floating" mode (which reports
   * tiledLayout="dwindle" to Hyprland). */
  if (strcmp(tiled, "scrolling") == 0) {
    snprintf(out, sz, "scrolling");
    return;
  }

  if (ws_id >= 1) {
    const char *state_home = getenv("XDG_STATE_HOME");
    char base[512];
    if (state_home && state_home[0]) {
      snprintf(base, sizeof(base), "%s/omarchy/workspace-layouts", state_home);
    } else {
      snprintf(base, sizeof(base), "%s/.local/state/omarchy/workspace-layouts", get_home());
    }

    char mode_buf[64] = "";
    char file[640];
    snprintf(file, sizeof(file), "%s/%d.lua", base, ws_id);
    if (!read_layout_mode_file(file, mode_buf, sizeof(mode_buf))) {
      snprintf(file, sizeof(file), "%s/default.lua", base);
      read_layout_mode_file(file, mode_buf, sizeof(mode_buf));
    }
    if (strcmp(mode_buf, "floating") == 0) {
      snprintf(out, sz, "floating");
      return;
    }
  }

  if (tiled[0]) {
    snprintf(out, sz, "%s", tiled);
  } else {
    snprintf(out, sz, "dwindle");
  }
}

static void hypr_dispatch_lua_or_raw(const char *lua_cmd, const char *raw_cmd) {
  char full[512];
  snprintf(full, sizeof(full), "dispatch %s", lua_cmd);
  char *resp = hypr_ipc_query(NULL, NULL, full);
  if (resp) {
    bool ok = (strncmp(resp, "ok", 2) == 0);
    free(resp);
    if (ok) return;
  }
  if (raw_cmd && raw_cmd[0]) {
    snprintf(full, sizeof(full), "dispatch %s", raw_cmd);
    resp = hypr_ipc_query(NULL, NULL, full);
    free(resp);
  }
}

static double get_default_column_width(void) {
  double width = 0.49;
  char *opt = hypr_ipc_query(NULL, NULL, "j/getoption scrolling:column_width");
  if (opt) {
    double parsed = 0.0;
    if (json_get_double_field(opt, "float", &parsed) && parsed > 0.05 && parsed <= 1.0) {
      width = parsed;
    }
    free(opt);
  }
  return width;
}

static double get_monitor_logical_width(int monitor_id) {
  HyprMonitor mons[MAX_MONITORS];
  int count = hypr_get_monitors(false, mons, MAX_MONITORS);
  if (count <= 0) return 0.0;

  const HyprMonitor *target = NULL;
  for (int i = 0; i < count; i++) {
    if (mons[i].id == monitor_id) {
      target = &mons[i];
      break;
    }
    if (mons[i].focused && !target) target = &mons[i];
  }
  if (!target) target = &mons[0];

  int raw_w = (target->transform % 2 == 1) ? target->height : target->width;
  double scale = (target->scaleVal > 0.1) ? target->scaleVal : 1.0;
  return (double)raw_w / scale;
}

int main(int argc, char **argv) {
  signal(SIGPIPE, SIG_IGN);
  bool debug = (argc > 1 && strcmp(argv[1], "--debug") == 0);

  char layout[64];
  resolve_current_layout(layout, sizeof(layout));
  if (debug) fprintf(stderr, "layout=%s\n", layout);

  if (strcmp(layout, "scrolling") != 0) {
    hypr_dispatch_lua_or_raw(
        "hl.dsp.window.fullscreen({ mode = \"maximized\" })",
        "fullscreen 1");
    return 0;
  }

  char *win_json = hypr_ipc_query(NULL, NULL, "j/activewindow");
  if (!win_json) return 0;

  char addr[64] = "";
  bool is_floating = false;
  int fs_mode = 0;
  int win_mon = -1;
  int win_w = 0;

  json_get_str_field(win_json, "address", addr, sizeof(addr));
  json_get_bool_field(win_json, "floating", &is_floating);
  json_get_int_field(win_json, "fullscreen", &fs_mode);
  json_get_int_field(win_json, "monitor", &win_mon);
  json_get_size_width(win_json, &win_w);
  free(win_json);

  if (!addr[0]) return 0;

  if (fs_mode != 0) {
    hypr_dispatch_lua_or_raw(
        "hl.dsp.window.fullscreen({ mode = \"maximized\", action = \"unset\" })",
        "fullscreen 0");
    return 0;
  }

  if (is_floating) {
    hypr_dispatch_lua_or_raw(
        "hl.dsp.window.fullscreen({ mode = \"maximized\" })",
        "fullscreen 1");
    return 0;
  }

  double mon_w = get_monitor_logical_width(win_mon);
  bool is_full = (mon_w > 0.0 && win_w > 0 && (double)win_w >= mon_w * 0.85);
  if (debug) {
    fprintf(stderr, "addr=%s mon=%d mon_w=%.1f win_w=%d is_full=%d\n",
            addr, win_mon, mon_w, win_w, is_full ? 1 : 0);
  }

  if (is_full) {
    double def_w = get_default_column_width();
    if (def_w >= 0.85) def_w = 0.49;
    char lua_cmd[128], raw_cmd[128];
    snprintf(lua_cmd, sizeof(lua_cmd), "hl.dsp.layout('colresize %.4g')", def_w);
    snprintf(raw_cmd, sizeof(raw_cmd), "layoutmsg colresize %.4g", def_w);
    hypr_dispatch_lua_or_raw(lua_cmd, raw_cmd);
  } else {
    hypr_dispatch_lua_or_raw(
        "hl.dsp.layout('colresize 1.0')",
        "layoutmsg colresize 1.0");
  }

  return 0;
}
