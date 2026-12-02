#ifndef OMARCHY_BIN_SHELL_CONFIG_H
#define OMARCHY_BIN_SHELL_CONFIG_H

#include "common.h"
#include "json.h"

static inline void shell_config_paths(char *user_cfg, size_t usz,
                                      char *def_cfg, size_t dsz) {
  char om[512];
  omarchy_dir(om, sizeof(om));
  snprintf(user_cfg, usz, "%s/.config/omarchy/shell.json", get_home());
  snprintf(def_cfg, dsz, "%s/config/omarchy/shell.json", om);
}

static inline const char *shell_config_source_file(const char *user_cfg,
                                                   const char *def_cfg) {
  struct stat st;
  if (stat(user_cfg, &st) == 0 && st.st_size > 0) return user_cfg;
  return def_cfg;
}

static inline void refresh_shell_config(void) {
  char *a1[] = {"omarchy-shell", "shell", "reloadConfig", NULL};
  if (run_cmd_alloc(a1, 2500, false, NULL) != 0) {
    char *a2[] = {"omarchy-shell", "-q", "shell", "rescanPlugins", NULL};
    run_cmd_alloc(a2, 2500, false, NULL);
  }
}

static inline JVal *jobj_ensure_obj(JVal *parent, const char *key) {
  JVal *v = jobj_get(parent, key);
  if (!v || v->type != J_OBJ) {
    v = j_obj();
    jobj_set(parent, key, v);
  }
  return v;
}

static inline JVal *jobj_ensure_arr(JVal *parent, const char *key) {
  JVal *v = jobj_get(parent, key);
  if (!v || v->type != J_ARR) {
    v = j_arr();
    jobj_set(parent, key, v);
  }
  return v;
}

/* Matches omarchy-shell-config's NORMALIZE jq filter. */
static inline JVal *normalize_shell_json(JVal *root) {
  if (!root || root->type != J_OBJ) {
    jval_free(root);
    root = j_obj();
  }
  jobj_set(root, "version", j_int(1));
  JVal *bar = jobj_ensure_obj(root, "bar");
  JVal *layout = jobj_ensure_obj(bar, "layout");
  jobj_ensure_arr(layout, "left");
  jobj_ensure_arr(layout, "centerBegin");
  jobj_ensure_arr(layout, "center");
  jobj_ensure_arr(layout, "centerEnd");
  jobj_ensure_arr(layout, "right");
  jobj_ensure_arr(root, "plugins");
  return root;
}

static inline JVal *load_shell_json(const char *path) {
  char *txt = read_file_alloc(path, NULL);
  if (!txt) return NULL;
  JVal *v = jparse(txt);
  free(txt);
  return v;
}

static inline bool commit_shell_json(const char *user_cfg, const JVal *doc) {
  size_t len = 0;
  char *out = jdump_alloc(doc, true, true, &len);
  if (!out) return false;

  char target[PATH_MAX];
  char *resolved = realpath(user_cfg, NULL);
  bool use_resolved = false;
  if (resolved && resolved[0]) {
    char *copy = strdup(resolved);
    if (copy) {
      char *dir = dirname(copy);
      if (access(dir, W_OK) == 0) use_resolved = true;
      free(copy);
    }
  }
  if (use_resolved) {
    snprintf(target, sizeof(target), "%s", resolved);
  } else {
    snprintf(target, sizeof(target), "%s", user_cfg);
  }
  free(resolved);

  bool ok = write_file_atomic(target, out, len, 0644);
  free(out);
  if (ok) refresh_shell_config();
  return ok;
}

#endif
