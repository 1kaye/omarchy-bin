/* [OMARCHY-CUSTOM-KEEP: custom-tool]
 * Non-upstream custom Hyprland helper (do not delete when syncing upstream bin).
 * full-width-toggle:
 * Toggle full-width window without locking focus navigation in Hyprland scrolling mode.
 * - On "scrolling" workspaces (tiled windows): toggles column width between configured
 *   scrolling:column_width and 1.0 via colresize (keeps fullscreen = 0 so directional
 *   navigation continues moving between windows normally).
 * - On other layouts ("dwindle", "floating") or floating windows: toggles maximized state.
 */
#include "common.h"

static void resolve_live_layout(char *out, size_t sz) {
  int ws_id = -1;
  char tiled[64] = "";

  char *ws_json = hypr_ipc_query(NULL, NULL, "j/activeworkspace");
  if (ws_json) {
    hypr_json_get_int(ws_json, "id", &ws_id);
    hypr_json_get_str(ws_json, "tiledLayout", tiled, sizeof(tiled));
    free(ws_json);
  }

  /* Live tiledLayout is authoritative for scrolling vs dwindle; state files only
   * distinguish Omarchy's virtual "floating" mode. */
  if (strcmp(tiled, "scrolling") == 0) {
    snprintf(out, sz, "scrolling");
    return;
  }

  if (ws_id >= 1) {
    char mode_buf[64] = "";
    hypr_layout_current_mode(ws_id, NULL, mode_buf, sizeof(mode_buf));
    if (strcmp(mode_buf, "floating") == 0) {
      snprintf(out, sz, "floating");
      return;
    }
  }

  snprintf(out, sz, "%s", tiled[0] ? tiled : "dwindle");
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
  double width = 0.5;
  char *opt = hypr_ipc_query(NULL, NULL, "j/getoption scrolling:column_width");
  if (opt) {
    double parsed = 0.0;
    if (hypr_json_get_double(opt, "float", &parsed) && parsed > 0.05 && parsed <= 1.0) {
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
  resolve_live_layout(layout, sizeof(layout));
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

  hypr_json_get_str(win_json, "address", addr, sizeof(addr));
  hypr_json_get_bool(win_json, "floating", &is_floating);
  hypr_json_get_int(win_json, "fullscreen", &fs_mode);
  hypr_json_get_int(win_json, "monitor", &win_mon);
  hypr_json_get_size_width(win_json, &win_w);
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
    if (def_w >= 0.85) def_w = 0.5;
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
