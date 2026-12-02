#include "common.h"
#include "json.h"

static void usage(void) {
  fprintf(stderr,
          "Usage: omarchy-notification-send [--app-name <app-name>] [-g <glyph>] "
          "[-u <low|normal|critical>] [-i <icon>] [-t <ms>] [-r <id>] [-p] "
          "[--transient] [--sticky] [--image <path-or-uri>] <headline> [description] "
          "[--exec <program> [args...] | --action <label> <program> [words...]... "
          "[--with <args...>]]\n");
}

static bool is_uint_str(const char *s) {
  if (!s || !s[0]) return false;
  for (const char *p = s; *p; p++) {
    if (*p < '0' || *p > '9') return false;
  }
  return true;
}

static bool is_int_val(const char *s) {
  if (!s || !s[0]) return false;
  const char *p = (*s == '-') ? s + 1 : s;
  return is_uint_str(p);
}

static bool has_whitespace(const char *s) {
  for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
    if (isspace(*p)) return true;
  }
  return false;
}

static bool is_known_flag(const char *arg) {
  static const char *const exact[] = {
      "-g",         "--glyph",    "-u",          "--urgency", "--app-name",
      "-i",         "--icon",     "-t",          "--expire-time", "--image",
      "-r",         "--replace-id", "-p",        "--print-id", "--transient",
      "--sticky",   "--exec",     "--action",    NULL};
  for (int i = 0; exact[i]; i++) {
    if (strcmp(arg, exact[i]) == 0) return true;
  }
  static const char *const prefixes[] = {"--glyph=",     "--urgency=",
                                         "--app-name=", "--icon=",
                                         "--expire-time=", "--image=",
                                         "--replace-id=", NULL};
  for (int i = 0; prefixes[i]; i++) {
    if (strncmp(arg, prefixes[i], strlen(prefixes[i])) == 0) return true;
  }
  return false;
}

typedef struct {
  const char *glyph;
  const char *urgency;
  const char *app_name;
  const char *app_icon;
  const char *image;
  const char *replaces_id;
  const char *expire_timeout;
  int print_id;
  int transient;
  int sticky;
} Opts;

/* Returns number of consumed argv slots (1 or 2), or 0 if not an option. */
static int parse_opt(int argc, char **argv, int idx, Opts *o) {
  const char *arg = argv[idx];
  if (strcmp(arg, "-p") == 0 || strcmp(arg, "--print-id") == 0) {
    o->print_id = 1;
    return 1;
  }
  if (strcmp(arg, "--transient") == 0) {
    o->transient = 1;
    return 1;
  }
  if (strcmp(arg, "--sticky") == 0) {
    o->sticky = 1;
    return 1;
  }

  const char *eq = (strncmp(arg, "--", 2) == 0 && arg[2]) ? strchr(arg, '=') : NULL;
  char optbuf[64];
  const char *opt = arg;
  const char *val = NULL;
  int nargs = 2;
  if (eq && (size_t)(eq - arg) < sizeof(optbuf)) {
    memcpy(optbuf, arg, (size_t)(eq - arg));
    optbuf[eq - arg] = '\0';
    opt = optbuf;
    val = eq + 1;
    nargs = 1;
  } else if (idx + 1 < argc) {
    val = argv[idx + 1];
  }

  if (strcmp(opt, "-g") != 0 && strcmp(opt, "--glyph") != 0 &&
      strcmp(opt, "-u") != 0 && strcmp(opt, "--urgency") != 0 &&
      strcmp(opt, "--app-name") != 0 && strcmp(opt, "-i") != 0 &&
      strcmp(opt, "--icon") != 0 && strcmp(opt, "--image") != 0 &&
      strcmp(opt, "-r") != 0 && strcmp(opt, "--replace-id") != 0 &&
      strcmp(opt, "-t") != 0 && strcmp(opt, "--expire-time") != 0) {
    return 0;
  }

  if (nargs == 2 && idx + 1 >= argc) {
    fprintf(stderr, "Missing value for %s\n", opt);
    exit(1);
  }

  if (strcmp(opt, "-g") == 0 || strcmp(opt, "--glyph") == 0) o->glyph = val;
  else if (strcmp(opt, "-u") == 0 || strcmp(opt, "--urgency") == 0) o->urgency = val;
  else if (strcmp(opt, "--app-name") == 0) o->app_name = val;
  else if (strcmp(opt, "-i") == 0 || strcmp(opt, "--icon") == 0) o->app_icon = val;
  else if (strcmp(opt, "--image") == 0) o->image = val;
  else if (strcmp(opt, "-r") == 0 || strcmp(opt, "--replace-id") == 0) {
    if (!is_uint_str(val)) {
      fprintf(stderr, "Invalid %s value (numeric id expected): %s\n", opt, val);
      exit(1);
    }
    o->replaces_id = val;
  } else if (strcmp(opt, "-t") == 0 || strcmp(opt, "--expire-time") == 0) {
    if (!is_int_val(val)) {
      fprintf(stderr, "Invalid %s value (milliseconds expected): %s\n", opt, val);
      exit(1);
    }
    o->expire_timeout = val;
  }
  return nargs;
}

int main(int argc, char **argv) {
  Opts o = {
      .glyph = "",
      .urgency = "low",
      .app_name = "omarchy-action",
      .app_icon = "",
      .image = "",
      .replaces_id = "0",
      .expire_timeout = "-1",
  };

  int idx = 1;
  while (idx < argc) {
    if (strcmp(argv[idx], "-h") == 0 || strcmp(argv[idx], "--help") == 0) {
      usage();
      return 0;
    }
    int c = parse_opt(argc, argv, idx, &o);
    if (c > 0) idx += c;
    else break;
  }

  if (idx >= argc) {
    usage();
    return 1;
  }

  const char *headline = argv[idx++];
  const char *description = "";
  if (idx < argc && !is_known_flag(argv[idx])) {
    description = argv[idx++];
  }

  char **exec_args = NULL;
  int exec_cnt = 0;
  bool exec_present = false;

  const char *action_labels[8];
  JVal *action_words[8];
  int action_cnt = 0;

  char **with_args = NULL;
  int with_cnt = 0;

  while (idx < argc) {
    if (strcmp(argv[idx], "--exec") == 0) {
      idx++;
      exec_args = argv + idx;
      exec_cnt = argc - idx;
      exec_present = true;
      break;
    } else if (strcmp(argv[idx], "--action") == 0) {
      idx++;
      if (idx + 1 >= argc || !argv[idx][0] || !argv[idx + 1][0]) {
        fprintf(stderr,
                "--action needs a label and a command: --action <label> <program> [words...]\n");
        return 1;
      }
      const char *label = argv[idx++];
      JVal *warr = j_arr();
      while (idx < argc && strcmp(argv[idx], "--action") != 0 &&
             strcmp(argv[idx], "--with") != 0 &&
             strcmp(argv[idx], "--exec") != 0) {
        jarr_push(warr, j_str(argv[idx++]));
      }
      if (warr->u.arr.count == 1 && has_whitespace(warr->u.arr.items[0]->u.s)) {
        fprintf(stderr,
                "--action takes the command as separate words, not one quoted string.\n");
        fprintf(stderr, "Write:  --action \"%s\" %s\n", label,
                warr->u.arr.items[0]->u.s);
        jval_free(warr);
        return 1;
      }
      if (action_cnt >= 8) {
        jval_free(warr);
        fprintf(stderr, "A notification takes at most 3 actions.\n");
        return 1;
      }
      action_labels[action_cnt] = label;
      action_words[action_cnt] = warr;
      action_cnt++;
    } else if (strcmp(argv[idx], "--with") == 0) {
      idx++;
      with_args = argv + idx;
      with_cnt = argc - idx;
      break;
    } else {
      int c = parse_opt(argc, argv, idx, &o);
      if (c > 0) idx += c;
      else {
        fprintf(stderr, "Unknown option: %s\n", argv[idx]);
        usage();
        return 1;
      }
    }
  }

  const char *urgency_byte = NULL;
  if (strcmp(o.urgency, "low") == 0) urgency_byte = "0";
  else if (strcmp(o.urgency, "normal") == 0) urgency_byte = "1";
  else if (strcmp(o.urgency, "critical") == 0) urgency_byte = "2";
  else {
    fprintf(stderr, "Unknown urgency: %s (use low, normal, or critical)\n",
            o.urgency);
    return 1;
  }

  const char *hints[32];
  int hi = 0;
  hints[hi++] = "urgency";
  hints[hi++] = "y";
  hints[hi++] = urgency_byte;

  if (o.glyph[0]) {
    hints[hi++] = "omarchy-glyph";
    hints[hi++] = "s";
    hints[hi++] = o.glyph;
  }
  if (o.image[0]) {
    hints[hi++] = "image-path";
    hints[hi++] = "s";
    hints[hi++] = o.image;
  }
  if (o.transient) {
    hints[hi++] = "transient";
    hints[hi++] = "b";
    hints[hi++] = "true";
  }
  if (o.sticky) {
    hints[hi++] = "omarchy-sticky";
    hints[hi++] = "b";
    hints[hi++] = "true";
  }

  char *exec_json = NULL;
  char *actions_json = NULL;
  char *first_argv_json = NULL;

  if (exec_present) {
    if (exec_cnt == 0 || !exec_args[0][0]) {
      fprintf(stderr, "--exec needs a command: --exec <program> [args...]\n");
      return 1;
    }
    if (exec_cnt == 1 && has_whitespace(exec_args[0])) {
      fprintf(stderr,
              "--exec takes the command as separate words, not one quoted string.\n");
      fprintf(stderr, "Write:  --exec %s\n", exec_args[0]);
      return 1;
    }
    JVal *ea = j_arr();
    for (int i = 0; i < exec_cnt; i++) jarr_push(ea, j_str(exec_args[i]));
    exec_json = jdump_alloc(ea, false, false, NULL);
    jval_free(ea);
    hints[hi++] = "omarchy-exec-argv";
    hints[hi++] = "s";
    hints[hi++] = exec_json;
  }

  if (action_cnt > 0) {
    if (exec_present) {
      fprintf(stderr,
              "--exec and --action cannot be combined: the card click runs the first action.\n");
      return 1;
    }
    if (action_cnt > 3) {
      fprintf(stderr, "A notification takes at most 3 actions.\n");
      return 1;
    }
    JVal *acts = j_arr();
    for (int i = 0; i < action_cnt; i++) {
      JVal *item = j_obj();
      jobj_set(item, "label", j_str(action_labels[i]));
      JVal *argv_arr = action_words[i];
      for (int w = 0; w < with_cnt; w++) jarr_push(argv_arr, j_str(with_args[w]));
      jobj_set(item, "argv", argv_arr);
      jarr_push(acts, item);
      if (i == 0) {
        first_argv_json = jdump_alloc(argv_arr, false, false, NULL);
      }
    }
    actions_json = jdump_alloc(acts, false, false, NULL);
    jval_free(acts);
    hints[hi++] = "omarchy-actions";
    hints[hi++] = "s";
    hints[hi++] = actions_json;
    hints[hi++] = "omarchy-exec-argv";
    hints[hi++] = "s";
    hints[hi++] = first_argv_json;
  } else if (with_cnt > 0) {
    fprintf(stderr,
            "--with gives arguments to --action; it needs at least one --action before it.\n");
    return 1;
  }

  char hcnt_str[16];
  snprintf(hcnt_str, sizeof(hcnt_str), "%d", hi / 3);

  const char *dbus_addr = getenv("DBUS_SESSION_BUS_ADDRESS");
  if (!dbus_addr || !dbus_addr[0]) {
    char rdir[PATH_MAX], bus_sock[PATH_MAX];
    runtime_dir(rdir, sizeof(rdir));
    snprintf(bus_sock, sizeof(bus_sock), "%s/bus", rdir);
    struct stat st;
    if (stat(bus_sock, &st) == 0 && S_ISSOCK(st.st_mode)) {
      unsetenv("DBUS_SESSION_BUS_ADDRESS");
      setenv("XDG_RUNTIME_DIR", rdir, 1);
    }
  }

  char *bav[64];
  int bi = 0;
  bav[bi++] = "busctl";
  bav[bi++] = "--user";
  bav[bi++] = "--";
  bav[bi++] = "call";
  bav[bi++] = "org.freedesktop.Notifications";
  bav[bi++] = "/org/freedesktop/Notifications";
  bav[bi++] = "org.freedesktop.Notifications";
  bav[bi++] = "Notify";
  bav[bi++] = "susssasa{sv}i";
  bav[bi++] = (char *)o.app_name;
  bav[bi++] = (char *)o.replaces_id;
  bav[bi++] = (char *)o.app_icon;
  bav[bi++] = (char *)headline;
  bav[bi++] = (char *)description;
  bav[bi++] = "0";
  bav[bi++] = hcnt_str;
  for (int i = 0; i < hi; i++) bav[bi++] = (char *)hints[i];
  bav[bi++] = (char *)o.expire_timeout;
  bav[bi] = NULL;

  int rc = 0;
  if (o.print_id) {
    char *out = NULL;
    rc = run_cmd_alloc(bav, 5000, false, &out);
    if (rc == 0 && out) {
      const char *sp = strrchr(out, ' ');
      printf("%s\n", sp ? sp + 1 : out);
    }
    free(out);
  } else {
    char *out = NULL;
    rc = run_cmd_alloc(bav, 5000, false, &out);
    free(out);
  }

  free(exec_json);
  free(actions_json);
  free(first_argv_json);
  return rc;
}
