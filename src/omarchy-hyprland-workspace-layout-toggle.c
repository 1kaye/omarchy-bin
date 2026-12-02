/* [OMARCHY-CUSTOM-KEEP: custom-layout-cycle-and-floating-order]
 * omarchy-hyprland-workspace-layout-toggle:
 * Static C rewrite of /usr/share/omarchy/bin/omarchy-hyprland-workspace-layout-toggle
 * with intentional local customizations to keep across Omarchy updates:
 * 1. Custom cycle order: scrolling -> dwindle (tiling) -> floating.
 * 2. Preserves left-to-right window/column order when leaving floating mode.
 */
#include "common.h"

#define MAX_WS_WINDOWS 64

typedef struct {
  char address[32];
  int x;
  int y;
  bool floating;
  bool pinned;
} WsWin;

static bool parse_at_xy(const char *json, int *out_x, int *out_y) {
  const char *v = NULL;
  if (!hypr_json_find_key_top(json, "at", &v) || *v != '[') return false;
  v++;
  while (*v && isspace((unsigned char)*v)) v++;
  if (*v != '-' && !isdigit((unsigned char)*v)) return false;
  *out_x = atoi(v);
  const char *comma = strchr(v, ',');
  if (!comma) return false;
  comma++;
  while (*comma && isspace((unsigned char)*comma)) comma++;
  if (*comma != '-' && !isdigit((unsigned char)*comma)) return false;
  *out_y = atoi(comma);
  return true;
}

static int cmp_wswin_xy(const void *a, const void *b) {
  const WsWin *wa = (const WsWin *)a;
  const WsWin *wb = (const WsWin *)b;
  if (wa->x != wb->x) return (wa->x < wb->x) ? -1 : 1;
  if (wa->y != wb->y) return (wa->y < wb->y) ? -1 : 1;
  return 0;
}

static int collect_ws_windows(int ws_id, WsWin *out, int max_out) {
  char *clients = hypr_ipc_query(NULL, NULL, "j/clients");
  if (!clients) return 0;

  int count = 0;
  int depth = 0;
  const char *obj_start = NULL;

  for (const char *p = clients; *p; p++) {
    if (*p == '"') {
      p++;
      while (*p && *p != '"') {
        if (*p == '\\' && p[1]) p++;
        p++;
      }
      if (!*p) break;
      continue;
    }
    if (*p == '{') {
      if (depth == 0) obj_start = p;
      depth++;
    } else if (*p == '}') {
      if (depth > 0) depth--;
      if (depth == 0 && obj_start && count < max_out) {
        size_t len = (size_t)(p - obj_start + 1);
        char *slice = malloc(len + 1);
        if (slice) {
          memcpy(slice, obj_start, len);
          slice[len] = '\0';

          const char *ws_obj = NULL;
          int c_ws_id = -1;
          if (hypr_json_find_key_top(slice, "workspace", &ws_obj) &&
              *ws_obj == '{' &&
              hypr_json_get_int(ws_obj, "id", &c_ws_id) &&
              c_ws_id == ws_id) {
            WsWin w;
            memset(&w, 0, sizeof(w));
            hypr_json_get_str(slice, "address", w.address, sizeof(w.address));
            parse_at_xy(slice, &w.x, &w.y);
            hypr_json_get_bool(slice, "floating", &w.floating);
            hypr_json_get_bool(slice, "pinned", &w.pinned);
            if (w.address[0] && !w.pinned) {
              out[count++] = w;
            }
          }
          free(slice);
        }
        obj_start = NULL;
      }
    }
  }

  free(clients);
  if (count > 1) qsort(out, (size_t)count, sizeof(WsWin), cmp_wswin_xy);
  return count;
}

static void save_ws_order(int ws_id, const char *modes_dir) {
  WsWin wins[MAX_WS_WINDOWS];
  int n = collect_ws_windows(ws_id, wins, MAX_WS_WINDOWS);
  if (n < 2) return;

  mkdir_p(modes_dir);
  char order_file[640];
  snprintf(order_file, sizeof(order_file), "%s/%d.order", modes_dir, ws_id);
  int fd = open(order_file, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd < 0) return;
  for (int i = 0; i < n; i++) {
    if (!wins[i].floating) {
      dprintf(fd, "%s\n", wins[i].address);
    }
  }
  close(fd);
}

static int load_ws_order(int ws_id, const char *modes_dir,
                         char addrs[][32], int max_out) {
  char order_file[640];
  snprintf(order_file, sizeof(order_file), "%s/%d.order", modes_dir, ws_id);

  char buf[2048];
  bool loaded = read_small_file(order_file, buf, sizeof(buf));
  unlink(order_file);
  if (!loaded || !buf[0]) return 0;

  int count = 0;
  char *saveptr = NULL;
  for (char *tok = strtok_r(buf, "\r\n", &saveptr);
       tok && count < max_out;
       tok = strtok_r(NULL, "\r\n", &saveptr)) {
    if (tok[0]) {
      snprintf(addrs[count], 32, "%s", tok);
      count++;
    }
  }
  return count;
}

static void dispatch_cmd(const char *cmd) {
  char full[256];
  snprintf(full, sizeof(full), "dispatch %s", cmd);
  char *resp = hypr_ipc_query(NULL, NULL, full);
  free(resp);
}

static void restore_ws_order(int ws_id, const char *new_mode,
                             const char addrs[][32], int order_n,
                             const char *orig_focus) {
  if (order_n < 2) return;
  const char *swap_cmd = (strcmp(new_mode, "scrolling") == 0)
                             ? "hl.dsp.layout('swapcol l')"
                             : "hl.dsp.window.swap({ direction = \"l\" })";

  int want_rank = 0;
  for (int i = 0; i < order_n; i++) {
    WsWin cur[MAX_WS_WINDOWS];
    int cur_n = collect_ws_windows(ws_id, cur, MAX_WS_WINDOWS);

    /* Keep only tiled windows in positional rank order */
    int tiled_n = 0;
    for (int j = 0; j < cur_n; j++) {
      if (!cur[j].floating) cur[tiled_n++] = cur[j];
    }

    int pos = -1;
    for (int j = 0; j < tiled_n; j++) {
      if (strcmp(cur[j].address, addrs[i]) == 0) {
        pos = j;
        break;
      }
    }
    if (pos < 0) continue;

    while (pos > want_rank) {
      char focus_cmd[128];
      snprintf(focus_cmd, sizeof(focus_cmd),
               "hl.dsp.focus({ window = \"address:%s\" })", addrs[i]);
      dispatch_cmd(focus_cmd);
      dispatch_cmd(swap_cmd);
      pos--;
    }
    want_rank++;
  }

  if (orig_focus && orig_focus[0]) {
    char focus_cmd[128];
    snprintf(focus_cmd, sizeof(focus_cmd),
             "hl.dsp.focus({ window = \"address:%s\" })", orig_focus);
    dispatch_cmd(focus_cmd);
  }
}

static void notify_layout(const char *message) {
  char sh[512], state_file[640], last[64] = "0";
  omarchy_state_home(sh, sizeof(sh));
  snprintf(state_file, sizeof(state_file), "%s/omarchy/workspace-layout-notification", sh);

  if (read_small_file(state_file, last, sizeof(last))) {
    for (size_t i = 0; last[i]; i++) {
      if (!isdigit((unsigned char)last[i])) {
        snprintf(last, sizeof(last), "0");
        break;
      }
    }
    if (!last[0]) snprintf(last, sizeof(last), "0");
  }

  char out[64] = "";
  char *argv[] = {
      "omarchy-notification-send", "-p", "-r", last, "-g", "\xf3\xb1\x82\xac",
      (char *)message, NULL};
  if (run_cmd_capture(argv, out, sizeof(out)) == 0 && out[0]) {
    bool all_digits = true;
    for (size_t i = 0; out[i]; i++) {
      if (!isdigit((unsigned char)out[i])) {
        all_digits = false;
        break;
      }
    }
    if (all_digits) {
      char dir[600];
      snprintf(dir, sizeof(dir), "%s/omarchy", sh);
      mkdir_p(dir);
      int fd = open(state_file, O_WRONLY | O_CREAT | O_TRUNC, 0644);
      if (fd >= 0) {
        dprintf(fd, "%s\n", out);
        close(fd);
      }
    }
  }
}

static void get_i18n_msg(const char *key, const char *fallback, char *out, size_t sz) {
  out[0] = '\0';
  char *argv[] = {"omarchy-i18n", (char *)key, NULL};
  if (run_cmd_capture(argv, out, sz) != 0 || !out[0]) {
    snprintf(out, sz, "%s", fallback);
  }
}

static bool hyprbars_loaded(void) {
  char *plugins = hypr_ipc_query(NULL, NULL, "j/plugin list");
  if (!plugins) return false;
  bool has = (strstr(plugins, "\"hyprbars\"") != NULL);
  free(plugins);
  return has;
}

int main(int argc, char **argv) {
  signal(SIGPIPE, SIG_IGN);

  const char *target = (argc >= 2 && argv[1][0]) ? argv[1] : "next";
  if (strcmp(target, "next") != 0 && strcmp(target, "back") != 0 &&
      strcmp(target, "dwindle") != 0 && strcmp(target, "floating") != 0 &&
      strcmp(target, "scrolling") != 0) {
    fprintf(stderr, "Usage: omarchy-hyprland-workspace-layout-toggle [back|dwindle|floating|scrolling]\n");
    return 1;
  }

  int active_ws = -1;
  char current_mode[64];
  hypr_layout_current_mode(0, &active_ws, current_mode, sizeof(current_mode));
  if (active_ws < 1) return 1;

  const char *new_mode = NULL;
  if (strcmp(target, "next") == 0) {
    /* Cycle order: scrolling -> dwindle -> floating -> scrolling */
    if (strcmp(current_mode, "scrolling") == 0) new_mode = "dwindle";
    else if (strcmp(current_mode, "dwindle") == 0) new_mode = "floating";
    else new_mode = "scrolling";
  } else if (strcmp(target, "back") == 0) {
    /* Reverse cycle: scrolling -> floating -> dwindle -> scrolling */
    if (strcmp(current_mode, "scrolling") == 0) new_mode = "floating";
    else if (strcmp(current_mode, "floating") == 0) new_mode = "dwindle";
    else new_mode = "scrolling";
  } else {
    new_mode = target;
  }

  if (strcmp(new_mode, current_mode) == 0) return 0;

  char sh[512], modes_dir[600], mode_file[640], default_mode[64];
  omarchy_state_home(sh, sizeof(sh));
  snprintf(modes_dir, sizeof(modes_dir), "%s/omarchy/workspace-layouts", sh);
  snprintf(mode_file, sizeof(mode_file), "%s/%d.lua", modes_dir, active_ws);

  char saved_order[MAX_WS_WINDOWS][32];
  int saved_order_n = 0;
  char orig_focus[32] = "";

  if (strcmp(new_mode, "floating") == 0) {
    save_ws_order(active_ws, modes_dir);
  } else if (strcmp(current_mode, "floating") == 0) {
    char *aw = hypr_ipc_query(NULL, NULL, "j/activewindow");
    if (aw) {
      hypr_json_get_str(aw, "address", orig_focus, sizeof(orig_focus));
      free(aw);
    }
    saved_order_n = load_ws_order(active_ws, modes_dir, saved_order, MAX_WS_WINDOWS);
    if (saved_order_n == 0) {
      WsWin pre[MAX_WS_WINDOWS];
      int pre_n = collect_ws_windows(active_ws, pre, MAX_WS_WINDOWS);
      for (int i = 0; i < pre_n && saved_order_n < MAX_WS_WINDOWS; i++) {
        snprintf(saved_order[saved_order_n++], 32, "%s", pre[i].address);
      }
    }
  }

  char apply[160], eval_cmd[180];
  snprintf(apply, sizeof(apply),
           "o.workspace_mode({ workspace = \"%d\", mode = \"%s\" })",
           active_ws, new_mode);
  snprintf(eval_cmd, sizeof(eval_cmd), "eval %s", apply);

  bool applied = false;
  char *resp = hypr_ipc_query(NULL, NULL, eval_cmd);
  if (resp) {
    applied = (strncmp(resp, "ok", 2) == 0);
    free(resp);
  }

  if (applied && strcmp(current_mode, "floating") == 0 &&
      strcmp(new_mode, "floating") != 0 && saved_order_n >= 2) {
    restore_ws_order(active_ws, new_mode, saved_order, saved_order_n, orig_focus);
  }

  char set_msg[256], unsaved_msg[256];
  if (strcmp(new_mode, "dwindle") == 0) {
    get_i18n_msg("layout.workspaceTiling", "Tiling", set_msg, sizeof(set_msg));
    get_i18n_msg("layout.workspaceTilingUnsaved", "Tiling (unsaved)", unsaved_msg, sizeof(unsaved_msg));
  } else if (strcmp(new_mode, "scrolling") == 0) {
    get_i18n_msg("layout.workspaceScrolling", "Scrolling", set_msg, sizeof(set_msg));
    get_i18n_msg("layout.workspaceScrollingUnsaved", "Scrolling (unsaved)", unsaved_msg, sizeof(unsaved_msg));
  } else {
    get_i18n_msg("layout.workspaceFloating", "Floating", set_msg, sizeof(set_msg));
    get_i18n_msg("layout.workspaceFloatingUnsaved", "Floating (unsaved)", unsaved_msg, sizeof(unsaved_msg));
  }

  hypr_layout_default_mode(default_mode, sizeof(default_mode));

  if (!applied) {
    char reload_msg[256];
    get_i18n_msg("layout.needsReload", "Reload Hyprland", reload_msg, sizeof(reload_msg));
    notify_layout(reload_msg);
  } else if (strcmp(new_mode, default_mode) == 0 &&
             (unlink(mode_file) == 0 || errno == ENOENT)) {
    notify_layout(set_msg);
  } else {
    mkdir_p(modes_dir);
    int fd = open(mode_file, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) {
      dprintf(fd, "%s\n", apply);
      close(fd);
      notify_layout(set_msg);
    } else {
      notify_layout(unsaved_msg);
    }
  }

  if (applied) {
    char *ws_ref[] = {"omarchy-shell", "-q", "omarchy.workspaces", "refresh", NULL};
    char *dk_ref[] = {"omarchy-shell", "-q", "omarchy.dock", "refresh", NULL};
    run_cmd_capture(ws_ref, NULL, 0);
    run_cmd_capture(dk_ref, NULL, 0);

    if (strcmp(new_mode, "floating") == 0 && !hyprbars_loaded()) {
      char *rst[] = {"omarchy-restart-hyprctl", NULL};
      run_cmd_capture(rst, NULL, 0);
    }
  }

  return 0;
}
