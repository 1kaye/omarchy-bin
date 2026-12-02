#include "common.h"
#include "json.h"

static bool is_plain_number(const char *s) {
  if (!s || !s[0]) return false;
  const char *p = s;
  if (*p == '-') p++;
  if (*p < '0' || *p > '9') return false;
  while (*p >= '0' && *p <= '9') p++;
  if (*p == '.') {
    p++;
    if (*p < '0' || *p > '9') return false;
    while (*p >= '0' && *p <= '9') p++;
  }
  return *p == '\0';
}

static bool is_int_str(const char *s) {
  if (!s || !s[0]) return false;
  const char *p = s;
  if (*p == '-') p++;
  if (*p < '0' || *p > '9') return false;
  while (*p >= '0' && *p <= '9') p++;
  return *p == '\0';
}

static bool valid_lang_tag(const char *s) {
  size_t len = strlen(s);
  if (len != 2 && len != 3 && !(len == 5 || len == 6)) return false;
  size_t base = (len >= 5 && (s[2] == '-' || s[3] == '-'))
                    ? (size_t)(strchr(s, '-') - s)
                    : len;
  if (base < 2 || base > 3) return false;
  for (size_t i = 0; i < base; i++) {
    if (s[i] < 'a' || s[i] > 'z') return false;
  }
  if (base < len) {
    if (len - base != 3 || s[base] != '-') return false;
    for (size_t i = base + 1; i < len; i++) {
      if (!isalpha((unsigned char)s[i])) return false;
    }
  }
  return true;
}

static char *localize_num_str(const char *val, const char *decimal,
                              const char *zero_digit) {
  if (!is_plain_number(val) || !zero_digit || strcmp(zero_digit, "0") != 0)
    return NULL;
  const char *dot = strchr(val, '.');
  if (!dot) return strdup(val);
  if (!decimal || !decimal[0]) decimal = ".";
  size_t dlen = strlen(decimal);
  size_t vlen = strlen(val);
  char *out = malloc(vlen + dlen + 2);
  if (!out) return NULL;
  size_t pref = (size_t)(dot - val);
  memcpy(out, val, pref);
  memcpy(out + pref, decimal, dlen);
  strcpy(out + pref + dlen, dot + 1);
  return out;
}

/* Single-pass %1..%N substitution without re-expanding replaced text. */
static char *substitute_args(const char *tmpl, char **args, int nargs) {
  if (nargs <= 0) return strdup(tmpl);
  size_t cap = strlen(tmpl) + 64, len = 0;
  char *out = malloc(cap);
  if (!out) return strdup(tmpl);

  for (const char *p = tmpl; *p;) {
    const char *sub = NULL;
    size_t skip = 0;
    if (*p == '%' && p[1] >= '1' && p[1] <= '9') {
      int idx = 0;
      const char *q = p + 1;
      while (*q >= '0' && *q <= '9') {
        idx = idx * 10 + (*q - '0');
        q++;
      }
      if (idx >= 1 && idx <= nargs) {
        sub = args[idx - 1];
        skip = (size_t)(q - p);
      }
    }
    if (sub) {
      size_t slen = strlen(sub);
      while (len + slen + 1 >= cap) {
        cap *= 2;
        char *nb = realloc(out, cap);
        if (!nb) {
          free(out);
          return strdup(tmpl);
        }
        out = nb;
      }
      memcpy(out + len, sub, slen);
      len += slen;
      p += skip;
    } else {
      if (len + 2 >= cap) {
        cap *= 2;
        char *nb = realloc(out, cap);
        if (!nb) {
          free(out);
          return strdup(tmpl);
        }
        out = nb;
      }
      out[len++] = *p++;
    }
  }
  out[len] = '\0';
  return out;
}

static JVal *load_json_file(const char *path) {
  char *txt = read_file_alloc(path, NULL);
  if (!txt) return NULL;
  JVal *v = jparse(txt);
  free(txt);
  return v;
}

int main(int argc, char **argv) {
  const char *count_str = NULL;
  bool number_only = false;
  int idx = 1;

  if (idx < argc && strcmp(argv[idx], "--number") == 0) {
    if (idx + 1 >= argc || !is_plain_number(argv[idx + 1])) {
      fprintf(stderr, "Usage: omarchy-i18n --number <value>\n");
      return 1;
    }
    number_only = true;
    idx++;
  } else if (idx < argc && strcmp(argv[idx], "--count") == 0) {
    if (idx + 1 >= argc || !is_int_str(argv[idx + 1])) {
      fprintf(stderr, "Usage: omarchy-i18n [--count <n>] <key> [args...]\n");
      return 1;
    }
    count_str = argv[idx + 1];
    idx += 2;
  }

  if (!number_only && (idx >= argc || !argv[idx][0])) {
    fprintf(stderr, "Usage: omarchy-i18n [--count <n>] <key> [args...]\n");
    return 1;
  }

  const char *key = number_only ? "__number" : argv[idx++];
  int rem_argc = argc - idx;
  char **rem_argv = argv + idx;

  char om_path[PATH_MAX], i18n_dir[PATH_MAX], lang_file[PATH_MAX];
  omarchy_dir(om_path, sizeof(om_path));
  snprintf(i18n_dir, sizeof(i18n_dir), "%s/default/i18n", om_path);

  const char *lf_env = getenv("OMARCHY_LANGUAGE_FILE");
  if (lf_env && lf_env[0]) {
    snprintf(lang_file, sizeof(lang_file), "%s", lf_env);
  } else {
    char cfg[PATH_MAX];
    xdg_config_home(cfg, sizeof(cfg));
    snprintf(lang_file, sizeof(lang_file), "%s/omarchy/language", cfg);
  }

  char language[32] = "en";
  char raw_lang[128] = "";
  if (read_small_file(lang_file, raw_lang, sizeof(raw_lang))) {
    char clean[128];
    size_t j = 0;
    for (size_t i = 0; raw_lang[i] && j + 1 < sizeof(clean); i++) {
      if (!isspace((unsigned char)raw_lang[i])) clean[j++] = raw_lang[i];
    }
    clean[j] = '\0';
    if (valid_lang_tag(clean)) {
      char cpath[PATH_MAX];
      snprintf(cpath, sizeof(cpath), "%s/%s/cli.json", i18n_dir, clean);
      if (file_exists(cpath)) snprintf(language, sizeof(language), "%s", clean);
    }
  }

  char reg_path[PATH_MAX], lang_cat[PATH_MAX], en_cat[PATH_MAX];
  snprintf(reg_path, sizeof(reg_path), "%s/locales.json", i18n_dir);
  snprintf(lang_cat, sizeof(lang_cat), "%s/%s/cli.json", i18n_dir, language);
  snprintf(en_cat, sizeof(en_cat), "%s/en/cli.json", i18n_dir);

  JVal *reg = load_json_file(reg_path);
  JVal *r_lang = (reg && reg->type == J_OBJ) ? jobj_get(reg, language) : NULL;
  const char *decimal =
      (r_lang && r_lang->type == J_OBJ) ? jobj_get_str(r_lang, "decimal", ".") : ".";
  const char *zero_digit = (r_lang && r_lang->type == J_OBJ)
                               ? jobj_get_str(r_lang, "zeroDigit", "0")
                               : "0";

  if (number_only) {
    char *loc = localize_num_str(rem_argv[0], decimal, zero_digit);
    if (loc) {
      fputs(loc, stdout);
      free(loc);
      jval_free(reg);
      return 0;
    }
    /* Non-Latin digit fallback via upstream jq. */
    goto jq_fallback;
  }

  /* Check if any numeric arg needs non-ASCII digit localization. */
  bool need_jq = false;
  if (strcmp(zero_digit, "0") != 0) {
    for (int i = 0; i < rem_argc; i++) {
      if (is_plain_number(rem_argv[i])) {
        need_jq = true;
        break;
      }
    }
  }

  if (!need_jq) {
    JVal *lcat = file_exists(lang_cat) ? load_json_file(lang_cat) : NULL;
    JVal *ecat = (strcmp(language, "en") != 0 && file_exists(en_cat))
                     ? load_json_file(en_cat)
                     : NULL;

    JVal *entry = NULL;
    const char *from_lang = "en";
    if (lcat && lcat->type == J_OBJ) {
      JVal *v = jobj_get(lcat, key);
      if (v && v->type != J_NULL && !(v->type == J_STR && v->u.s[0] == '\0')) {
        entry = v;
        from_lang = language;
      }
    }
    if (!entry && ecat && ecat->type == J_OBJ) {
      JVal *v = jobj_get(ecat, key);
      if (v && v->type != J_NULL && !(v->type == J_STR && v->u.s[0] == '\0')) {
        entry = v;
        from_lang = "en";
      }
    }
    if (!entry && strcmp(language, "en") == 0 && lcat && lcat->type == J_OBJ) {
      JVal *v = jobj_get(lcat, key);
      if (v && v->type != J_NULL && !(v->type == J_STR && v->u.s[0] == '\0')) {
        entry = v;
        from_lang = "en";
      }
    }

    const char *tmpl = NULL;
    if (!entry) {
      tmpl = key;
    } else if (entry->type == J_STR) {
      tmpl = entry->u.s;
    } else if (entry->type == J_OBJ) {
      if (!count_str) {
        tmpl = jobj_get_str(entry, "other", key);
      } else if (strcmp(from_lang, "en") == 0) {
        long long n = atoll(count_str);
        tmpl = jobj_get_str(entry, (n == 1) ? "one" : "other",
                            jobj_get_str(entry, "other", key));
      } else {
        jval_free(lcat);
        jval_free(ecat);
        goto jq_fallback;
      }
    } else {
      tmpl = key;
    }

    char **loc_args = NULL;
    if (rem_argc > 0) {
      loc_args = calloc((size_t)rem_argc, sizeof(char *));
      for (int i = 0; i < rem_argc; i++) {
        char *l = localize_num_str(rem_argv[i], decimal, zero_digit);
        loc_args[i] = l ? l : strdup(rem_argv[i]);
      }
    }

    char *res = substitute_args(tmpl, loc_args, rem_argc);
    fputs(res, stdout);
    free(res);
    for (int i = 0; i < rem_argc; i++) free(loc_args[i]);
    free(loc_args);
    jval_free(lcat);
    jval_free(ecat);
    jval_free(reg);
    return 0;
  }

jq_fallback:
  jval_free(reg);
  {
    const char *lc = file_exists(lang_cat) ? lang_cat : "/dev/null";
    const char *ec = file_exists(en_cat) ? en_cat : "/dev/null";
    const char *rg = file_exists(reg_path) ? reg_path : "/dev/null";
    const char *filter =
        "include \"plural\"; "
        "def present: . != null and . != \"\"; "
        "($lang[0] // {}) as $l | ($en[0] // {}) as $e | ($registry[0][$language] // {}) as $r "
        "| (if ($l[$key] | present) then [$l[$key], $language] "
        "   elif ($e[$key] | present) then [$e[$key], \"en\"] "
        "   else [$key, \"en\"] end) as [$entry, $from] "
        "| (if $count == null then (if ($entry | type) == \"object\" then $entry.other else $entry end) "
        "   else ($entry | plural_pick($from; $count)) end) as $string "
        "| [$string // $key] + ($ARGS.positional | map(localize_number($r.decimal // \".\"; $r.zeroDigit // \"0\"))) "
        "| map(tostring + \"\\u0000\") | add";

    char **jav = calloc((size_t)rem_argc + 20, sizeof(char *));
    int ji = 0;
    jav[ji++] = "jq";
    jav[ji++] = "-j";
    jav[ji++] = "-n";
    jav[ji++] = "-L";
    jav[ji++] = i18n_dir;
    jav[ji++] = "--arg";
    jav[ji++] = "key";
    jav[ji++] = (char *)key;
    jav[ji++] = "--arg";
    jav[ji++] = "language";
    jav[ji++] = language;
    jav[ji++] = "--argjson";
    jav[ji++] = "count";
    jav[ji++] = count_str ? (char *)count_str : "null";
    jav[ji++] = "--slurpfile";
    jav[ji++] = "lang";
    jav[ji++] = (char *)lc;
    jav[ji++] = "--slurpfile";
    jav[ji++] = "en";
    jav[ji++] = (char *)ec;
    jav[ji++] = "--slurpfile";
    jav[ji++] = "registry";
    jav[ji++] = (char *)rg;
    jav[ji++] = (char *)filter;
    jav[ji++] = "--args";
    jav[ji++] = "--";
    for (int i = 0; i < rem_argc; i++) jav[ji++] = rem_argv[i];
    jav[ji] = NULL;

    /* Run jq capturing NUL-delimited output directly into a pipe. */
    int pfd[2];
    if (pipe(pfd) < 0) return 1;
    pid_t pid = fork();
    if (pid == 0) {
      int dn = open("/dev/null", O_RDWR);
      if (dn >= 0) {
        dup2(dn, STDIN_FILENO);
        dup2(dn, STDERR_FILENO);
        if (dn > STDERR_FILENO) close(dn);
      }
      close(pfd[0]);
      dup2(pfd[1], STDOUT_FILENO);
      close(pfd[1]);
      execvp("jq", jav);
      _exit(127);
    }
    free(jav);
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
    waitpid(pid, NULL, 0);

    if (!buf || len == 0) {
      free(buf);
      if (number_only && rem_argc > 0) fputs(rem_argv[0], stdout);
      else {
        char *s = substitute_args(key, rem_argv, rem_argc);
        fputs(s, stdout);
        free(s);
      }
      return 0;
    }

    char *parts[64];
    int np = 0;
    for (size_t off = 0; off < len && np < 64;) {
      parts[np++] = buf + off;
      off += strlen(buf + off) + 1;
    }
    if (number_only) {
      if (np >= 2) fputs(parts[1], stdout);
    } else if (np >= 1) {
      char *s = substitute_args(parts[0], parts + 1, np - 1);
      fputs(s, stdout);
      free(s);
    }
    free(buf);
    return 0;
  }
}
