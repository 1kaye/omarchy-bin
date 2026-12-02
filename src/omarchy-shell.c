#include "common.h"
#include <stdint.h>

/* RFC 1321 MD5 for matching Quickshell's shell socket hash without md5sum. */
typedef struct {
  uint32_t state[4];
  uint64_t count;
  uint8_t buf[64];
} Md5Ctx;

static const uint32_t md5_k[64] = {
    0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a,
    0xa8304613, 0xfd469501, 0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be,
    0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821, 0xf61e2562, 0xc040b340,
    0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
    0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8,
    0x676f02d9, 0x8d2a4c8a, 0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c,
    0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70, 0x289b7ec6, 0xeaa127fa,
    0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
    0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92,
    0xffeff47d, 0x85845dd1, 0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1,
    0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391};

static const uint8_t md5_s[64] = {
    7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
    5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20,
    4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
    6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21};

static void md5_transform(uint32_t state[4], const uint8_t block[64]) {
  uint32_t m[16];
  for (int i = 0; i < 16; i++) {
    m[i] = (uint32_t)block[i * 4] | ((uint32_t)block[i * 4 + 1] << 8) |
           ((uint32_t)block[i * 4 + 2] << 16) |
           ((uint32_t)block[i * 4 + 3] << 24);
  }
  uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
  for (int i = 0; i < 64; i++) {
    uint32_t f, g;
    if (i < 16) {
      f = (b & c) | ((~b) & d);
      g = (uint32_t)i;
    } else if (i < 32) {
      f = (d & b) | ((~d) & c);
      g = (uint32_t)((5 * i + 1) % 16);
    } else if (i < 48) {
      f = b ^ c ^ d;
      g = (uint32_t)((3 * i + 5) % 16);
    } else {
      f = c ^ (b | (~d));
      g = (uint32_t)((7 * i) % 16);
    }
    f += a + md5_k[i] + m[g];
    a = d;
    d = c;
    c = b;
    b += (f << md5_s[i]) | (f >> (32 - md5_s[i]));
  }
  state[0] += a;
  state[1] += b;
  state[2] += c;
  state[3] += d;
}

static void md5_sum(const uint8_t *data, size_t len, char hex_out[33]) {
  Md5Ctx ctx = {{0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476}, 0, {0}};
  size_t i = 0;
  ctx.count = (uint64_t)len * 8;
  while (i + 64 <= len) {
    md5_transform(ctx.state, data + i);
    i += 64;
  }
  uint8_t tail[128] = {0};
  size_t rem = len - i;
  if (rem > 0) memcpy(tail, data + i, rem);
  tail[rem] = 0x80;
  size_t total = (rem < 56) ? 64 : 128;
  for (int b = 0; b < 8; b++) tail[total - 8 + b] = (uint8_t)(ctx.count >> (b * 8));
  md5_transform(ctx.state, tail);
  if (total == 128) md5_transform(ctx.state, tail + 64);
  for (int j = 0; j < 4; j++) {
    for (int b = 0; b < 4; b++) {
      snprintf(hex_out + (j * 4 + b) * 2, 3, "%02x",
               (ctx.state[j] >> (b * 8)) & 0xff);
    }
  }
  hex_out[32] = '\0';
}

static int g_quiet = 0;

static void fail_exit(const char *msg) {
  if (g_quiet) exit(0);
  fprintf(stderr, "%s\n", msg);
  exit(1);
}

static void print_usage(void) {
  printf("Usage: omarchy-shell [-q] <target> <method> [args...]\n\n"
         "Forwards an IPC call to the running Omarchy shell. The shell is expected\n"
         "to already be running; this command does not start it.\n\n"
         "Options:\n"
         "  -q  Quiet best-effort mode. Suppress output and return success even when\n"
         "      the shell, target, method, or arguments are unavailable.\n\n"
         "Examples:\n"
         "  omarchy-shell shell ping\n"
         "  omarchy-shell -q omarchy.indicators refresh\n"
         "  omarchy-shell shell listPlugins\n"
         "  omarchy-shell shell toggle omarchy.menu '{\"menu\":\"root\"}'\n");
}

static int parse_timeout_ms(const char *s) {
  if (!s || !s[0]) return 2000;
  char *end = NULL;
  double val = strtod(s, &end);
  if (end == s || val <= 0) return 2000;
  if (strcmp(end, "ms") == 0) return (int)val;
  if (strcmp(end, "m") == 0) return (int)(val * 60000.0);
  if (strcmp(end, "h") == 0) return (int)(val * 3600000.0);
  return (int)(val * 1000.0);
}

static void recover_wayland_display(const char *rdir) {
  const char *wd = getenv("WAYLAND_DISPLAY");
  char sock_path[PATH_MAX];
  if (wd && wd[0]) {
    if (wd[0] == '/') snprintf(sock_path, sizeof(sock_path), "%s", wd);
    else snprintf(sock_path, sizeof(sock_path), "%s/%s", rdir, wd);
    if (path_exists(sock_path)) return;
  }

  DIR *d = opendir(rdir);
  if (!d) return;
  char best[256] = "";
  time_t best_mt = 0;
  long best_ns = -1;
  struct dirent *ent;
  while ((ent = readdir(d)) != NULL) {
    if (strncmp(ent->d_name, "wayland-", 8) != 0) continue;
    const char *p = ent->d_name + 8;
    if (*p < '0' || *p > '9') continue;
    while (*p >= '0' && *p <= '9') p++;
    if (*p != '\0') continue;
    char full[PATH_MAX];
    snprintf(full, sizeof(full), "%s/%s", rdir, ent->d_name);
    struct stat st;
    if (stat(full, &st) == 0) {
      if (!best[0] || st.st_mtim.tv_sec > best_mt ||
          (st.st_mtim.tv_sec == best_mt && st.st_mtim.tv_nsec > best_ns)) {
        best_mt = st.st_mtim.tv_sec;
        best_ns = st.st_mtim.tv_nsec;
        snprintf(best, sizeof(best), "%s", ent->d_name);
      }
    }
  }
  closedir(d);
  if (best[0]) setenv("WAYLAND_DISPLAY", best, 1);
}

static bool has_sep_byte(int argc, char **argv) {
  for (int i = 0; i < argc; i++) {
    for (const char *p = argv[i]; *p; p++) {
      if (*p == '\x1e' || *p == '\x1f') return true;
    }
  }
  return false;
}

/* Returns 0=handled, 1=fallback to qs ipc, -1=failure. */
static int try_direct_socket(const char *sock_path, int argc, char **argv,
                             int timeout_ms, char **out_reply) {
  struct stat st;
  if (stat(sock_path, &st) != 0 || !S_ISSOCK(st.st_mode)) return 1;
  if (has_sep_byte(argc, argv)) return 1;

  int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return 1;

  struct sockaddr_un addr;
  memset(&addr, 0, sizeof(addr));
  addr.sun_family = AF_UNIX;
  if (strlen(sock_path) >= sizeof(addr.sun_path)) {
    close(fd);
    return 1;
  }
  snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", sock_path);
  if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
    close(fd);
    return 1;
  }

  size_t req_len = 1;
  for (int i = 0; i < argc; i++) req_len += strlen(argv[i]) + 1;
  char *req = malloc(req_len);
  if (!req) {
    close(fd);
    return -1;
  }
  size_t pos = 0;
  for (int i = 0; i < argc; i++) {
    if (i > 0) req[pos++] = '\x1f';
    size_t l = strlen(argv[i]);
    memcpy(req + pos, argv[i], l);
    pos += l;
  }
  req[pos++] = '\x1e';

  size_t sent = 0;
  while (sent < pos) {
    ssize_t w = write(fd, req + sent, pos - sent);
    if (w <= 0) {
      if (w < 0 && errno == EINTR) continue;
      free(req);
      close(fd);
      return -1;
    }
    sent += (size_t)w;
  }
  free(req);
  shutdown(fd, SHUT_WR);

  size_t cap = 4096, len = 0;
  char *buf = malloc(cap);
  if (!buf) {
    close(fd);
    return -1;
  }
  long long deadline = monotonic_ms_now() + timeout_ms;
  while (true) {
    long long rem = deadline - monotonic_ms_now();
    if (rem <= 0) {
      free(buf);
      close(fd);
      return -1;
    }
    struct pollfd pfd = {.fd = fd, .events = POLLIN};
    int pr = poll(&pfd, 1, (int)rem);
    if (pr < 0) {
      if (errno == EINTR) continue;
      free(buf);
      close(fd);
      return -1;
    }
    if (pr == 0) {
      free(buf);
      close(fd);
      return -1;
    }
    if (len + 2048 >= cap) {
      cap *= 2;
      char *nb = realloc(buf, cap);
      if (!nb) {
        free(buf);
        close(fd);
        return -1;
      }
      buf = nb;
    }
    ssize_t n = read(fd, buf + len, cap - 1 - len);
    if (n > 0) {
      len += (size_t)n;
      buf[len] = '\0';
      if (memchr(buf, '\x1e', len)) break;
    } else if (n == 0) {
      break;
    } else if (errno != EINTR) {
      free(buf);
      close(fd);
      return -1;
    }
  }
  close(fd);
  buf[len] = '\0';

  if (len >= 5 && strncmp(buf, "SKIP\x1e", 5) == 0) {
    free(buf);
    return 1;
  }
  if (len >= 3 && strncmp(buf, "OK\x1f", 3) == 0) {
    char *rs = strchr(buf + 3, '\x1e');
    if (rs) {
      *rs = '\0';
      size_t olen = strlen(buf + 3);
      while (olen > 0 && buf[3 + olen - 1] == '\n') buf[3 + --olen] = '\0';
      *out_reply = strdup(buf + 3);
      free(buf);
      return 0;
    }
  }
  free(buf);
  return -1;
}

static bool is_redirectable_call(const char *t, const char *m) {
  return (strcmp(t, "notifications") == 0 &&
          (strcmp(m, "ping") == 0 || strcmp(m, "dismiss") == 0)) ||
         (strcmp(t, "lock") == 0 &&
          (strcmp(m, "lock") == 0 || strcmp(m, "status") == 0 ||
           strcmp(m, "wake") == 0)) ||
         (strcmp(t, "omarchy.system-update") == 0 && strcmp(m, "clear") == 0) ||
         (strcmp(t, "background") == 0 && strcmp(m, "set") == 0) ||
         (strcmp(t, "shell") == 0 && strcmp(m, "ping") == 0);
}

static void read_configured_omarchy_path(char *out, size_t sz) {
  const char *conf = getenv("OMARCHY_CONF_FILE");
  if (!conf || !conf[0]) conf = "/etc/omarchy.conf";
  snprintf(out, sz, "/usr/share/omarchy");
  if (access(conf, R_OK) != 0) return;
  static const char cmd[] =
      "unset OMARCHY_PATH; [ -r \"$1\" ] && . \"$1\" 2>/dev/null; "
      "printf '%s' \"${OMARCHY_PATH:-/usr/share/omarchy}\"";
  char *argv[] = {"bash", "-c", (char *)cmd, "_", (char *)conf, NULL};
  char buf[PATH_MAX] = "";
  if (run_cmd_capture(argv, buf, sizeof(buf)) == 0 && buf[0]) {
    snprintf(out, sz, "%s", buf);
  }
}

static bool paths_same_file(const char *a, const char *b) {
  struct stat sa, sb;
  return stat(a, &sa) == 0 && stat(b, &sb) == 0 && sa.st_dev == sb.st_dev &&
         sa.st_ino == sb.st_ino;
}

int main(int argc, char **argv) {
  int idx = 1;
  if (idx < argc && strcmp(argv[idx], "-q") == 0) {
    g_quiet = 1;
    idx++;
  }
  if (idx >= argc || strcmp(argv[idx], "-h") == 0 ||
      strcmp(argv[idx], "--help") == 0) {
    print_usage();
    return 0;
  }
  int npos = argc - idx;
  if (npos < 2) fail_exit("Usage: omarchy-shell <target> <method> [args...]");

  const char *om_env = getenv("OMARCHY_PATH");
  if (!om_env || !om_env[0]) fail_exit("OMARCHY_PATH is not set");

  char shell_qml[PATH_MAX];
  snprintf(shell_qml, sizeof(shell_qml), "%s/shell/shell.qml", om_env);
  if (!file_exists(shell_qml)) {
    char msg[PATH_MAX + 64];
    snprintf(msg, sizeof(msg), "omarchy-shell config not found: %s", shell_qml);
    fail_exit(msg);
  }

  char rdir[PATH_MAX];
  runtime_dir(rdir, sizeof(rdir));
  recover_wayland_display(rdir);
  const char *wd = getenv("WAYLAND_DISPLAY");
  if (!wd || !wd[0]) fail_exit("omarchy-shell is not running");

  char *args_vec[256];
  if (npos + 2 >= 256) fail_exit("Too many arguments");
  int ac = 0;
  for (int i = idx; i < argc; i++) args_vec[ac++] = argv[i];
  if (ac == 3 && strcmp(args_vec[0], "shell") == 0 &&
      (strcmp(args_vec[1], "summon") == 0 ||
       strcmp(args_vec[1], "toggle") == 0)) {
    args_vec[ac++] = "{}";
  }

  char id_in[PATH_MAX + 256];
  snprintf(id_in, sizeof(id_in), "%s/shell\n%s", om_env, wd);
  char hex[33];
  md5_sum((const uint8_t *)id_in, strlen(id_in), hex);
  hex[16] = '\0';

  char sock_path[PATH_MAX];
  snprintf(sock_path, sizeof(sock_path), "%s/omarchy-shell-%s.sock", rdir, hex);

  int timeout_ms = parse_timeout_ms(getenv("OMARCHY_SHELL_IPC_TIMEOUT"));
  char *reply = NULL;
  int drc = try_direct_socket(sock_path, ac, args_vec, timeout_ms, &reply);
  if (drc == 0) {
    if (!g_quiet && reply && reply[0]) printf("%s\n", reply);
    free(reply);
    return 0;
  } else if (drc < 0) {
    fail_exit("omarchy-shell is not responding");
  }

  char shell_dir[PATH_MAX];
  snprintf(shell_dir, sizeof(shell_dir), "%s/shell", om_env);
  char *qargv[270];
  int qi = 0;
  qargv[qi++] = "qs";
  qargv[qi++] = "ipc";
  qargv[qi++] = "-n";
  qargv[qi++] = "-p";
  qargv[qi++] = shell_dir;
  qargv[qi++] = "call";
  qargv[qi++] = "--";
  for (int i = 0; i < ac; i++) qargv[qi++] = args_vec[i];
  qargv[qi] = NULL;

  char *qout = NULL;
  int qrc = run_cmd_alloc(qargv, timeout_ms, false, &qout);
  if (qrc == 124 || qrc == 137) {
    free(qout);
    fail_exit("omarchy-shell is not responding");
  }
  if (qrc != 0) {
    if (qrc == 255 && qout &&
        strncmp(qout, "No running instances for", 24) == 0 &&
        is_redirectable_call(args_vec[0], args_vec[1])) {
      char cfg_om[PATH_MAX];
      read_configured_omarchy_path(cfg_om, sizeof(cfg_om));
      if (paths_same_file(om_env, cfg_om)) {
        char *bargv[] = {"busctl", "--user", "--timeout=250ms", "-j",
                         "get-property", "org.freedesktop.systemd1",
                         "/org/freedesktop/systemd1",
                         "org.freedesktop.systemd1.Manager", "Environment", NULL};
        char *bout = NULL;
        if (run_cmd_alloc(bargv, 250, false, &bout) == 0 && bout) {
          char session[PATH_MAX] = "";
          const char *p = bout;
          while ((p = strstr(p, "\"OMARCHY_PATH=")) != NULL) {
            p += 14;
            const char *q = strchr(p, '"');
            if (!q) break;
            size_t l = (size_t)(q - p);
            if (l < sizeof(session)) {
              memcpy(session, p, l);
              session[l] = '\0';
            }
            p = q + 1;
          }
          if (session[0] && !paths_same_file(session, om_env)) {
            char sq[PATH_MAX];
            snprintf(sq, sizeof(sq), "%s/shell/shell.qml", session);
            if (file_exists(sq)) {
              unsetenv("BASH_ENV");
              setenv("OMARCHY_PATH", session, 1);
              free(bout);
              free(qout);
              execvp(argv[0], argv);
            }
          }
        }
        free(bout);
      }
    }
    free(qout);
    fail_exit("omarchy-shell is not running");
  }

  if (qout &&
      (strcmp(qout, "Target not found.") == 0 ||
       strcmp(qout, "Function not found.") == 0 ||
       strncmp(qout, "Too few arguments provided", 26) == 0 ||
       strcmp(qout, "Too many arguments provided") == 0)) {
    char *msg = strdup(qout);
    free(qout);
    fail_exit(msg ? msg : "omarchy-shell error");
  }
  if (qout && strncmp(qout, "Not ready to accept queries yet", 31) == 0) {
    free(qout);
    fail_exit("omarchy-shell is not ready");
  }

  if (!g_quiet && qout && qout[0]) printf("%s\n", qout);
  free(qout);
  return 0;
}
