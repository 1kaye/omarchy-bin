/* [OMARCHY-CUSTOM-KEEP: local-bin-dispatcher-priority]
 * Static C rewrite of /usr/share/omarchy/bin/omarchy that resolves dispatched
 * subcommands in ~/.local/bin/omarchy-* ahead of $OMARCHY_PATH/bin/omarchy-*
 * (upstream bash dispatcher hardcodes $OMARCHY_PATH/bin). */
#include "common.h"

typedef struct {
  char binary[256];
  char group[128];
  char name[128];
  bool name_seen;
  char args[512];
  char subcommands[1024];
  char aliases[512];
} CmdMeta;

static void trim_cr_tabs(char *s) {
  size_t len = strlen(s);
  while (len > 0 && s[len - 1] == '\r') s[--len] = '\0';
  for (size_t i = 0; i < len; i++) {
    if (s[i] == '\t') s[i] = ' ';
  }
}

static bool is_exec_file(const char *path) {
  return access(path, X_OK) == 0 && !dir_exists(path);
}

static bool has_help_flag(int argc, char **argv) {
  for (int i = 0; i < argc; i++) {
    if (strcmp(argv[i], "--") == 0) break;
    if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0)
      return true;
  }
  return false;
}

static bool parse_cmd_metadata(const char *path, const char *binary_name,
                               CmdMeta *m) {
  memset(m, 0, sizeof(*m));
  snprintf(m->binary, sizeof(m->binary), "%s", binary_name);

  FILE *fp = fopen(path, "r");
  if (!fp) return false;

  char line[1024];
  int lineno = 0;
  while (lineno < 80 && fgets(line, sizeof(line), fp)) {
    lineno++;
    size_t l = strlen(line);
    while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r'))
      line[--l] = '\0';
    if (lineno == 1 && strncmp(line, "#!", 2) == 0) continue;

    const char *p = line;
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '\0') continue;
    if (*p != '#') break;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    if (strncmp(p, "omarchy:", 8) != 0) continue;
    p += 8;
    const char *eq = strchr(p, '=');
    if (!eq) continue;
    size_t klen = (size_t)(eq - p);
    char val[512];
    snprintf(val, sizeof(val), "%s", eq + 1);
    trim_cr_tabs(val);

    if (klen == 5 && strncmp(p, "group", 5) == 0) {
      snprintf(m->group, sizeof(m->group), "%s", val);
    } else if (klen == 4 && strncmp(p, "name", 4) == 0) {
      snprintf(m->name, sizeof(m->name), "%s", val);
      m->name_seen = true;
    } else if (klen == 4 && strncmp(p, "args", 4) == 0) {
      snprintf(m->args, sizeof(m->args), "%s", val);
    } else if (klen == 10 && strncmp(p, "subcommand", 10) == 0) {
      const char *sep = strstr(val, " \xe2\x80\x94 "); /* UTF-8 em-dash " — " */
      if (sep) {
        size_t slen = (size_t)(sep - val);
        if (m->subcommands[0] &&
            strlen(m->subcommands) + 3 + slen < sizeof(m->subcommands)) {
          strcat(m->subcommands, " | ");
        }
        size_t cur = strlen(m->subcommands);
        if (cur + slen + 1 < sizeof(m->subcommands)) {
          memcpy(m->subcommands + cur, val, slen);
          m->subcommands[cur + slen] = '\0';
        }
      }
    } else if ((klen == 5 && strncmp(p, "alias", 5) == 0) ||
               (klen == 7 && strncmp(p, "aliases", 7) == 0)) {
      snprintf(m->aliases, sizeof(m->aliases), "%s", val);
    }
  }
  fclose(fp);

  const char *stem =
      (strncmp(binary_name, "omarchy-", 8) == 0) ? binary_name + 8 : binary_name;
  char fallback_group[128] = "", fallback_name[128] = "";
  const char *dash = strchr(stem, '-');
  if (dash) {
    size_t gl = (size_t)(dash - stem);
    if (gl >= sizeof(fallback_group)) gl = sizeof(fallback_group) - 1;
    memcpy(fallback_group, stem, gl);
    fallback_group[gl] = '\0';
    snprintf(fallback_name, sizeof(fallback_name), "%s", dash + 1);
    for (size_t i = 0; fallback_name[i]; i++) {
      if (fallback_name[i] == '-') fallback_name[i] = ' ';
    }
  } else {
    snprintf(fallback_group, sizeof(fallback_group), "%s", stem);
  }

  if (!m->group[0]) snprintf(m->group, sizeof(m->group), "%s", fallback_group);
  if (!m->name_seen) snprintf(m->name, sizeof(m->name), "%s", fallback_name);
  if (!m->args[0] && m->subcommands[0]) {
    snprintf(m->args, sizeof(m->args), "%s", m->subcommands);
  }
  return true;
}

static bool command_requires_args(const char *args) {
  if (!args || !args[0]) return false;
  char buf[512];
  snprintf(buf, sizeof(buf), "%s", args);
  while (true) {
    char *l = strchr(buf, '[');
    if (!l) break;
    char *r = strchr(l, ']');
    if (!r) break;
    memmove(l, r + 1, strlen(r + 1) + 1);
  }
  for (const char *p = buf; *p; p++) {
    if (*p != ' ' && *p != '\t') return true;
  }
  return false;
}

static bool command_takes_only_flags(const char *args) {
  if (!args || !args[0]) return false;
  char buf[512];
  snprintf(buf, sizeof(buf), "%s", args);
  bool in_option = false;
  char *p = buf;
  while (*p) {
    while (*p == ' ' || *p == '\t') p++;
    if (!*p) break;
    char *tok = p;
    while (*p && *p != ' ' && *p != '\t') p++;
    if (*p) *p++ = '\0';
    if (tok[0] == '-' || strncmp(tok, "[-", 2) == 0) {
      size_t tl = strlen(tok);
      in_option = (strncmp(tok, "[-", 2) == 0 && tok[tl - 1] != ']');
    } else if (in_option) {
      size_t tl = strlen(tok);
      if (tl > 0 && tok[tl - 1] == ']') in_option = false;
    } else {
      return false;
    }
  }
  return true;
}

static bool group_has_child_commands(const char *bin_dir, const char *group) {
  DIR *d = opendir(bin_dir);
  if (!d) return false;
  char pref[160];
  snprintf(pref, sizeof(pref), "omarchy-%s-", group);
  size_t plen = strlen(pref);
  bool found = false;
  struct dirent *ent;
  while ((ent = readdir(d)) != NULL) {
    if (strncmp(ent->d_name, pref, plen) != 0) continue;
    char full[PATH_MAX];
    snprintf(full, sizeof(full), "%s/%s", bin_dir, ent->d_name);
    if (is_exec_file(full)) {
      found = true;
      break;
    }
  }
  closedir(d);
  return found;
}

static void exec_prefer_local(const char *local_bin_dir,
                              const char *omarchy_bin_dir, const char *binary,
                              int rem_argc, char **rem_argv) {
  char cand[PATH_MAX];
  char **av = calloc((size_t)rem_argc + 2, sizeof(char *));
  if (!av) exit(127);

  snprintf(cand, sizeof(cand), "%s/%s", local_bin_dir, binary);
  if (!is_exec_file(cand)) {
    snprintf(cand, sizeof(cand), "%s/%s", omarchy_bin_dir, binary);
  }
  av[0] = cand;
  for (int i = 0; i < rem_argc; i++) av[1 + i] = rem_argv[i];
  av[1 + rem_argc] = NULL;
  execv(cand, av);
  free(av);
  _exit(127);
}

static bool safe_tok(const char *s) {
  return s && s[0] && strchr(s, '/') == NULL;
}

static void join_tokens(char *out, size_t sz, int n, char **toks, char sep) {
  out[0] = '\0';
  size_t pos = 0;
  for (int i = 0; i < n; i++) {
    if (i > 0 && pos + 1 < sz) out[pos++] = sep;
    size_t tl = strlen(toks[i]);
    if (pos + tl >= sz) tl = sz - 1 - pos;
    memcpy(out + pos, toks[i], tl);
    pos += tl;
  }
  out[pos] = '\0';
}

static void make_meta_routes(const CmdMeta *m, char *route, size_t rsz,
                             char *fallback_route, size_t frsz) {
  if (m->name[0]) snprintf(route, rsz, "omarchy %s %s", m->group, m->name);
  else snprintf(route, rsz, "omarchy %s", m->group);

  const char *stem =
      (strncmp(m->binary, "omarchy-", 8) == 0) ? m->binary + 8 : m->binary;
  snprintf(fallback_route, frsz, "omarchy %s", stem);
  for (size_t i = 8; fallback_route[i]; i++) {
    if (fallback_route[i] == '-') fallback_route[i] = ' ';
  }
}

static bool route_matches_meta(const CmdMeta *m, const char *target_route) {
  char route[300], fallback[300];
  make_meta_routes(m, route, sizeof(route), fallback, sizeof(fallback));
  if (strcmp(route, target_route) == 0 || strcmp(fallback, target_route) == 0) {
    return true;
  }
  if (m->aliases[0]) {
    char abuf[512];
    snprintf(abuf, sizeof(abuf), "%s", m->aliases);
    char *p = abuf;
    while (p) {
      char *bar = strchr(p, '|');
      if (bar) *bar = '\0';
      while (*p == ' ') p++;
      size_t l = strlen(p);
      while (l > 0 && p[l - 1] == ' ') p[--l] = '\0';
      if (*p && strcmp(p, target_route) == 0) return true;
      p = bar ? bar + 1 : NULL;
    }
  }
  return false;
}

static bool resolve_via_metadata(const char *omarchy_bin_dir, int n_args,
                                 char **args, char *out_bin, size_t bsz,
                                 int *out_consumed, char *out_args,
                                 size_t asz) {
  DIR *d = opendir(omarchy_bin_dir);
  if (!d) return false;

  CmdMeta *metas = NULL;
  size_t count = 0, cap = 0;
  struct dirent *ent;
  while ((ent = readdir(d)) != NULL) {
    if (strncmp(ent->d_name, "omarchy-", 8) != 0) continue;
    char full[PATH_MAX];
    snprintf(full, sizeof(full), "%s/%s", omarchy_bin_dir, ent->d_name);
    if (!is_exec_file(full)) continue;
    if (count == cap) {
      size_t nc = cap ? cap * 2 : 128;
      CmdMeta *nm = realloc(metas, nc * sizeof(CmdMeta));
      if (!nm) break;
      metas = nm;
      cap = nc;
    }
    parse_cmd_metadata(full, ent->d_name, &metas[count]);
    count++;
  }
  closedir(d);

  bool matched = false;
  for (int pref = n_args; pref >= 1 && !matched; pref--) {
    char joined[512], target_route[540];
    join_tokens(joined, sizeof(joined), pref, args, ' ');
    snprintf(target_route, sizeof(target_route), "omarchy %s", joined);
    for (size_t i = 0; i < count; i++) {
      if (route_matches_meta(&metas[i], target_route)) {
        snprintf(out_bin, bsz, "%s", metas[i].binary);
        *out_consumed = pref;
        snprintf(out_args, asz, "%s", metas[i].args);
        matched = true;
        break;
      }
    }
  }

  free(metas);
  return matched;
}

int main(int argc, char **argv) {
  char om_path[PATH_MAX];
  omarchy_dir(om_path, sizeof(om_path));

  char om_bin_dir[PATH_MAX], upstream_omarchy[PATH_MAX], local_bin_dir[PATH_MAX];
  snprintf(om_bin_dir, sizeof(om_bin_dir), "%s/bin", om_path);
  snprintf(upstream_omarchy, sizeof(upstream_omarchy), "%s/bin/omarchy", om_path);
  snprintf(local_bin_dir, sizeof(local_bin_dir), "%s/.local/bin", get_home());

  if (argc <= 1 || strcmp(argv[1], "--help") == 0 ||
      strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "commands") == 0 ||
      has_help_flag(argc - 1, argv + 1)) {
    execv(upstream_omarchy, argv);
    _exit(127);
  }

  /* Match upstream shortcuts: logout/reboot/shutdown -> system <cmd>. */
  char **args = argv + 1;
  int n_args = argc - 1;
  char **sys_argv = NULL;
  if (strcmp(args[0], "logout") == 0 || strcmp(args[0], "reboot") == 0 ||
      strcmp(args[0], "shutdown") == 0) {
    sys_argv = calloc((size_t)n_args + 2, sizeof(char *));
    if (!sys_argv) exit(1);
    sys_argv[0] = "system";
    for (int i = 0; i < n_args; i++) sys_argv[1 + i] = args[i];
    args = sys_argv;
    n_args += 1;
  }

  /* 1. Direct route lookup (longest prefix match on omarchy-<tokens>). */
  for (int pref = n_args; pref >= 1; pref--) {
    bool tokens_safe = true;
    for (int i = 0; i < pref; i++) {
      if (!safe_tok(args[i])) {
        tokens_safe = false;
        break;
      }
    }
    if (!tokens_safe) continue;

    char joined[512], binary[540], up_cand[PATH_MAX];
    join_tokens(joined, sizeof(joined), pref, args, '-');
    snprintf(binary, sizeof(binary), "omarchy-%s", joined);
    snprintf(up_cand, sizeof(up_cand), "%s/%s", om_bin_dir, binary);
    if (!is_exec_file(up_cand)) continue;

    CmdMeta meta;
    parse_cmd_metadata(up_cand, binary, &meta);
    int rem_argc = n_args - pref;
    char **rem_argv = args + pref;

    if ((rem_argc == 1 || rem_argc == 2) && rem_argv[0][0] != '-') {
      char sub_grp[256];
      const char *stem = (strncmp(binary, "omarchy-", 8) == 0) ? binary + 8 : binary;
      snprintf(sub_grp, sizeof(sub_grp), "%s-%s", stem, rem_argv[0]);
      if (group_has_child_commands(om_bin_dir, sub_grp) &&
          command_takes_only_flags(meta.args)) {
        free(sys_argv);
        execv(upstream_omarchy, argv);
        _exit(127);
      }
    }
    if (rem_argc == 0 && command_requires_args(meta.args)) {
      free(sys_argv);
      execv(upstream_omarchy, argv);
      _exit(127);
    }

    exec_prefer_local(local_bin_dir, om_bin_dir, binary, rem_argc, rem_argv);
  }

  /* 2. Metadata route & alias fallback (e.g., `omarchy wake`, `omarchy screenshot`). */
  char m_bin[256] = "", m_args[512] = "";
  int m_consumed = 0;
  if (resolve_via_metadata(om_bin_dir, n_args, args, m_bin, sizeof(m_bin),
                           &m_consumed, m_args, sizeof(m_args))) {
    int rem_argc = n_args - m_consumed;
    char **rem_argv = args + m_consumed;
    if (!(rem_argc == 0 && command_requires_args(m_args))) {
      exec_prefer_local(local_bin_dir, om_bin_dir, m_bin, rem_argc, rem_argv);
    }
  }

  free(sys_argv);
  execv(upstream_omarchy, argv);
  _exit(127);
}
