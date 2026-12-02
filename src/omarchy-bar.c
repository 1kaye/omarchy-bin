#include "shell_config.h"

static char g_user_cfg[PATH_MAX];
static char g_def_cfg[PATH_MAX];

static void fail(const char *msg) {
  fprintf(stderr, "omarchy-bar: %s\n", msg);
  exit(1);
}

static void usage(void) {
  printf("Usage: omarchy bar <command> [args...]\n\n"
         "  use <id>                             Use a bar option as the active bar\n"
         "  reset                                Return to the built-in Omarchy bar\n"
         "  defaults                             Restore the default bar and service widgets\n"
         "  position [top|bottom|left|right]     Bar position; prints the current one\n"
         "                                       when given none\n"
         "  background [opaque|glassy|none|cycle]\n"
         "                                       Bar background: glassy shows what is\n"
         "                                       behind the bar blurred, cycle steps\n"
         "                                       none, glassy, opaque; prints the\n"
         "                                       current one when given none\n"
         "  put <id> [placement]                 Put a widget on the bar, leaving one\n"
         "                                       that is already there where it is\n"
         "  move <id> [placement]                Move a widget within or between sections\n"
         "  set <id> <key> <value> [--json] [placement]\n"
         "                                       Set a per-widget option\n"
         "  get <id> <key>                       Print a per-widget option\n\n"
         "Placement:\n"
         "  --section <section>                  Target section: left, centerBegin,\n"
         "                                       center, centerEnd, tray, or right;\n"
         "                                       tray is the tray's drawer\n"
         "  --index <n>                          Target index\n"
         "  --before <id>                        Insert before a widget\n"
         "  --after <id>                         Insert after a widget\n"
         "  --from-section <section>             Source section\n"
         "  --from-index <n>                     Source index\n\n"
         "The center section is the box in the middle of the bar: its widgets are\n"
         "centered as one group. centerBegin and centerEnd hang off the box's two edges.\n\n"
         "Enable and disable widgets with 'omarchy plugin enable' and\n"
         "'omarchy plugin disable'.\n\n"
         "'put' places a widget the way 'plugin enable' does, but leaves one that is\n"
         "already on the bar where it is, and falls back to the widget's usual spot when\n"
         "--before / --after names a widget the bar does not carry.\n\n"
         "Examples:\n"
         "  omarchy bar use local.neon-bar\n"
         "  omarchy bar put omarchy.keyboard-layout --after omarchy.clock\n"
         "  omarchy bar move omarchy.media left\n"
         "  omarchy bar move omarchy.weather --section centerBegin --index 0\n"
         "  omarchy bar set omarchy.clock format HH:mm\n");
}

static bool valid_section(const char *s) {
  return strcmp(s, "left") == 0 || strcmp(s, "centerBegin") == 0 ||
         strcmp(s, "center") == 0 || strcmp(s, "centerEnd") == 0 ||
         strcmp(s, "tray") == 0 || strcmp(s, "right") == 0;
}

static void validate_section(const char *s) {
  if (!valid_section(s)) {
    fail("section must be left, centerBegin, center, centerEnd, tray, or right");
  }
}

static void validate_index(const char *s) {
  if (!is_numeric(s)) fail("index must be a non-negative integer");
}

typedef struct {
  const char *section;
  const char *index;
  const char *before;
  const char *after;
  const char *from_section;
  const char *from_index;
} Placement;

static void parse_placement(int argc, char **argv, Placement *pl) {
  memset(pl, 0, sizeof(*pl));
  for (int i = 0; i < argc;) {
    if (strcmp(argv[i], "--section") == 0) {
      pl->section = (i + 1 < argc) ? argv[i + 1] : "";
      validate_section(pl->section);
      i += 2;
    } else if (strcmp(argv[i], "--index") == 0) {
      pl->index = (i + 1 < argc) ? argv[i + 1] : "";
      validate_index(pl->index);
      i += 2;
    } else if (strcmp(argv[i], "--before") == 0) {
      pl->before = (i + 1 < argc) ? argv[i + 1] : "";
      if (!pl->before[0]) fail("--before requires a widget id");
      i += 2;
    } else if (strcmp(argv[i], "--after") == 0) {
      pl->after = (i + 1 < argc) ? argv[i + 1] : "";
      if (!pl->after[0]) fail("--after requires a widget id");
      i += 2;
    } else if (strcmp(argv[i], "--from-section") == 0) {
      pl->from_section = (i + 1 < argc) ? argv[i + 1] : "";
      validate_section(pl->from_section);
      i += 2;
    } else if (strcmp(argv[i], "--from-index") == 0) {
      pl->from_index = (i + 1 < argc) ? argv[i + 1] : "";
      validate_index(pl->from_index);
      i += 2;
    } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
      usage();
      exit(0);
    } else {
      char msg[256];
      snprintf(msg, sizeof(msg), "unknown option: %s", argv[i]);
      fail(msg);
    }
  }
  if (pl->before && pl->before[0] && pl->after && pl->after[0]) {
    fail("use only one of --before or --after");
  }
}

static char *placement_json(const Placement *pl) {
  JVal *o = j_obj();
  if (pl->section && pl->section[0]) jobj_set(o, "section", j_str(pl->section));
  if (pl->index && pl->index[0]) jobj_set(o, "index", j_int(atoll(pl->index)));
  if (pl->before && pl->before[0]) jobj_set(o, "before", j_str(pl->before));
  if (pl->after && pl->after[0]) jobj_set(o, "after", j_str(pl->after));
  if (pl->from_section && pl->from_section[0])
    jobj_set(o, "fromSection", j_str(pl->from_section));
  if (pl->from_index && pl->from_index[0])
    jobj_set(o, "fromIndex", j_int(atoll(pl->from_index)));
  char *s = jdump_alloc(o, false, false, NULL);
  jval_free(o);
  return s;
}

static JVal *get_catalog(void) {
  char *av[] = {"omarchy-plugin-catalog", NULL};
  char *out = NULL;
  if (run_cmd_alloc(av, 3000, false, &out) != 0 || !out) {
    free(out);
    return NULL;
  }
  JVal *cat = jparse(out);
  free(out);
  return cat;
}

static bool bar_option_exists(const char *id) {
  JVal *cat = get_catalog();
  if (!cat || cat->type != J_ARR) {
    jval_free(cat);
    return false;
  }
  bool ok = false;
  for (size_t i = 0; i < cat->u.arr.count; i++) {
    JVal *it = cat->u.arr.items[i];
    if (!it || it->type != J_OBJ) continue;
    if (strcmp(jobj_get_str(it, "id", ""), id) != 0) continue;
    JVal *kinds = jobj_get(it, "kinds");
    JVal *bp = jobj_get(it, "barPath");
    if (kinds && jarr_contains_str(kinds, "bar") && bp && bp->type != J_NULL) {
      ok = true;
      break;
    }
  }
  jval_free(cat);
  return ok;
}

static void current_background(char *out, size_t sz) {
  JVal *doc = load_shell_json(shell_config_source_file(g_user_cfg, g_def_cfg));
  const char *res = "none";
  if (doc && doc->type == J_OBJ) {
    JVal *bar = jobj_get(doc, "bar");
    if (bar && bar->type == J_OBJ) {
      JVal *bg = jobj_get(bar, "background");
      if (bg && bg->type == J_STR) {
        res = bg->u.s;
      } else {
        JVal *tr = jobj_get(bar, "transparent");
        if (tr && tr->type == J_BOOL && !tr->u.b) res = "opaque";
      }
    }
  }
  snprintf(out, sz, "%s", res);
  jval_free(doc);
}

static bool sync_glass(void) {
  char bg[64];
  current_background(bg, sizeof(bg));

  char sh[PATH_MAX], dir[PATH_MAX], flag[PATH_MAX];
  omarchy_state_home(sh, sizeof(sh));
  snprintf(dir, sizeof(dir), "%s/omarchy/toggles/hypr", sh);
  snprintf(flag, sizeof(flag), "%s/bar-glassy.lua", dir);

  if (strcmp(bg, "glassy") == 0) {
    if (file_exists(flag)) return true;
    char om[PATH_MAX], src[PATH_MAX];
    omarchy_dir(om, sizeof(om));
    snprintf(src, sizeof(src), "%s/default/hypr/toggles/bar-glassy.lua", om);
    char *txt = read_file_alloc(src, NULL);
    if (!txt) return false;
    bool wok = write_file_atomic(flag, txt, strlen(txt), 0644);
    free(txt);
    if (!wok) return false;
  } else {
    if (!file_exists(flag)) return true;
    if (unlink(flag) != 0) return false;
  }

  char *rav[] = {"omarchy-restart-hyprctl", NULL};
  return run_cmd_status(rav) == 0;
}

static void cmd_use(int argc, char **argv) {
  if (argc < 1 || !argv[0][0]) fail("bar option id is required");
  if (argc != 1) fail("use takes a single bar option id");
  const char *plugin = argv[0];
  if (strcmp(plugin, "default") == 0 || strcmp(plugin, "built-in") == 0) {
    plugin = "omarchy.bar";
  }
  if (!bar_option_exists(plugin)) {
    char msg[256];
    snprintf(msg, sizeof(msg),
             "%s is not a known bar option; run 'omarchy plugin list'", plugin);
    fail(msg);
  }

  JVal *doc = normalize_shell_json(
      load_shell_json(shell_config_source_file(g_user_cfg, g_def_cfg)));
  JVal *bar = jobj_ensure_obj(doc, "bar");
  if (strcmp(plugin, "omarchy.bar") == 0) jobj_del(bar, "id");
  else jobj_set(bar, "id", j_str(plugin));

  if (!commit_shell_json(g_user_cfg, doc)) {
    jval_free(doc);
    fail("could not update shell config");
  }
  jval_free(doc);
  printf("Using %s as the active bar\n", plugin);
}

static void bar_widget_default_section(const JVal *cat, const char *id,
                                       char *out, size_t sz) {
  snprintf(out, sz, "centerEnd");
  if (!cat || cat->type != J_ARR) return;
  for (size_t i = 0; i < cat->u.arr.count; i++) {
    JVal *it = cat->u.arr.items[i];
    if (!it || it->type != J_OBJ) continue;
    if (strcmp(jobj_get_str(it, "id", ""), id) != 0) continue;
    JVal *bw = jobj_get(it, "barWidget");
    if (bw && bw->type == J_OBJ) {
      const char *ds = jobj_get_str(bw, "defaultSection", "centerEnd");
      if (strcmp(ds, "left") == 0 || strcmp(ds, "centerBegin") == 0 ||
          strcmp(ds, "centerEnd") == 0 || strcmp(ds, "tray") == 0 ||
          strcmp(ds, "right") == 0) {
        snprintf(out, sz, "%s", ds);
      }
    }
    break;
  }
}

static const char *entry_id(const JVal *v) {
  if (!v) return "";
  if (v->type == J_OBJ) return jobj_get_str(v, "id", "");
  if (v->type == J_STR) return v->u.s;
  return "";
}

static const char *anchor_for(const char *section) {
  if (strcmp(section, "left") == 0) return "omarchy.workspaces";
  if (strcmp(section, "centerEnd") == 0) return "omarchy.weather";
  if (strcmp(section, "right") == 0) return "omarchy.tray";
  return "";
}

static void cmd_defaults(int argc) {
  if (argc != 0) fail("defaults does not take arguments");

  JVal *cat = get_catalog();
  static const char *const svcs[] = {"dropbox", "tailscale"};
  char w_ids[2][64], w_secs[2][32];
  int nw = 0;
  for (int i = 0; i < 2; i++) {
    char cmd[64];
    snprintf(cmd, sizeof(cmd), "omarchy-runs-%s", svcs[i]);
    char *av[] = {cmd, NULL};
    if (run_cmd_alloc(av, 2000, false, NULL) == 0) {
      snprintf(w_ids[nw], sizeof(w_ids[nw]), "omarchy.%s", svcs[i]);
      bar_widget_default_section(cat, w_ids[nw], w_secs[nw], sizeof(w_secs[nw]));
      nw++;
    }
  }
  jval_free(cat);

  JVal *doc = normalize_shell_json(
      load_shell_json(shell_config_source_file(g_user_cfg, g_def_cfg)));
  JVal *defs = load_shell_json(g_def_cfg);
  if (!defs || defs->type != J_OBJ || !jobj_get(defs, "bar")) {
    jval_free(doc);
    jval_free(defs);
    fail("could not update shell config");
  }
  jobj_set(doc, "bar", jval_clone(jobj_get(defs, "bar")));
  jval_free(defs);

  JVal *bar = jobj_ensure_obj(doc, "bar");
  JVal *layout = jobj_ensure_obj(bar, "layout");

  for (int w = 0; w < nw; w++) {
    for (size_t s = 0; s < layout->u.obj.count; s++) {
      JVal *arr = layout->u.obj.items[s].val;
      if (!arr || arr->type != J_ARR) continue;
      size_t wr = 0;
      for (size_t k = 0; k < arr->u.arr.count; k++) {
        if (strcmp(entry_id(arr->u.arr.items[k]), w_ids[w]) == 0) {
          jval_free(arr->u.arr.items[k]);
        } else {
          arr->u.arr.items[wr++] = arr->u.arr.items[k];
        }
      }
      arr->u.arr.count = wr;
    }

    JVal *sec = jobj_ensure_arr(layout, w_secs[w]);
    const char *anch = anchor_for(w_secs[w]);
    size_t insert_at = sec->u.arr.count;
    if (anch[0]) {
      for (size_t k = 0; k < sec->u.arr.count; k++) {
        if (strcmp(entry_id(sec->u.arr.items[k]), anch) == 0) {
          insert_at = k + 1;
          break;
        }
      }
    }
    JVal *entry = j_obj();
    jobj_set(entry, "id", j_str(w_ids[w]));
    jarr_push(sec, entry);
    for (size_t k = sec->u.arr.count - 1; k > insert_at; k--) {
      JVal *tmp = sec->u.arr.items[k];
      sec->u.arr.items[k] = sec->u.arr.items[k - 1];
      sec->u.arr.items[k - 1] = tmp;
    }
  }

  if (!commit_shell_json(g_user_cfg, doc)) {
    jval_free(doc);
    fail("could not update shell config");
  }
  jval_free(doc);
  if (!sync_glass()) fail("could not change the blur behind the bar");
  printf("Restored the default Omarchy bar\n");
}

static void cmd_position(int argc, char **argv) {
  if (argc == 0) {
    JVal *doc = load_shell_json(shell_config_source_file(g_user_cfg, g_def_cfg));
    const char *pos = "top";
    if (doc && doc->type == J_OBJ) {
      JVal *bar = jobj_get(doc, "bar");
      if (bar && bar->type == J_OBJ) pos = jobj_get_str(bar, "position", "top");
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
  JVal *bar = jobj_ensure_obj(doc, "bar");
  jobj_set(bar, "position", j_str(pos));
  if (!commit_shell_json(g_user_cfg, doc)) {
    jval_free(doc);
    fail("could not update shell config");
  }
  jval_free(doc);
  printf("Bar position set to %s\n", pos);
}

static void cmd_background(int argc, char **argv) {
  if (argc == 0) {
    char bg[64];
    current_background(bg, sizeof(bg));
    printf("%s\n", bg);
    return;
  }
  if (argc != 1) fail("background takes a single value");
  char bg[64];
  snprintf(bg, sizeof(bg), "%s", argv[0]);
  if (strcmp(bg, "opaque") != 0 && strcmp(bg, "glassy") != 0 &&
      strcmp(bg, "none") != 0 && strcmp(bg, "cycle") != 0) {
    fail("background must be opaque, glassy, none, or cycle");
  }
  if (strcmp(bg, "cycle") == 0) {
    char cur[64];
    current_background(cur, sizeof(cur));
    if (strcmp(cur, "none") == 0) snprintf(bg, sizeof(bg), "glassy");
    else if (strcmp(cur, "glassy") == 0) snprintf(bg, sizeof(bg), "opaque");
    else snprintf(bg, sizeof(bg), "none");
  }

  char prev[64];
  current_background(prev, sizeof(prev));

  JVal *doc = normalize_shell_json(
      load_shell_json(shell_config_source_file(g_user_cfg, g_def_cfg)));
  JVal *bar = jobj_ensure_obj(doc, "bar");
  jobj_set(bar, "background", j_str(bg));
  jobj_del(bar, "transparent");
  if (!commit_shell_json(g_user_cfg, doc)) {
    jval_free(doc);
    fail("could not update shell config");
  }
  if (!sync_glass()) {
    jobj_set(bar, "background", j_str(prev));
    commit_shell_json(g_user_cfg, doc);
    jval_free(doc);
    fail("could not change the blur behind the bar");
  }
  jval_free(doc);
  printf("Bar background set to %s\n", bg);
}

static void cmd_transparent(int argc, char **argv) {
  if (argc < 1 || !argv[0][0]) fail("transparent is required");
  if (argc != 1) fail("transparent takes a single value");
  const char *tr = argv[0];
  if (strcmp(tr, "true") != 0 && strcmp(tr, "false") != 0 &&
      strcmp(tr, "toggle") != 0) {
    fail("transparent must be true, false, or toggle");
  }
  if (strcmp(tr, "toggle") == 0) {
    char cur[64];
    current_background(cur, sizeof(cur));
    tr = (strcmp(cur, "none") == 0) ? "false" : "true";
  }
  char *arg = (strcmp(tr, "true") == 0) ? "none" : "opaque";
  cmd_background(1, &arg);
}

static int env_int_default(const char *name, int def) {
  const char *v = getenv(name);
  return (v && is_numeric(v)) ? atoi(v) : def;
}

static int run_shell_ipc_cap(char *const argv[], char **out_buf) {
  /* Capture both stdout and stderr matching upstream 2>&1 behavior. */
  if (out_buf) *out_buf = NULL;
  int pfd[2];
  if (pipe(pfd) < 0) return 1;
  pid_t pid = fork();
  if (pid < 0) {
    close(pfd[0]);
    close(pfd[1]);
    return 1;
  }
  if (pid == 0) {
    int dn = open("/dev/null", O_RDONLY);
    if (dn >= 0) {
      dup2(dn, STDIN_FILENO);
      if (dn > STDERR_FILENO) close(dn);
    }
    close(pfd[0]);
    dup2(pfd[1], STDOUT_FILENO);
    dup2(pfd[1], STDERR_FILENO);
    close(pfd[1]);
    execvp(argv[0], argv);
    _exit(127);
  }
  close(pfd[1]);
  size_t cap = 4096, len = 0;
  char *buf = malloc(cap);
  while (buf) {
    if (len + 1024 >= cap) {
      cap *= 2;
      char *nb = realloc(buf, cap);
      if (!nb) break;
      buf = nb;
    }
    ssize_t n = read(pfd[0], buf + len, cap - 1 - len);
    if (n <= 0) {
      if (n < 0 && errno == EINTR) continue;
      break;
    }
    len += (size_t)n;
  }
  close(pfd[0]);
  if (buf) {
    buf[len] = '\0';
    while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r'))
      buf[--len] = '\0';
  }
  int st = 0;
  waitpid(pid, &st, 0);
  if (out_buf) *out_buf = buf;
  else free(buf);
  return WIFEXITED(st) ? WEXITSTATUS(st) : 127;
}

/* Returns true if shell gave definitive PUT_RESULT, false if caller should give up cleanly. */
static bool ask_to_put(const char *id, const char *pl_json, char **out_res) {
  int max_att = env_int_default("OMARCHY_SHELL_READY_ATTEMPTS", 50);
  int max_to = env_int_default("OMARCHY_SHELL_TIMEOUT_ATTEMPTS", 5);
  int max_abs = env_int_default("OMARCHY_SHELL_ABSENT_ATTEMPTS", 30);

  bool shell_answered = false;
  int absent = 0, timeouts = 0;
  char *res = NULL;

  for (int attempt = 0; attempt < max_att; attempt++) {
    free(res);
    res = NULL;
    char *av[] = {"omarchy-shell", "shell", "putBarWidget", (char *)id,
                  (char *)pl_json, NULL};
    int rc = run_shell_ipc_cap(av, &res);
    if (!res) res = strdup("");
    if (rc == 0) {
      shell_answered = true;
      if (strcmp(res, "not ready") != 0) {
        *out_res = res;
        return true;
      }
    } else if (strstr(res, "not ready")) {
      shell_answered = true;
    } else if (strstr(res, "is not responding")) {
      shell_answered = true;
      if (timeouts == 0) {
        fprintf(stderr, "omarchy-shell is not responding; asking again\n");
      }
      if (++timeouts >= max_to) break;
    } else if (strstr(res, "is not running")) {
      if (shell_answered) break;
      if (++absent >= max_abs) {
        fprintf(stderr,
                "omarchy-shell is not running; %s was not put on the bar\n",
                id);
        free(res);
        return false;
      }
    } else {
      char msg[512];
      snprintf(msg, sizeof(msg), "could not put %s on the bar: %s", id, res);
      free(res);
      fail(msg);
    }
    usleep(100000);
  }
  free(res);
  fprintf(stderr, "omarchy-shell did not become ready; %s was not put on the bar\n",
          id);
  return false;
}

static void cmd_put(int argc, char **argv) {
  if (argc < 1 || !argv[0][0]) fail("put requires a widget id");
  const char *id = argv[0];
  int i = 1;
  const char *pos_sec = NULL;
  if (i < argc && strncmp(argv[i], "--", 2) != 0) {
    pos_sec = argv[i++];
    validate_section(pos_sec);
  }
  Placement pl;
  parse_placement(argc - i, argv + i, &pl);
  if (pos_sec && pl.section)
    fail("specify a section positionally or with --section, not both");
  if (pos_sec) pl.section = pos_sec;
  if (pl.from_section || pl.from_index)
    fail("put does not accept --from-section or --from-index");

  char *pj = placement_json(&pl);
  char *put_res = NULL;
  if (!ask_to_put(id, pj, &put_res)) {
    free(pj);
    return;
  }
  if (strncmp(put_res, "could not find target widget", 28) == 0) {
    free(put_res);
    free(pj);
    pl.before = NULL;
    pl.after = NULL;
    pj = placement_json(&pl);
    put_res = NULL;
    if (!ask_to_put(id, pj, &put_res)) {
      free(pj);
      return;
    }
  }
  free(pj);

  if (strcmp(put_res, "unknown") == 0) {
    free(put_res);
    char msg[256];
    snprintf(msg, sizeof(msg),
             "%s is not a known widget; run 'omarchy plugin list'", id);
    fail(msg);
  }
  if (strcmp(put_res, "ok") != 0) {
    char *m = strdup(put_res);
    free(put_res);
    fail(m ? m : "put failed");
  }
  free(put_res);
  printf("%s is on the bar\n", id);
}

static void cmd_move(int argc, char **argv) {
  if (argc < 1 || !argv[0][0]) fail("move requires a widget id");
  const char *id = argv[0];
  int i = 1;
  const char *pos_sec = NULL;
  if (i < argc && strncmp(argv[i], "--", 2) != 0) {
    pos_sec = argv[i++];
    validate_section(pos_sec);
  }
  Placement pl;
  parse_placement(argc - i, argv + i, &pl);
  if (pos_sec && pl.section)
    fail("specify a section positionally or with --section, not both");
  if (pos_sec && pl.index)
    fail("specify a section positionally or use --index, not both");
  if (pos_sec && pl.before)
    fail("specify a section positionally or use --before, not both");
  if (pos_sec && pl.after)
    fail("specify a section positionally or use --after, not both");
  if (pos_sec) pl.section = pos_sec;

  char *pj = placement_json(&pl);
  char *av[] = {"omarchy-shell", "shell", "moveBarWidget", (char *)id, pj, NULL};
  char *res = NULL;
  int rc = run_shell_ipc_cap(av, &res);
  free(pj);
  if (rc != 0 || !res || strcmp(res, "ok") != 0) {
    char *m = res ? strdup(res) : strdup("move failed");
    free(res);
    fail(m);
  }
  free(res);
  printf("Moved %s\n", id);
}

static void cmd_set(int argc, char **argv) {
  if (argc < 1 || !argv[0][0]) fail("set requires a widget id");
  if (argc < 2 || !argv[1][0]) fail("set requires a setting key");
  if (argc < 3) fail("set requires a value");
  const char *id = argv[0];
  const char *key = argv[1];
  const char *val = argv[2];
  int i = 3;
  bool is_json = false;
  if (i < argc && strcmp(argv[i], "--json") == 0) {
    is_json = true;
    i++;
  }
  Placement pl;
  parse_placement(argc - i, argv + i, &pl);
  if (pl.before || pl.after) fail("set does not accept --before or --after");

  char *val_json = NULL;
  if (is_json) {
    JVal *pv = jparse(val);
    if (!pv) {
      char msg[256];
      snprintf(msg, sizeof(msg), "invalid JSON value: %s", val);
      fail(msg);
    }
    val_json = jdump_alloc(pv, false, false, NULL);
    jval_free(pv);
  } else {
    JVal *sv = j_str(val);
    val_json = jdump_alloc(sv, false, false, NULL);
    jval_free(sv);
  }

  char *pj = placement_json(&pl);
  char *av[] = {"omarchy-shell", "shell", "setBarWidget", (char *)id,
                (char *)key, val_json, pj, NULL};
  char *res = NULL;
  int rc = run_shell_ipc_cap(av, &res);
  free(pj);
  free(val_json);
  if (rc != 0 || !res || strcmp(res, "ok") != 0) {
    char *m = res ? strdup(res) : strdup("set failed");
    free(res);
    fail(m);
  }
  free(res);
  printf("Set %s on %s\n", key, id);
}

static void cmd_get(int argc, char **argv) {
  if (argc < 1 || !argv[0][0]) fail("get requires a widget id");
  if (argc < 2 || !argv[1][0]) fail("get requires a setting key");
  if (argc != 2) fail("get takes a widget id and a setting key");
  const char *id = argv[0];
  const char *key = argv[1];

  JVal *doc = load_shell_json(shell_config_source_file(g_user_cfg, g_def_cfg));
  JVal *found = NULL;
  if (doc && doc->type == J_OBJ) {
    JVal *bar = jobj_get(doc, "bar");
    JVal *layout = (bar && bar->type == J_OBJ) ? jobj_get(bar, "layout") : NULL;
    if (layout && layout->type == J_OBJ) {
      for (size_t s = 0; s < layout->u.obj.count && !found; s++) {
        JVal *arr = layout->u.obj.items[s].val;
        if (!arr || arr->type != J_ARR) continue;
        for (size_t k = 0; k < arr->u.arr.count; k++) {
          JVal *item = arr->u.arr.items[k];
          if (!item || item->type != J_OBJ) continue;
          if (strcmp(jobj_get_str(item, "id", ""), id) != 0) continue;
          JVal *v = jobj_get(item, key);
          if (v && v->type != J_NULL) {
            found = v;
            break;
          }
        }
      }
    }
  }
  if (!found) {
    jval_free(doc);
    exit(1);
  }
  if (found->type == J_STR) {
    printf("%s\n", found->u.s);
  } else {
    char *out = jdump_alloc(found, false, false, NULL);
    if (out) {
      printf("%s\n", out);
      free(out);
    }
  }
  jval_free(doc);
}

int main(int argc, char **argv) {
  shell_config_paths(g_user_cfg, sizeof(g_user_cfg), g_def_cfg,
                     sizeof(g_def_cfg));

  const char *cmd = (argc >= 2) ? argv[1] : "";
  int rem_c = (argc >= 2) ? argc - 2 : 0;
  char **rem_v = (argc >= 2) ? argv + 2 : argv + argc;

  if (strcmp(cmd, "use") == 0) cmd_use(rem_c, rem_v);
  else if (strcmp(cmd, "reset") == 0) {
    if (rem_c != 0) fail("reset does not take arguments");
    char *arg = "omarchy.bar";
    cmd_use(1, &arg);
  } else if (strcmp(cmd, "defaults") == 0) cmd_defaults(rem_c);
  else if (strcmp(cmd, "position") == 0) cmd_position(rem_c, rem_v);
  else if (strcmp(cmd, "transparent") == 0) cmd_transparent(rem_c, rem_v);
  else if (strcmp(cmd, "background") == 0) cmd_background(rem_c, rem_v);
  else if (strcmp(cmd, "sync-glass") == 0) {
    if (!sync_glass()) fail("could not change the blur behind the bar");
  } else if (strcmp(cmd, "put") == 0) cmd_put(rem_c, rem_v);
  else if (strcmp(cmd, "move") == 0) cmd_move(rem_c, rem_v);
  else if (strcmp(cmd, "set") == 0) cmd_set(rem_c, rem_v);
  else if (strcmp(cmd, "get") == 0) cmd_get(rem_c, rem_v);
  else if (strcmp(cmd, "-h") == 0 || strcmp(cmd, "--help") == 0 ||
           strcmp(cmd, "help") == 0 || !cmd[0]) {
    usage();
  } else {
    char msg[256];
    snprintf(msg, sizeof(msg), "unknown command: %s", cmd);
    fail(msg);
  }
  return 0;
}
