#include "shell_config.h"

static char g_user_cfg[PATH_MAX];
static char g_def_cfg[PATH_MAX];

static void fail(const char *msg) {
  fprintf(stderr, "omarchy-dock: %s\n", msg);
  exit(1);
}

static void usage(void) {
  printf("Usage: omarchy dock <command> [args...]\n\n"
         "  position [top|bottom|left|right]     Dock position; prints the current one\n"
         "                                       when given none\n"
         "  visibility [always|first-app|hidden|off]\n"
         "                                       When the dock is out: always, until the\n"
         "                                       workspace has a window, only while the\n"
         "                                       pointer is at its edge, or never; prints\n"
         "                                       the setting when given none\n"
         "  background [auto|glassy|none]        Dock background: glassy stands the\n"
         "                                       icons on a shelf that blurs what is\n"
         "                                       behind the dock, none leaves them\n"
         "                                       clear, and auto is clear until the\n"
         "                                       workspace has a window; prints the\n"
         "                                       setting when given none\n"
         "  pinned [<desktop-id>...]             Pinned desktop ids in dock order; prints\n"
         "                                       them one per line when given none\n"
         "  pin <desktop-id>                     Keep an app in the dock\n"
         "  unpin <desktop-id>                   Remove an app from the dock\n"
         "  defaults                             Restore the default dock settings and\n"
         "                                       pinned apps\n");
}

static JVal *resolved_pinned(const JVal *doc, const JVal *defs) {
  const JVal *p = NULL;
  if (doc && doc->type == J_OBJ) {
    JVal *dock = jobj_get(doc, "dock");
    if (dock && dock->type == J_OBJ) {
      JVal *dp = jobj_get(dock, "pinned");
      if (dp && dp->type != J_NULL) p = dp;
    }
  }
  if (!p && defs && defs->type == J_OBJ) {
    JVal *dock = jobj_get(defs, "dock");
    if (dock && dock->type == J_OBJ) p = jobj_get(dock, "pinned");
  }
  return (p && p->type == J_ARR) ? jval_clone(p) : j_arr();
}

static void read_visibility_str(char *out, size_t sz) {
  JVal *doc = load_shell_json(shell_config_source_file(g_user_cfg, g_def_cfg));
  const char *res = "first-app";
  if (doc && doc->type == J_OBJ) {
    JVal *dock = jobj_get(doc, "dock");
    if (dock && dock->type == J_OBJ) {
      JVal *vis = jobj_get(dock, "visibility");
      if (vis && vis->type == J_STR) {
        res = vis->u.s;
      } else {
        JVal *ah = jobj_get(dock, "autohide");
        if (ah && ah->type == J_BOOL && ah->u.b) res = "hidden";
      }
    }
  }
  snprintf(out, sz, "%s", res);
  jval_free(doc);
}

static void read_background_str(char *out, size_t sz) {
  JVal *doc = load_shell_json(shell_config_source_file(g_user_cfg, g_def_cfg));
  const char *res = "auto";
  if (doc && doc->type == J_OBJ) {
    JVal *dock = jobj_get(doc, "dock");
    if (dock && dock->type == J_OBJ) {
      JVal *bg = jobj_get(dock, "background");
      if (bg && bg->type == J_STR) {
        res = bg->u.s;
      } else {
        JVal *bd = jobj_get(dock, "backdrop");
        if (bd && bd->type == J_BOOL) res = bd->u.b ? "glassy" : "none";
      }
    }
  }
  snprintf(out, sz, "%s", res);
  jval_free(doc);
}

static bool sync_glass(void) {
  char bg[64], vis[64];
  read_background_str(bg, sizeof(bg));
  read_visibility_str(vis, sizeof(vis));
  if (!bg[0] || !vis[0]) return false;

  char sh[PATH_MAX], dir[PATH_MAX], flag[PATH_MAX];
  omarchy_state_home(sh, sizeof(sh));
  snprintf(dir, sizeof(dir), "%s/omarchy/toggles/hypr", sh);
  snprintf(flag, sizeof(flag), "%s/dock-glassy.lua", dir);

  if (strcmp(bg, "none") != 0 && strcmp(vis, "off") != 0) {
    if (file_exists(flag)) return true;
    char om[PATH_MAX], src[PATH_MAX];
    omarchy_dir(om, sizeof(om));
    snprintf(src, sizeof(src), "%s/default/hypr/toggles/dock-glassy.lua", om);
    char *txt = read_file_alloc(src, NULL);
    if (!txt) return false;
    bool wok = write_file_atomic(flag, txt, strlen(txt), 0644);
    free(txt);
    if (!wok) return false;
  } else {
    if (!file_exists(flag)) return true;
    if (unlink(flag) != 0) return false;
  }

  setenv("OMARCHY_RELOAD_SKIP_REPLACED", "1", 1);
  char *rav[] = {"omarchy-restart-hyprctl", NULL};
  return run_cmd_status(rav) == 0;
}

static void restore_minimized(void) {
  char *cj = hypr_ipc_query(NULL, NULL, "j/clients");
  if (!cj) return;
  JVal *arr = jparse(cj);
  free(cj);
  if (!arr || arr->type != J_ARR) {
    jval_free(arr);
    return;
  }
  for (size_t i = 0; i < arr->u.arr.count; i++) {
    JVal *c = arr->u.arr.items[i];
    if (!c || c->type != J_OBJ) continue;
    JVal *ws = jobj_get(c, "workspace");
    const char *wname = (ws && ws->type == J_OBJ) ? jobj_get_str(ws, "name", "") : "";
    if (strcmp(wname, "special:minimized") != 0) continue;
    const char *addr = jobj_get_str(c, "address", "");
    const char *target_ws = "";
    JVal *tags = jobj_get(c, "tags");
    if (tags && tags->type == J_ARR) {
      for (size_t t = 0; t < tags->u.arr.count; t++) {
        JVal *tv = tags->u.arr.items[t];
        if (tv && tv->type == J_STR &&
            strncmp(tv->u.s, "omarchy-minimized-from-", 23) == 0 &&
            is_numeric(tv->u.s + 23)) {
          target_ws = tv->u.s + 23;
          break;
        }
      }
    }
    char cmd[256];
    snprintf(cmd, sizeof(cmd),
             "dispatch hl.dsp.window.move({ workspace = \"%s\", follow = false, "
             "window = \"address:%s\" })",
             target_ws, addr);
    free(hypr_ipc_query(NULL, NULL, cmd));
  }
  jval_free(arr);
}

static void desktop_id(int argc, char **argv, char *out, size_t sz) {
  if (argc != 1) fail("takes a single desktop id");
  snprintf(out, sz, "%s", argv[0]);
  size_t l = strlen(out);
  if (l > 8 && strcmp(out + l - 8, ".desktop") == 0) out[l - 8] = '\0';
  if (!out[0]) fail("desktop id must not be empty");
}

static void cmd_position(int argc, char **argv) {
  if (argc == 0) {
    JVal *doc = load_shell_json(shell_config_source_file(g_user_cfg, g_def_cfg));
    const char *pos = "bottom";
    if (doc && doc->type == J_OBJ) {
      JVal *dock = jobj_get(doc, "dock");
      if (dock && dock->type == J_OBJ) pos = jobj_get_str(dock, "position", "bottom");
    }
    printf("%s\n", pos);
    jval_free(doc);
    return;
  }
  if (argc != 1) fail("position takes a single value");
  const char *pos = argv[0];
  if (strcmp(pos, "top") != 0 && strcmp(pos, "bottom") != 0 &&
      strcmp(pos, "left") != 0 && strcmp(pos, "right") != 0) {
    fail("position must be top, bottom, left, or right");
  }
  JVal *doc = normalize_shell_json(
      load_shell_json(shell_config_source_file(g_user_cfg, g_def_cfg)));
  JVal *dock = jobj_ensure_obj(doc, "dock");
  jobj_set(dock, "position", j_str(pos));
  if (!commit_shell_json(g_user_cfg, doc)) {
    jval_free(doc);
    fail("could not update shell config");
  }
  jval_free(doc);
  printf("Dock position set to %s\n", pos);
}

static void cmd_visibility(int argc, char **argv) {
  if (argc == 0) {
    char vis[64];
    read_visibility_str(vis, sizeof(vis));
    printf("%s\n", vis);
    return;
  }
  if (argc != 1) fail("visibility takes a single value");
  const char *vis = argv[0];
  if (strcmp(vis, "always") != 0 && strcmp(vis, "first-app") != 0 &&
      strcmp(vis, "hidden") != 0 && strcmp(vis, "off") != 0) {
    fail("visibility must be always, first-app, hidden, or off");
  }
  JVal *doc = normalize_shell_json(
      load_shell_json(shell_config_source_file(g_user_cfg, g_def_cfg)));
  JVal *dock = jobj_ensure_obj(doc, "dock");
  jobj_set(dock, "visibility", j_str(vis));
  jobj_del(dock, "autohide");
  if (!commit_shell_json(g_user_cfg, doc)) {
    jval_free(doc);
    fail("could not update shell config");
  }
  jval_free(doc);
  if (strcmp(vis, "off") == 0) restore_minimized();
  sync_glass();
  printf("Dock visibility set to %s\n", vis);
}

static void cmd_pinned(int argc, char **argv) {
  if (argc == 0) {
    JVal *doc = load_shell_json(shell_config_source_file(g_user_cfg, g_def_cfg));
    JVal *defs = load_shell_json(g_def_cfg);
    JVal *pin = resolved_pinned(doc, defs);
    for (size_t i = 0; i < pin->u.arr.count; i++) {
      JVal *v = pin->u.arr.items[i];
      if (v && v->type == J_STR) printf("%s\n", v->u.s);
    }
    jval_free(pin);
    jval_free(doc);
    jval_free(defs);
    return;
  }

  JVal *arr = j_arr();
  for (int i = 0; i < argc; i++) {
    char id[256];
    desktop_id(1, &argv[i], id, sizeof(id));
    if (!jarr_contains_str(arr, id)) jarr_push(arr, j_str(id));
  }
  JVal *doc = normalize_shell_json(
      load_shell_json(shell_config_source_file(g_user_cfg, g_def_cfg)));
  JVal *dock = jobj_ensure_obj(doc, "dock");
  jobj_set(dock, "pinned", arr);
  if (!commit_shell_json(g_user_cfg, doc)) {
    jval_free(doc);
    fail("could not update shell config");
  }
  jval_free(doc);
  printf("Set the apps pinned to the dock\n");
}

static void cmd_pin(int argc, char **argv) {
  char id[256];
  desktop_id(argc, argv, id, sizeof(id));
  JVal *doc = normalize_shell_json(
      load_shell_json(shell_config_source_file(g_user_cfg, g_def_cfg)));
  JVal *defs = load_shell_json(g_def_cfg);
  JVal *pin = resolved_pinned(doc, defs);
  jval_free(defs);
  if (!jarr_contains_str(pin, id)) jarr_push(pin, j_str(id));
  JVal *dock = jobj_ensure_obj(doc, "dock");
  jobj_set(dock, "pinned", pin);
  if (!commit_shell_json(g_user_cfg, doc)) {
    jval_free(doc);
    fail("could not update shell config");
  }
  jval_free(doc);
  printf("Pinned %s to the dock\n", id);
}

static void cmd_unpin(int argc, char **argv) {
  char id[256];
  desktop_id(argc, argv, id, sizeof(id));
  JVal *doc = normalize_shell_json(
      load_shell_json(shell_config_source_file(g_user_cfg, g_def_cfg)));
  JVal *defs = load_shell_json(g_def_cfg);
  JVal *pin = resolved_pinned(doc, defs);
  jval_free(defs);

  size_t wr = 0;
  for (size_t i = 0; i < pin->u.arr.count; i++) {
    JVal *v = pin->u.arr.items[i];
    if (v && v->type == J_STR && strcmp(v->u.s, id) == 0) jval_free(v);
    else pin->u.arr.items[wr++] = v;
  }
  pin->u.arr.count = wr;

  JVal *dock = jobj_ensure_obj(doc, "dock");
  jobj_set(dock, "pinned", pin);
  if (!commit_shell_json(g_user_cfg, doc)) {
    jval_free(doc);
    fail("could not update shell config");
  }
  jval_free(doc);
  printf("Unpinned %s from the dock\n", id);
}

static void cmd_background(int argc, char **argv) {
  if (argc == 0) {
    char bg[64];
    read_background_str(bg, sizeof(bg));
    printf("%s\n", bg);
    return;
  }
  if (argc != 1) fail("background takes a single value");
  const char *bg = argv[0];
  if (strcmp(bg, "auto") != 0 && strcmp(bg, "glassy") != 0 &&
      strcmp(bg, "none") != 0) {
    fail("background must be auto, glassy, or none");
  }
  JVal *doc = normalize_shell_json(
      load_shell_json(shell_config_source_file(g_user_cfg, g_def_cfg)));
  JVal *dock = jobj_ensure_obj(doc, "dock");
  jobj_set(dock, "background", j_str(bg));
  jobj_del(dock, "backdrop");
  if (!commit_shell_json(g_user_cfg, doc)) {
    jval_free(doc);
    fail("could not update shell config");
  }
  jval_free(doc);
  sync_glass();
  printf("Dock background set to %s\n", bg);
}

static void cmd_defaults(int argc) {
  if (argc != 0) fail("defaults does not take arguments");
  JVal *doc = normalize_shell_json(
      load_shell_json(shell_config_source_file(g_user_cfg, g_def_cfg)));
  JVal *defs = load_shell_json(g_def_cfg);
  if (!defs || defs->type != J_OBJ || !jobj_get(defs, "dock")) {
    jval_free(doc);
    jval_free(defs);
    fail("could not update shell config");
  }
  jobj_set(doc, "dock", jval_clone(jobj_get(defs, "dock")));
  jval_free(defs);
  if (!commit_shell_json(g_user_cfg, doc)) {
    jval_free(doc);
    fail("could not update shell config");
  }
  jval_free(doc);
  sync_glass();
  printf("Dock restored to defaults\n");
}

int main(int argc, char **argv) {
  shell_config_paths(g_user_cfg, sizeof(g_user_cfg), g_def_cfg,
                     sizeof(g_def_cfg));

  const char *cmd = (argc >= 2) ? argv[1] : "";
  int rem_c = (argc >= 2) ? argc - 2 : 0;
  char **rem_v = (argc >= 2) ? argv + 2 : argv + argc;

  if (strcmp(cmd, "position") == 0) cmd_position(rem_c, rem_v);
  else if (strcmp(cmd, "visibility") == 0) cmd_visibility(rem_c, rem_v);
  else if (strcmp(cmd, "background") == 0) cmd_background(rem_c, rem_v);
  else if (strcmp(cmd, "sync-glass") == 0) {
    if (!sync_glass()) fail("could not change the blur behind the dock");
  } else if (strcmp(cmd, "pinned") == 0) cmd_pinned(rem_c, rem_v);
  else if (strcmp(cmd, "pin") == 0) cmd_pin(rem_c, rem_v);
  else if (strcmp(cmd, "unpin") == 0) cmd_unpin(rem_c, rem_v);
  else if (strcmp(cmd, "defaults") == 0) cmd_defaults(rem_c);
  else if (strcmp(cmd, "-h") == 0 || strcmp(cmd, "--help") == 0 ||
           strcmp(cmd, "help") == 0) {
    usage();
  } else {
    usage();
    return 1;
  }
  return 0;
}
