#include "common.h"
#include <regex.h>
#include <signal.h>
#include <sys/prctl.h>
#include <time.h>

#define COREDUMP_MESSAGE_ID "fc2e22bc6ee647b6b90729ab34a250b1"
#define OOMD_KILL_MESSAGE_ID "d989611b15e44c9dbf31e3c81256e4ed"
#define OOM_KILL_MESSAGE_ID "fe6faa94e7774663a0da52717891d8ef"

/* nf-md-robot_dead (U+F16A1) and nf-md-memory (U+F035B) in UTF-8 */
#define CRASH_GLYPH "\xf3\xb1\x9a\xa1"
#define OOM_GLYPH "\xf3\xb0\x8d\x9b"

#define MAX_DEDUPE 128

typedef struct {
  char key[128];
  time_t ts;
} DedupeEntry;

static DedupeEntry last_notified[MAX_DEDUPE];
static int last_notified_n = 0;
static DedupeEntry last_oom_notified[MAX_DEDUPE];
static int last_oom_notified_n = 0;
static time_t last_oom_at = 0;

static volatile sig_atomic_t running = 1;
static pid_t journal_pid = -1;

static void on_signal(int sig) {
  (void)sig;
  running = 0;
}

static time_t dedupe_get(const DedupeEntry *tbl, int n, const char *key) {
  for (int i = 0; i < n; i++) {
    if (strcmp(tbl[i].key, key) == 0) return tbl[i].ts;
  }
  return 0;
}

static void dedupe_set(DedupeEntry *tbl, int *n, const char *key, time_t ts) {
  for (int i = 0; i < *n; i++) {
    if (strcmp(tbl[i].key, key) == 0) {
      tbl[i].ts = ts;
      return;
    }
  }
  int slot = (*n < MAX_DEDUPE) ? (*n)++ : 0;
  if (slot == 0 && *n == MAX_DEDUPE) {
    /* Evict oldest entry */
    for (int i = 1; i < MAX_DEDUPE; i++) {
      if (tbl[i].ts < tbl[slot].ts) slot = i;
    }
  }
  snprintf(tbl[slot].key, sizeof(tbl[slot].key), "%.127s", key);
  tbl[slot].ts = ts;
}

/* [OMARCHY-CUSTOM-KEEP: crash-watch-eof-and-json-hardening]
 * Use depth/quote-aware top-level JSON key lookup (hypr_json_find_key_top) and
 * full JSON string unescaping including \uXXXX (and UTF-16 surrogate pairs)
 * so embedded strings/nested fields cannot spoof top-level fields and control
 * characters encoded as \u0009/\u000a/\u000d are stripped consistently with jq. */
static int hex_digit_val(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

static bool parse_hex4(const char *p, unsigned int *out) {
  unsigned int v = 0;
  for (int i = 0; i < 4; i++) {
    int d = hex_digit_val(p[i]);
    if (d < 0) return false;
    v = (v << 4) | (unsigned int)d;
  }
  *out = v;
  return true;
}

static void append_utf8_filtered(unsigned int cp, char *out, size_t *j, size_t out_sz) {
  if (cp == 0 || cp == '\t' || cp == '\r' || cp == '\n') return;
  if (cp < 0x80) {
    if (*j + 1 < out_sz) out[(*j)++] = (char)cp;
  } else if (cp < 0x800) {
    if (*j + 2 < out_sz) {
      out[(*j)++] = (char)(0xC0 | (cp >> 6));
      out[(*j)++] = (char)(0x80 | (cp & 0x3F));
    }
  } else if (cp < 0x10000) {
    if (*j + 3 < out_sz) {
      out[(*j)++] = (char)(0xE0 | (cp >> 12));
      out[(*j)++] = (char)(0x80 | ((cp >> 6) & 0x3F));
      out[(*j)++] = (char)(0x80 | (cp & 0x3F));
    }
  } else if (cp <= 0x10FFFF) {
    if (*j + 4 < out_sz) {
      out[(*j)++] = (char)(0xF0 | (cp >> 18));
      out[(*j)++] = (char)(0x80 | ((cp >> 12) & 0x3F));
      out[(*j)++] = (char)(0x80 | ((cp >> 6) & 0x3F));
      out[(*j)++] = (char)(0x80 | (cp & 0x3F));
    }
  }
}

/* Extract a top-level JSON string field from a single journalctl JSON line.
 * Strips \t, \r, \n; returns false if missing, empty, or non-string. */
static bool json_extract_str_field(const char *line, const char *key,
                                   char *out, size_t out_sz) {
  out[0] = '\0';
  const char *a = NULL;
  if (!hypr_json_find_key_top(line, key, &a) || *a != '"') return false;
  a++;
  size_t j = 0;
  while (*a && *a != '"') {
    if (*a == '\\' && a[1]) {
      a++;
      char c = *a++;
      if (c == 'n' || c == 'r' || c == 't') continue;
      if (c == 'b') {
        append_utf8_filtered('\b', out, &j, out_sz);
      } else if (c == 'f') {
        append_utf8_filtered('\f', out, &j, out_sz);
      } else if (c == 'u') {
        unsigned int cp = 0;
        if (parse_hex4(a, &cp)) {
          a += 4;
          if (cp >= 0xD800 && cp <= 0xDBFF && a[0] == '\\' && a[1] == 'u') {
            unsigned int lo = 0;
            if (parse_hex4(a + 2, &lo) && lo >= 0xDC00 && lo <= 0xDFFF) {
              a += 6;
              cp = 0x10000 + (((cp - 0xD800) << 10) | (lo - 0xDC00));
            }
          }
          append_utf8_filtered(cp, out, &j, out_sz);
        }
      } else {
        append_utf8_filtered((unsigned char)c, out, &j, out_sz);
      }
    } else {
      unsigned char ch = (unsigned char)*a++;
      if (ch == '\t' || ch == '\r' || ch == '\n') continue;
      if (j + 1 < out_sz) out[j++] = (char)ch;
    }
  }
  out[j] = '\0';
  return j > 0;
}

static bool is_hex8_or_digits(const char *s) {
  if (!s || !*s) return false;
  if (is_numeric(s)) return true;
  if (strlen(s) != 8) return false;
  for (size_t i = 0; i < 8; i++) {
    if (!isxdigit((unsigned char)s[i])) return false;
  }
  return true;
}

static bool read_desktop_name(const char *desktop_path, char *out, size_t out_sz) {
  FILE *fp = fopen(desktop_path, "r");
  if (!fp) return false;
  char line[512];
  bool in_entry = false;
  bool found = false;
  while (fgets(line, sizeof(line), fp)) {
    size_t l = strlen(line);
    while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = '\0';
    if (line[0] == '[') {
      in_entry = (strcmp(line, "[Desktop Entry]") == 0);
      continue;
    }
    if (in_entry && strncmp(line, "Name=", 5) == 0 && line[5] != '\0') {
      snprintf(out, out_sz, "%s", line + 5);
      found = true;
      break;
    }
  }
  fclose(fp);
  return found;
}

static void oom_app_name(const char *unit_in, char *out, size_t out_sz) {
  out[0] = '\0';
  if (strncmp(unit_in, "app-", 4) != 0) return;
  if (!ends_with(unit_in, ".scope") && !ends_with(unit_in, ".service")) return;

  char trimmed[256];
  snprintf(trimmed, sizeof(trimmed), "%.255s", unit_in);
  size_t l = strlen(trimmed);
  if (ends_with(trimmed, ".scope")) trimmed[l - 6] = '\0';
  else if (ends_with(trimmed, ".service")) trimmed[l - 8] = '\0';

  char unesc[256] = "";
  char *eu[] = {"systemd-escape", "--unescape", "--", trimmed, NULL};
  if (run_cmd_capture(eu, unesc, sizeof(unesc)) != 0 || !unesc[0]) return;

  char *slash = strrchr(unesc, '/');
  if (slash && is_hex8_or_digits(slash + 1)) {
    *slash = '\0';
  }
  slash = strrchr(unesc, '/');
  char id[128];
  snprintf(id, sizeof(id), "%.127s", slash ? slash + 1 : unesc);
  char *at = strchr(id, '@');
  if (at) *at = '\0';
  if (!id[0]) return;

  /* Fallback terminal launches run through xdg-terminal-exec, so UWSM names
   * the scope after the wrapper rather than the terminal itself. */
  if (strcmp(id, "xdg-terminal-exec") == 0) {
    char term_id[160] = "";
    char *xte_argv[] = {"xdg-terminal-exec", "--print-id", NULL};
    if (run_cmd_capture(xte_argv, term_id, sizeof(term_id)) == 0 && term_id[0]) {
      char *colon = strchr(term_id, ':');
      if (colon) *colon = '\0';
      if (ends_with(term_id, ".desktop")) {
        term_id[strlen(term_id) - 8] = '\0';
      }
      if (term_id[0]) {
        snprintf(id, sizeof(id), "%.127s", term_id);
      }
    }
  }

  char id_nostable[128], id_lower[128];
  snprintf(id_nostable, sizeof(id_nostable), "%s", id);
  if (ends_with(id_nostable, "-stable")) {
    id_nostable[strlen(id_nostable) - 7] = '\0';
  }
  size_t il = strlen(id);
  for (size_t i = 0; i <= il && i < sizeof(id_lower); i++) {
    id_lower[i] = (char)tolower((unsigned char)id[i]);
  }
  id_lower[sizeof(id_lower) - 1] = '\0';

  const char *cands[3] = {id, id_nostable, id_lower};

  char dirs_buf[1024];
  const char *xdh = getenv("XDG_DATA_HOME");
  const char *xdd = getenv("XDG_DATA_DIRS");
  char def_dh[320];
  if (!xdh || !xdh[0]) {
    snprintf(def_dh, sizeof(def_dh), "%s/.local/share", get_home());
    xdh = def_dh;
  }
  if (!xdd || !xdd[0]) xdd = "/usr/local/share:/usr/share";
  snprintf(dirs_buf, sizeof(dirs_buf), "%.400s:%.550s", xdh, xdd);

  char *sp = NULL;
  for (char *dir = strtok_r(dirs_buf, ":", &sp); dir; dir = strtok_r(NULL, ":", &sp)) {
    char appdir[512];
    snprintf(appdir, sizeof(appdir), "%.450s/applications", dir);
    if (!dir_exists(appdir)) continue;
    for (int ci = 0; ci < 3; ci++) {
      char df[640];
      snprintf(df, sizeof(df), "%s/%.127s.desktop", appdir, cands[ci]);
      if (read_desktop_name(df, out, out_sz)) return;
    }
  }

  /* Reverse-DNS fallback: org.foo.Bar -> Bar */
  char *d1 = strchr(id, '.');
  if (d1 && strchr(d1 + 1, '.')) {
    char *lastd = strrchr(id, '.');
    snprintf(out, out_sz, "%s", lastd + 1);
  } else {
    snprintf(out, out_sz, "%s", id);
  }
}

static bool has_default_agent(void) {
  char path[640], buf[128] = "";
  snprintf(path, sizeof(path), "%s/.config/omarchy/defaults/agent", get_home());
  return read_small_file(path, buf, sizeof(buf)) && buf[0] != '\0';
}

static bool is_crash_muted(const char *name) {
  char path[640];
  snprintf(path, sizeof(path), "%s/.local/state/omarchy/toggles/crash-ignore/%s",
           get_home(), name);
  return file_exists(path);
}

static bool announce_crash(const char *comm, const char *pid,
                           const char *exe, const char *sig_name) {
  char *wait_argv[] = {"omarchy-notification-wait", NULL};
  if (run_cmd_capture(wait_argv, NULL, 0) != 0) return false;

  char title[256] = "", body[256] = "";
  char *i1[] = {"omarchy-i18n", "crash.processCrashed", (char *)comm, NULL};
  char *i2[] = {"omarchy-i18n", "crash.diagnose", NULL};
  run_cmd_capture(i1, title, sizeof(title));
  run_cmd_capture(i2, body, sizeof(body));

  char *send_argv[] = {"omarchy-notification-send",
                       "--urgency", "critical",
                       "--glyph", CRASH_GLYPH,
                       title, body,
                       "--exec", "omarchy-agent-crash",
                       (char *)pid, (char *)comm, (char *)exe, (char *)sig_name,
                       NULL};
  return run_cmd_capture(send_argv, NULL, 0) == 0;
}

static bool oom_unit_survived(const char *unit) {
  if (!unit || !unit[0] || strcmp(unit, "-") == 0) return false;
  char out[512] = "";
  char *argv[] = {"systemctl", "--user", "show",
                  "--property=OOMPolicy", "--property=ActiveState",
                  "--", (char *)unit, NULL};
  if (run_cmd_capture(argv, out, sizeof(out)) != 0 || !out[0]) return false;

  bool policy_continue = false, state_active = false;
  char *sp = NULL;
  for (char *ln = strtok_r(out, "\n", &sp); ln; ln = strtok_r(NULL, "\n", &sp)) {
    if (strcmp(ln, "OOMPolicy=continue") == 0) policy_continue = true;
    else if (strcmp(ln, "ActiveState=active") == 0) state_active = true;
  }
  return policy_continue && state_active;
}

static bool announce_oom(const char *app_name, bool survived) {
  char *wait_argv[] = {"omarchy-notification-wait", NULL};
  if (run_cmd_capture(wait_argv, NULL, 0) != 0) return false;

  char title[256] = "", body[256] = "";
  char *i1[] = {"omarchy-i18n", "oom.title", NULL};
  run_cmd_capture(i1, title, sizeof(title));
  if (survived) {
    if (app_name && app_name[0]) {
      char *i2[] = {"omarchy-i18n", "oom.stoppedProcess", (char *)app_name, NULL};
      run_cmd_capture(i2, body, sizeof(body));
    } else {
      char *i2[] = {"omarchy-i18n", "oom.stoppedProcessGeneric", NULL};
      run_cmd_capture(i2, body, sizeof(body));
    }
  } else if (app_name && app_name[0]) {
    char *i2[] = {"omarchy-i18n", "oom.closed", (char *)app_name, NULL};
    run_cmd_capture(i2, body, sizeof(body));
  } else {
    char *i2[] = {"omarchy-i18n", "oom.closedGeneric", NULL};
    run_cmd_capture(i2, body, sizeof(body));
  }

  char *send_argv[] = {"omarchy-notification-send",
                       "--urgency", "critical",
                       "--glyph", OOM_GLYPH,
                       title, body, NULL};
  return run_cmd_capture(send_argv, NULL, 0) == 0;
}

int main(void) {
  struct sigaction sa;
  memset(&sa, 0, sizeof(sa));
  sa.sa_handler = on_signal;
  sigaction(SIGTERM, &sa, NULL);
  sigaction(SIGINT, &sa, NULL);

  int dedupe_seconds = 60;
  const char *ds = getenv("OMARCHY_CRASH_DEDUPE_SECONDS");
  if (ds && is_numeric(ds)) dedupe_seconds = atoi(ds);

  int oom_grace_seconds = 15;
  const char *og = getenv("OMARCHY_OOM_CRASH_GRACE_SECONDS");
  if (og && is_numeric(og)) oom_grace_seconds = atoi(og);

  regex_t ignore_re;
  bool has_ignore_re = false;
  const char *ign = getenv("OMARCHY_CRASH_IGNORE");
  if (ign && ign[0] && regcomp(&ignore_re, ign, REG_EXTENDED | REG_NOSUB) == 0) {
    has_ignore_re = true;
  }

  int pfd[2];
  if (pipe(pfd) < 0) return 1;
  fcntl(pfd[0], F_SETFD, FD_CLOEXEC);
  fcntl(pfd[1], F_SETFD, FD_CLOEXEC);

  pid_t parent_pid = getpid();
  journal_pid = fork();
  if (journal_pid < 0) {
    close(pfd[0]);
    close(pfd[1]);
    return 1;
  }
  if (journal_pid == 0) {
    prctl(PR_SET_PDEATHSIG, SIGTERM);
    if (getppid() != parent_pid) _exit(1);
    signal(SIGTERM, SIG_DFL);
    signal(SIGINT, SIG_DFL);
    int devnull = open("/dev/null", O_RDWR);
    if (devnull >= 0) {
      dup2(devnull, STDIN_FILENO);
      dup2(devnull, STDERR_FILENO);
      if (devnull > STDERR_FILENO) close(devnull);
    }
    dup2(pfd[1], STDOUT_FILENO);
    close(pfd[0]);
    close(pfd[1]);
    execlp("journalctl", "journalctl", "-f", "-n", "0", "-o", "json",
           "MESSAGE_ID=" COREDUMP_MESSAGE_ID,
           "MESSAGE_ID=" OOMD_KILL_MESSAGE_ID,
           "MESSAGE_ID=" OOM_KILL_MESSAGE_ID, (char *)NULL);
    _exit(127);
  }
  close(pfd[1]);

  FILE *fp = fdopen(pfd[0], "r");
  if (!fp) {
    close(pfd[0]);
    kill(journal_pid, SIGTERM);
    waitpid(journal_pid, NULL, 0);
    return 1;
  }

  uid_t my_uid = getuid();
  char *line = NULL;
  size_t cap = 0;

  while (running) {
    /* [OMARCHY-CUSTOM-KEEP: crash-watch-eof-and-json-hardening] Clear errno and
     * require ferror(fp) before treating EINTR as retryable so a clean EOF after
     * a prior EINTR can never trigger a 100% CPU busy-spin loop. */
    errno = 0;
    ssize_t n = getline(&line, &cap, fp);
    if (n <= 0) {
      if (ferror(fp) && errno == EINTR && running) {
        clearerr(fp);
        continue;
      }
      break;
    }

    char msg_id[64], uid_s[32], comm[128], pid_s[32], exe[512], sig_name[64];
    char user_unit[256], rt_us[32], cd_us[32];

    if (!json_extract_str_field(line, "MESSAGE_ID", msg_id, sizeof(msg_id))) continue;
    if (!json_extract_str_field(line, "_UID", uid_s, sizeof(uid_s)) || !is_numeric(uid_s)) continue;
    if ((uid_t)strtoul(uid_s, NULL, 10) != my_uid) continue;

    bool has_unit = json_extract_str_field(line, "USER_UNIT", user_unit, sizeof(user_unit));
    bool has_rt = json_extract_str_field(line, "__REALTIME_TIMESTAMP", rt_us, sizeof(rt_us));

    if (strcmp(msg_id, OOMD_KILL_MESSAGE_ID) == 0 ||
        strcmp(msg_id, OOM_KILL_MESSAGE_ID) == 0) {
      if (has_unit && ends_with(user_unit, ".slice")) continue;

      time_t now = time(NULL);
      last_oom_at = now;
      if (has_rt && is_numeric(rt_us) && strlen(rt_us) >= 7) {
        last_oom_at = (time_t)(atoll(rt_us) / 1000000LL);
      }

      char oom_app[128] = "";
      if (has_unit) oom_app_name(user_unit, oom_app, sizeof(oom_app));
      bool survived = (strcmp(msg_id, OOM_KILL_MESSAGE_ID) == 0 &&
                       has_unit && oom_unit_survived(user_unit));
      char oom_key[144];
      snprintf(oom_key, sizeof(oom_key), "%s:%d",
               oom_app[0] ? oom_app : "generic", survived ? 1 : 0);

      time_t prev = dedupe_get(last_oom_notified, last_oom_notified_n, oom_key);
      if (prev && (now - prev) < dedupe_seconds) continue;

      if (!running) break;
      if (announce_oom(oom_app, survived)) {
        dedupe_set(last_oom_notified, &last_oom_notified_n, oom_key, now);
      }
      continue;
    }

    if (!json_extract_str_field(line, "COREDUMP_PID", pid_s, sizeof(pid_s)) ||
        !is_numeric(pid_s)) {
      continue;
    }
    if (!has_default_agent()) continue;

    bool has_cd = json_extract_str_field(line, "COREDUMP_TIMESTAMP", cd_us, sizeof(cd_us));
    time_t now = time(NULL);
    time_t crash_at = now;
    if (has_cd && is_numeric(cd_us) && strlen(cd_us) >= 7) {
      crash_at = (time_t)(atoll(cd_us) / 1000000LL);
    }
    if (last_oom_at && crash_at >= last_oom_at - 1 &&
        (crash_at - last_oom_at) <= oom_grace_seconds) {
      continue;
    }

    if (!json_extract_str_field(line, "COREDUMP_COMM", comm, sizeof(comm))) {
      snprintf(comm, sizeof(comm), "-");
    }
    if (!json_extract_str_field(line, "COREDUMP_EXE", exe, sizeof(exe))) {
      snprintf(exe, sizeof(exe), "-");
    }
    if (!json_extract_str_field(line, "COREDUMP_SIGNAL_NAME", sig_name, sizeof(sig_name))) {
      snprintf(sig_name, sizeof(sig_name), "-");
    }

    const char *src_name = (exe[0] == '/') ? exe : comm;
    const char *slash = strrchr(src_name, '/');
    const char *base = slash ? slash + 1 : src_name;
    char name[128];
    if (!base[0] || strcmp(base, "-") == 0 || strcmp(base, ".") == 0 ||
        strcmp(base, "..") == 0) {
      snprintf(name, sizeof(name), "unknown");
    } else {
      snprintf(name, sizeof(name), "%.127s", base);
    }

    if (has_ignore_re && regexec(&ignore_re, name, 0, NULL, 0) == 0) continue;
    if (strncmp(name, "omarchy-crash-", 14) == 0 ||
        strncmp(name, "omarchy-agent-", 14) == 0) {
      continue;
    }
    if (is_crash_muted(name)) continue;

    time_t prev = dedupe_get(last_notified, last_notified_n, name);
    if (prev && (now - prev) < dedupe_seconds) continue;

    if (!running) break;
    if (announce_crash(name, pid_s, exe, sig_name)) {
      dedupe_set(last_notified, &last_notified_n, name, now);
    }
  }

  free(line);
  fclose(fp);
  if (has_ignore_re) regfree(&ignore_re);
  if (journal_pid > 0) {
    kill(journal_pid, SIGTERM);
    while (waitpid(journal_pid, NULL, 0) < 0 && errno == EINTR) {
    }
  }
  return 0;
}
