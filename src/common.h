#ifndef OMARCHY_LITE_COMMON_H
#define OMARCHY_LITE_COMMON_H

#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <limits.h>
#include <libgen.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define MAX_MONITORS 32
#define MAX_MODES 64

typedef struct {
  int id;
  char name[128];
  char description[256];
  char make[128];
  char model[128];
  char scale[64];
  double scaleVal;
  char refreshRateStr[64];
  double refreshRate;
  int width;
  int height;
  int physicalWidth;
  int physicalHeight;
  int x;
  int y;
  int transform;
  bool disabled;
  bool focused;
  bool dpmsStatus;
  char mirrorOf[128];
  char availableModes[MAX_MODES][48];
  int availableModeCount;
} HyprMonitor;

static inline const char *get_home(void) {
  const char *h = getenv("HOME");
  return (h && h[0]) ? h : "/root";
}

static inline bool file_exists(const char *path) {
  struct stat st;
  return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static inline bool dir_exists(const char *path) {
  struct stat st;
  return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static inline bool path_exists(const char *path) {
  struct stat st;
  return stat(path, &st) == 0;
}

static inline void mkdir_p(const char *dir) {
  char tmp[PATH_MAX];
  snprintf(tmp, sizeof(tmp), "%s", dir);
  size_t len = strlen(tmp);
  if (len == 0) return;
  if (tmp[len - 1] == '/') tmp[len - 1] = '\0';
  for (char *p = tmp + 1; *p; p++) {
    if (*p == '/') {
      *p = '\0';
      mkdir(tmp, 0755);
      *p = '/';
    }
  }
  mkdir(tmp, 0755);
}

static inline bool read_small_file(const char *path, char *buf, size_t sz) {
  int fd = open(path, O_RDONLY);
  if (fd < 0) return false;
  size_t off = 0;
  while (off + 1 < sz) {
    ssize_t n = read(fd, buf + off, sz - 1 - off);
    if (n <= 0) {
      if (n < 0 && errno == EINTR) continue;
      break;
    }
    off += (size_t)n;
  }
  close(fd);
  buf[off] = '\0';
  while (off > 0 && (buf[off - 1] == '\n' || buf[off - 1] == '\r')) {
    buf[--off] = '\0';
  }
  return true;
}

static inline bool copy_file(const char *src, const char *dst) {
  int in_fd = open(src, O_RDONLY);
  if (in_fd < 0) return false;
  int out_fd = open(dst, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (out_fd < 0) {
    close(in_fd);
    return false;
  }
  char buf[4096];
  ssize_t n;
  bool ok = true;
  while ((n = read(in_fd, buf, sizeof(buf))) > 0) {
    ssize_t off = 0;
    while (off < n) {
      ssize_t w = write(out_fd, buf + off, (size_t)(n - off));
      if (w <= 0) {
        if (w < 0 && errno == EINTR) continue;
        ok = false;
        break;
      }
      off += w;
    }
    if (!ok) break;
  }
  close(in_fd);
  close(out_fd);
  return ok;
}

static inline int run_cmd_capture(char *const argv[], char *out, size_t out_sz) {
  int pfd[2] = {-1, -1};
  if (out && out_sz > 0) {
    if (pipe(pfd) < 0) return 127;
  }
  pid_t pid = fork();
  if (pid < 0) {
    if (pfd[0] >= 0) {
      close(pfd[0]);
      close(pfd[1]);
    }
    return 127;
  }
  if (pid == 0) {
    int devnull = open("/dev/null", O_RDWR);
    if (devnull >= 0) {
      dup2(devnull, STDIN_FILENO);
      dup2(devnull, STDERR_FILENO);
      if (pfd[1] < 0) dup2(devnull, STDOUT_FILENO);
      if (devnull > STDERR_FILENO) close(devnull);
    }
    if (pfd[1] >= 0) {
      close(pfd[0]);
      dup2(pfd[1], STDOUT_FILENO);
      close(pfd[1]);
    }
    execvp(argv[0], argv);
    _exit(127);
  }
  if (pfd[0] >= 0) {
    close(pfd[1]);
    size_t total = 0;
    while (total + 1 < out_sz) {
      ssize_t n = read(pfd[0], out + total, out_sz - 1 - total);
      if (n <= 0) {
        if (n < 0 && errno == EINTR) continue;
        break;
      }
      total += (size_t)n;
    }
    out[total] = '\0';
    close(pfd[0]);
    while (total > 0 && (out[total - 1] == '\n' || out[total - 1] == '\r')) {
      out[--total] = '\0';
    }
  }
  int status = 0;
  while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
  }
  return WIFEXITED(status) ? WEXITSTATUS(status) : 127;
}

static inline long long monotonic_ms_now(void) {
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) {
    return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
  }
  return (long long)time(NULL) * 1000LL;
}

/* Run argv with optional C locale, optional timeout_ms (>0), and optional
 * dynamically allocated stdout capture (*out_buf). Caller frees *out_buf. */
static inline int run_cmd_alloc(char *const argv[], int timeout_ms, bool force_c_locale,
                                char **out_buf) {
  if (out_buf) *out_buf = NULL;
  int pfd[2] = {-1, -1};
  if (out_buf && pipe(pfd) < 0) return 127;

  pid_t pid = fork();
  if (pid < 0) {
    if (pfd[0] >= 0) {
      close(pfd[0]);
      close(pfd[1]);
    }
    return 127;
  }
  if (pid == 0) {
    if (force_c_locale) setenv("LC_ALL", "C", 1);
    int devnull = open("/dev/null", O_RDWR);
    if (devnull >= 0) {
      dup2(devnull, STDIN_FILENO);
      dup2(devnull, STDERR_FILENO);
      if (pfd[1] < 0) dup2(devnull, STDOUT_FILENO);
      if (devnull > STDERR_FILENO) close(devnull);
    }
    if (pfd[1] >= 0) {
      close(pfd[0]);
      dup2(pfd[1], STDOUT_FILENO);
      close(pfd[1]);
    }
    execvp(argv[0], argv);
    _exit(127);
  }

  size_t cap = 4096, len = 0;
  char *buf = NULL;
  if (pfd[0] >= 0) {
    close(pfd[1]);
    fcntl(pfd[0], F_SETFL, O_NONBLOCK);
    buf = malloc(cap);
    if (buf) {
      buf[0] = '\0';
    } else {
      close(pfd[0]);
      pfd[0] = -1;
    }
  }

  long long deadline = (timeout_ms > 0) ? (monotonic_ms_now() + timeout_ms) : 0;
  bool timed_out = false, exited = false, pipe_eof = (pfd[0] < 0);
  int status = 0;

  /* [OMARCHY-CUSTOM-KEEP: run-cmd-alloc-cap-close] Close pipe and mark pipe_eof
   * when hitting the 2 MiB capture cap or realloc failure, preventing a 100% CPU
   * poll(POLLIN) busy-spin until timeout_ms expires. */
  while (!exited || !pipe_eof) {
    if (!pipe_eof && buf) {
      while (true) {
        if (len + 2048 >= cap) {
          if (cap >= 2 * 1024 * 1024) {
            close(pfd[0]);
            pfd[0] = -1;
            pipe_eof = true;
            break;
          }
          size_t ncap = cap * 2;
          char *nb = realloc(buf, ncap);
          if (!nb) {
            close(pfd[0]);
            pfd[0] = -1;
            pipe_eof = true;
            break;
          }
          buf = nb;
          cap = ncap;
        }
        ssize_t n = read(pfd[0], buf + len, cap - 1 - len);
        if (n > 0) {
          len += (size_t)n;
          buf[len] = '\0';
        } else if (n == 0) {
          pipe_eof = true;
          break;
        } else {
          if (errno == EINTR) continue;
          if (errno != EAGAIN && errno != EWOULDBLOCK) {
            close(pfd[0]);
            pfd[0] = -1;
            pipe_eof = true;
          }
          break;
        }
      }
    }

    if (!exited) {
      pid_t r = waitpid(pid, &status, WNOHANG);
      if (r == pid) exited = true;
    }
    if (exited && pipe_eof) break;

    int wait_ms = 25;
    if (deadline > 0) {
      long long rem = deadline - monotonic_ms_now();
      if (rem <= 0) {
        timed_out = true;
        break;
      }
      if (rem < wait_ms) wait_ms = (int)rem;
    }

    if (!pipe_eof) {
      struct pollfd pf = {.fd = pfd[0], .events = POLLIN};
      poll(&pf, 1, wait_ms);
    } else {
      usleep((useconds_t)wait_ms * 1000U);
    }
  }

  if (timed_out) {
    kill(pid, SIGTERM);
    long long kill_at = monotonic_ms_now() + 100;
    while (waitpid(pid, &status, WNOHANG) == 0) {
      if (monotonic_ms_now() >= kill_at) {
        kill(pid, SIGKILL);
        waitpid(pid, &status, 0);
        break;
      }
      usleep(10000);
    }
  }

  if (pfd[0] >= 0) close(pfd[0]);
  if (out_buf) {
    if (buf) {
      while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r')) {
        buf[--len] = '\0';
      }
    }
    *out_buf = buf;
  } else {
    free(buf);
  }
  if (timed_out) return 124;
  return WIFEXITED(status) ? WEXITSTATUS(status) : 127;
}

static inline bool files_identical(const char *a, const char *b) {
  int fda = open(a, O_RDONLY);
  int fdb = open(b, O_RDONLY);
  if (fda < 0 || fdb < 0) {
    if (fda >= 0) close(fda);
    if (fdb >= 0) close(fdb);
    return false;
  }
  struct stat sa, sb;
  if (fstat(fda, &sa) < 0 || fstat(fdb, &sb) < 0 || sa.st_size != sb.st_size) {
    close(fda);
    close(fdb);
    return false;
  }
  char ba[4096], bb[4096];
  bool eq = true;
  while (true) {
    ssize_t na = read(fda, ba, sizeof(ba));
    ssize_t nb = read(fdb, bb, sizeof(bb));
    if (na != nb) {
      eq = false;
      break;
    }
    if (na <= 0) break;
    if (memcmp(ba, bb, (size_t)na) != 0) {
      eq = false;
      break;
    }
  }
  close(fda);
  close(fdb);
  return eq;
}

static inline bool cmd_in_path(const char *cmd) {
  if (!cmd || !cmd[0]) return false;
  if (strchr(cmd, '/')) return access(cmd, X_OK) == 0 && !dir_exists(cmd);
  const char *path = getenv("PATH");
  if (!path) path = "/usr/local/bin:/usr/bin";
  const char *p = path;
  while (*p) {
    const char *colon = strchr(p, ':');
    size_t len = colon ? (size_t)(colon - p) : strlen(p);
    char full[512];
    if (len == 0) {
      snprintf(full, sizeof(full), "./%s", cmd);
    } else {
      snprintf(full, sizeof(full), "%.*s/%s", (int)len, p, cmd);
    }
    if (access(full, X_OK) == 0 && !dir_exists(full)) return true;
    if (!colon) break;
    p = colon + 1;
  }
  return false;
}

static inline bool valid_connector(const char *s) {
  if (!s || !*s) return false;
  for (; *s; s++) {
    unsigned char c = (unsigned char)*s;
    if (!isalnum(c) && c != '.' && c != '_' && c != '-') return false;
  }
  return true;
}

static inline bool is_internal_prefix(const char *name) {
  return strncmp(name, "eDP-", 4) == 0 || strncmp(name, "LVDS-", 5) == 0 ||
         strncmp(name, "DSI-", 4) == 0;
}

static inline bool is_numeric(const char *s) {
  if (!s || !*s) return false;
  for (; *s; s++) {
    if (!isdigit((unsigned char)*s)) return false;
  }
  return true;
}

static inline bool valid_float_str(const char *s) {
  if (!s || !*s || !isdigit((unsigned char)*s)) return false;
  while (isdigit((unsigned char)*s)) s++;
  if (*s == '.') {
    s++;
    if (!isdigit((unsigned char)*s)) return false;
    while (isdigit((unsigned char)*s)) s++;
  }
  return *s == '\0';
}

static inline bool valid_mode_str(const char *s) {
  if (!s || !isdigit((unsigned char)*s)) return false;
  while (isdigit((unsigned char)*s)) s++;
  if (*s != 'x') return false;
  s++;
  if (!isdigit((unsigned char)*s)) return false;
  while (isdigit((unsigned char)*s)) s++;
  if (*s == '@') {
    s++;
    if (!isdigit((unsigned char)*s) && *s != '.') return false;
    while (isdigit((unsigned char)*s) || *s == '.') s++;
  }
  return *s == '\0';
}

static inline bool valid_xy_str(const char *s) {
  if (!s || !*s) return false;
  if (*s == '-') s++;
  if (!isdigit((unsigned char)*s)) return false;
  while (isdigit((unsigned char)*s)) s++;
  if (*s != 'x') return false;
  s++;
  if (*s == '-') s++;
  if (!isdigit((unsigned char)*s)) return false;
  while (isdigit((unsigned char)*s)) s++;
  return *s == '\0';
}

static inline bool ends_with(const char *s, const char *suffix) {
  size_t sl = strlen(s), su = strlen(suffix);
  return sl >= su && strcmp(s + sl - su, suffix) == 0;
}

static inline void toggle_flag_path(const char *flag, char *out, size_t out_sz) {
  snprintf(out, out_sz, "%s/.local/state/omarchy/toggles/hypr/%s.lua", get_home(), flag);
}

static inline bool is_pid_deleted_exe(const char *proc_root, const char *pid_str) {
  if (!pid_str || !is_numeric(pid_str)) return false;
  char linkp[256], target[512];
  snprintf(linkp, sizeof(linkp), "%s/%s/exe", proc_root, pid_str);
  ssize_t n = readlink(linkp, target, sizeof(target) - 1);
  if (n <= 0) return false;
  target[n] = '\0';
  return ends_with(target, " (deleted)");
}

static inline long long gcd_ll(long long a, long long b) {
  if (a < 0) a = -a;
  if (b < 0) b = -b;
  while (b) {
    long long t = a % b;
    a = b;
    b = t;
  }
  return a ? a : 1;
}

static inline double compute_clean_scale(double scale, int width, int height) {
  long long g = gcd_ll((long long)width * 120LL, (long long)height * 120LL);
  long long k = (long long)(scale * 120.0 + 0.5);
  if (k < 1) k = 1;
  if (k > g) k = g;
  while (k < g && (g % k) != 0) k++;
  return (double)k / 120.0;
}

static inline void format_clean_scale(double scale, int width, int height,
                                      char *out, size_t out_sz) {
  double s = compute_clean_scale(scale, width, height);
  snprintf(out, out_sz, "%g", s);
}

static inline bool has_sw_lid_switch(void) {
  const char *ic = getenv("OMARCHY_INPUT_CLASS_PATH");
  if (!ic || !ic[0]) ic = "/sys/class/input";
  DIR *d = opendir(ic);
  if (!d) return false;
  struct dirent *ent;
  bool found = false;
  while ((ent = readdir(d)) != NULL) {
    if (ent->d_name[0] == '.') continue;
    char path[512];
    snprintf(path, sizeof(path), "%s/%s/capabilities/sw", ic, ent->d_name);
    char buf[256];
    if (!read_small_file(path, buf, sizeof(buf))) continue;
    char *last = NULL, *sp = NULL;
    for (char *tok = strtok_r(buf, " \t", &sp); tok; tok = strtok_r(NULL, " \t", &sp)) {
      last = tok;
    }
    if (!last || !*last) continue;
    bool hex_ok = true;
    for (char *q = last; *q; q++) {
      if (!isxdigit((unsigned char)*q)) {
        hex_ok = false;
        break;
      }
    }
    if (!hex_ok) continue;
    if (strtoul(last, NULL, 16) & 1UL) {
      found = true;
      break;
    }
  }
  closedir(d);
  return found;
}

static inline bool find_hypr_socket(const char *override_rdir, const char *override_sig,
                                    char *out_path, size_t out_sz) {
  char rdir_buf[128];
  const char *rdir = override_rdir;
  if (!rdir || !rdir[0]) rdir = getenv("XDG_RUNTIME_DIR");
  if (!rdir || !rdir[0]) {
    snprintf(rdir_buf, sizeof(rdir_buf), "/run/user/%u", (unsigned)getuid());
    rdir = rdir_buf;
  }

  const char *sig = override_sig;
  if (!sig || !sig[0]) sig = getenv("HYPRLAND_INSTANCE_SIGNATURE");
  if (sig && sig[0]) {
    snprintf(out_path, out_sz, "%.120s/hypr/%.120s/.socket.sock", rdir, sig);
    return path_exists(out_path);
  }

  char hypr_dir[160];
  snprintf(hypr_dir, sizeof(hypr_dir), "%.140s/hypr", rdir);
  DIR *d = opendir(hypr_dir);
  if (!d) return false;
  struct dirent *ent;
  bool found = false;
  while ((ent = readdir(d)) != NULL) {
    if (ent->d_name[0] == '.') continue;
    snprintf(out_path, out_sz, "%.160s/%.120s/.socket.sock", hypr_dir, ent->d_name);
    if (path_exists(out_path)) {
      found = true;
      break;
    }
  }
  closedir(d);
  return found;
}

/* [OMARCHY-CUSTOM-KEEP: hypr-ipc-timeout] Bound Hyprland IPC connect/write/read
 * with 2s SO_SNDTIMEO/SO_RCVTIMEO + monotonic deadline and full write_all loop
 * so a wedged compositor never freezes daemons indefinitely. */
static inline char *hypr_ipc_query(const char *override_rdir, const char *override_sig,
                                   const char *cmd) {
  char sock_path[320];
  if (!find_hypr_socket(override_rdir, override_sig, sock_path, sizeof(sock_path))) {
    return NULL;
  }

  int sock = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (sock < 0) return NULL;

  struct timeval tv = {.tv_sec = 2, .tv_usec = 0};
  setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
  setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

  struct sockaddr_un addr;
  memset(&addr, 0, sizeof(addr));
  addr.sun_family = AF_UNIX;
  snprintf(addr.sun_path, sizeof(addr.sun_path), "%.107s", sock_path);

  if (connect(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
    close(sock);
    return NULL;
  }

  long long deadline = monotonic_ms_now() + 2000LL;
  size_t clen = strlen(cmd), sent = 0;
  while (sent < clen) {
    ssize_t w = write(sock, cmd + sent, clen - sent);
    if (w <= 0) {
      if (w < 0 && errno == EINTR && monotonic_ms_now() < deadline) continue;
      close(sock);
      return NULL;
    }
    sent += (size_t)w;
  }

  size_t cap = 16384, len = 0;
  char *buf = malloc(cap);
  if (!buf) {
    close(sock);
    return NULL;
  }
  while (true) {
    if (len + 4096 >= cap) {
      if (cap >= 1024 * 1024) break;
      size_t ncap = cap * 2;
      char *nb = realloc(buf, ncap);
      if (!nb) break;
      buf = nb;
      cap = ncap;
    }
    ssize_t n = read(sock, buf + len, cap - 1 - len);
    if (n <= 0) {
      if (n < 0 && errno == EINTR && monotonic_ms_now() < deadline) continue;
      if (n < 0) {
        free(buf);
        close(sock);
        return NULL;
      }
      break;
    }
    len += (size_t)n;
  }
  close(sock);
  buf[len] = '\0';
  return buf;
}

static inline const char *parse_json_str(const char *p, char *out, size_t out_sz) {
  if (*p != '"') return p;
  p++;
  size_t i = 0;
  while (*p && *p != '"') {
    if (*p == '\\' && p[1]) {
      p++;
      char c = *p;
      if (c == 'n') c = '\n';
      else if (c == 't') c = '\t';
      else if (c == 'r') c = '\r';
      if (i + 1 < out_sz) out[i++] = c;
      p++;
    } else {
      if (i + 1 < out_sz) out[i++] = *p;
      p++;
    }
  }
  out[i] = '\0';
  return *p == '"' ? p : p - 1;
}

static inline int hypr_get_monitors(bool include_all, HyprMonitor *out, int max_out) {
  char *json = hypr_ipc_query(NULL, NULL, include_all ? "j/monitors all" : "j/monitors");
  if (!json) return -1;

  const char *p = json;
  while (*p && isspace((unsigned char)*p)) p++;
  if (*p != '[') {
    free(json);
    return -1;
  }

  int count = 0, depth = 0;
  bool in_str = false, esc = false;
  HyprMonitor cur;
  memset(&cur, 0, sizeof(cur));
  snprintf(cur.mirrorOf, sizeof(cur.mirrorOf), "none");

  for (; *p; p++) {
    char c = *p;
    if (in_str) {
      if (esc) esc = false;
      else if (c == '\\') esc = true;
      else if (c == '"') in_str = false;
      continue;
    }
    if (c == '"') {
      if (depth == 1) {
        const char *ks = p + 1;
        const char *ke = ks;
        while (*ke && *ke != '"') {
          if (*ke == '\\' && ke[1]) ke++;
          ke++;
        }
        size_t kl = (size_t)(ke - ks);
        const char *a = *ke ? ke + 1 : ke;
        while (*a && isspace((unsigned char)*a)) a++;
        if (*a == ':') {
          a++;
          while (*a && isspace((unsigned char)*a)) a++;
          if (kl == 2 && strncmp(ks, "id", 2) == 0) {
            cur.id = atoi(a);
          } else if (kl == 4 && strncmp(ks, "name", 4) == 0 && *a == '"') {
            p = parse_json_str(a, cur.name, sizeof(cur.name));
            continue;
          } else if (kl == 11 && strncmp(ks, "description", 11) == 0 && *a == '"') {
            p = parse_json_str(a, cur.description, sizeof(cur.description));
            continue;
          } else if (kl == 4 && strncmp(ks, "make", 4) == 0 && *a == '"') {
            p = parse_json_str(a, cur.make, sizeof(cur.make));
            continue;
          } else if (kl == 5 && strncmp(ks, "model", 5) == 0 && *a == '"') {
            p = parse_json_str(a, cur.model, sizeof(cur.model));
            continue;
          } else if (kl == 8 && strncmp(ks, "mirrorOf", 8) == 0) {
            if (*a == '"') {
              p = parse_json_str(a, cur.mirrorOf, sizeof(cur.mirrorOf));
              continue;
            } else if (isdigit((unsigned char)*a) || *a == '-') {
              size_t i = 0;
              while (*a && (isdigit((unsigned char)*a) || *a == '-') &&
                     i + 1 < sizeof(cur.mirrorOf)) {
                cur.mirrorOf[i++] = *a++;
              }
              cur.mirrorOf[i] = '\0';
              p = a - 1;
              continue;
            }
          } else if (kl == 5 && strncmp(ks, "scale", 5) == 0) {
            size_t i = 0;
            while (*a && (isdigit((unsigned char)*a) || *a == '.') &&
                   i + 1 < sizeof(cur.scale)) {
              cur.scale[i++] = *a++;
            }
            cur.scale[i] = '\0';
            cur.scaleVal = strtod(cur.scale, NULL);
            p = a - 1;
            continue;
          } else if (kl == 11 && strncmp(ks, "refreshRate", 11) == 0) {
            size_t i = 0;
            while (*a && (isdigit((unsigned char)*a) || *a == '.') &&
                   i + 1 < sizeof(cur.refreshRateStr)) {
              cur.refreshRateStr[i++] = *a++;
            }
            cur.refreshRateStr[i] = '\0';
            cur.refreshRate = strtod(cur.refreshRateStr, NULL);
            p = a - 1;
            continue;
          } else if (kl == 5 && strncmp(ks, "width", 5) == 0) {
            cur.width = atoi(a);
          } else if (kl == 6 && strncmp(ks, "height", 6) == 0) {
            cur.height = atoi(a);
          } else if (kl == 13 && strncmp(ks, "physicalWidth", 13) == 0) {
            cur.physicalWidth = atoi(a);
          } else if (kl == 14 && strncmp(ks, "physicalHeight", 14) == 0) {
            cur.physicalHeight = atoi(a);
          } else if (kl == 1 && *ks == 'x') {
            cur.x = atoi(a);
          } else if (kl == 1 && *ks == 'y') {
            cur.y = atoi(a);
          } else if (kl == 9 && strncmp(ks, "transform", 9) == 0) {
            cur.transform = atoi(a);
          } else if (kl == 8 && strncmp(ks, "disabled", 8) == 0) {
            cur.disabled = (strncmp(a, "true", 4) == 0);
          } else if (kl == 7 && strncmp(ks, "focused", 7) == 0) {
            cur.focused = (strncmp(a, "true", 4) == 0);
          } else if (kl == 10 && strncmp(ks, "dpmsStatus", 10) == 0) {
            cur.dpmsStatus = (strncmp(a, "true", 4) == 0);
          } else if (kl == 14 && strncmp(ks, "availableModes", 14) == 0 && *a == '[') {
            a++;
            while (*a && *a != ']') {
              if (*a == '"') {
                if (cur.availableModeCount < MAX_MODES) {
                  a = parse_json_str(a, cur.availableModes[cur.availableModeCount],
                                     sizeof(cur.availableModes[0]));
                  cur.availableModeCount++;
                } else {
                  char dummy[8];
                  a = parse_json_str(a, dummy, sizeof(dummy));
                }
              }
              if (*a) a++;
            }
            p = *a ? a : a - 1;
            continue;
          }
        }
      }
      in_str = true;
    } else if (c == '{') {
      depth++;
      if (depth == 1) {
        memset(&cur, 0, sizeof(cur));
        snprintf(cur.mirrorOf, sizeof(cur.mirrorOf), "none");
      }
    } else if (c == '}') {
      if (depth == 1 && cur.name[0] && count < max_out) {
        out[count++] = cur;
      }
      if (depth > 0) depth--;
    }
  }
  free(json);
  return count;
}

static inline void print_json_escaped(FILE *fp, const char *s) {
  fputc('"', fp);
  for (; *s; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '"') fputs("\\\"", fp);
    else if (c == '\\') fputs("\\\\", fp);
    else if (c == '\b') fputs("\\b", fp);
    else if (c == '\f') fputs("\\f", fp);
    else if (c == '\n') fputs("\\n", fp);
    else if (c == '\r') fputs("\\r", fp);
    else if (c == '\t') fputs("\\t", fp);
    else if (c < 0x20) fprintf(fp, "\\u%04x", c);
    else fputc(c, fp);
  }
  fputc('"', fp);
}

static inline void notify_i18n(const char *key) {
  char msg[256] = "";
  char *i18n_argv[] = {"omarchy-i18n", (char *)key, NULL};
  run_cmd_capture(i18n_argv, msg, sizeof(msg));
  char *n_argv[] = {"omarchy-notification-send", "-g", "\xf3\xb0\x8d\xb9", msg, NULL};
  run_cmd_capture(n_argv, NULL, 0);
}

static inline void omarchy_state_home(char *out, size_t sz) {
  const char *sh = getenv("XDG_STATE_HOME");
  if (sh && sh[0]) {
    snprintf(out, sz, "%s", sh);
  } else {
    snprintf(out, sz, "%s/.local/state", get_home());
  }
}

static inline bool hypr_json_find_key_top(const char *json, const char *key,
                                          const char **val_out) {
  size_t klen = strlen(key);
  int depth = 0;
  for (const char *p = json; *p; p++) {
    char c = *p;
    if (c == '{') {
      depth++;
      continue;
    }
    if (c == '}') {
      if (depth > 0) depth--;
      continue;
    }
    if (c == '"') {
      const char *ks = p + 1;
      const char *ke = ks;
      while (*ke && *ke != '"') {
        if (*ke == '\\' && ke[1]) ke++;
        ke++;
      }
      size_t kl = (size_t)(ke - ks);
      const char *a = *ke ? ke + 1 : ke;
      while (*a && isspace((unsigned char)*a)) a++;
      if (depth == 1 && *a == ':' && kl == klen && strncmp(ks, key, klen) == 0) {
        a++;
        while (*a && isspace((unsigned char)*a)) a++;
        *val_out = a;
        return true;
      }
      p = *ke ? ke : ke - 1;
    }
  }
  return false;
}

static inline bool hypr_json_get_int(const char *json, const char *key, int *out) {
  const char *v = NULL;
  if (!hypr_json_find_key_top(json, key, &v)) return false;
  if (*v != '-' && !isdigit((unsigned char)*v)) return false;
  *out = atoi(v);
  return true;
}

static inline bool hypr_json_get_double(const char *json, const char *key, double *out) {
  const char *v = NULL;
  if (!hypr_json_find_key_top(json, key, &v)) return false;
  if (*v != '-' && !isdigit((unsigned char)*v)) return false;
  *out = strtod(v, NULL);
  return true;
}

static inline bool hypr_json_get_bool(const char *json, const char *key, bool *out) {
  const char *v = NULL;
  if (!hypr_json_find_key_top(json, key, &v)) return false;
  if (strncmp(v, "true", 4) == 0) {
    *out = true;
    return true;
  }
  if (strncmp(v, "false", 5) == 0) {
    *out = false;
    return true;
  }
  return false;
}

static inline bool hypr_json_get_str(const char *json, const char *key,
                                     char *out, size_t sz) {
  const char *v = NULL;
  if (!hypr_json_find_key_top(json, key, &v) || *v != '"') return false;
  parse_json_str(v, out, sz);
  return true;
}

static inline bool hypr_json_get_size_width(const char *json, int *out_w) {
  const char *v = NULL;
  if (!hypr_json_find_key_top(json, "size", &v) || *v != '[') return false;
  v++;
  while (*v && isspace((unsigned char)*v)) v++;
  if (!isdigit((unsigned char)*v) && *v != '-') return false;
  *out_w = atoi(v);
  return true;
}

static inline bool read_lua_attr_word(const char *path, const char *attr,
                                      char *out, size_t sz) {
  char buf[512];
  if (!read_small_file(path, buf, sizeof(buf))) return false;
  size_t alen = strlen(attr);
  const char *p = buf;
  while ((p = strstr(p, attr)) != NULL) {
    bool left_ok = (p == buf) || (!isalnum((unsigned char)p[-1]) && p[-1] != '_');
    const char *q = p + alen;
    while (*q && isspace((unsigned char)*q)) q++;
    if (left_ok && *q == '=') {
      q++;
      while (*q && isspace((unsigned char)*q)) q++;
      if (*q == '"') {
        q++;
        size_t i = 0;
        while (q[i] && q[i] != '"' && isalpha((unsigned char)q[i]) && i + 1 < sz) {
          out[i] = q[i];
          i++;
        }
        out[i] = '\0';
        return i > 0;
      }
    }
    p += alen;
  }
  return false;
}

static inline void hypr_layout_default_mode(char *out, size_t sz) {
  char sh[512], file[640];
  omarchy_state_home(sh, sizeof(sh));
  snprintf(file, sizeof(file), "%s/omarchy/workspace-layouts/default.lua", sh);
  if (read_lua_attr_word(file, "default", out, sz)) return;

  out[0] = '\0';
  char *opt = hypr_ipc_query(NULL, NULL, "j/getoption general.layout");
  if (opt) {
    hypr_json_get_str(opt, "str", out, sz);
    free(opt);
  }
  if (!out[0]) snprintf(out, sz, "dwindle");
}

static inline void hypr_workspace_tiled_layout(int ws_id, char *out, size_t sz) {
  out[0] = '\0';
  char *ws_all = hypr_ipc_query(NULL, NULL, "j/workspaces");
  if (!ws_all) return;

  const char *p = ws_all;
  int depth = 0;
  const char *obj_start = NULL;
  for (; *p; p++) {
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
      if (depth == 0 && obj_start) {
        size_t len = (size_t)(p - obj_start + 1);
        char *slice = malloc(len + 1);
        if (slice) {
          memcpy(slice, obj_start, len);
          slice[len] = '\0';
          int cur_id = -1;
          if (hypr_json_get_int(slice, "id", &cur_id) && cur_id == ws_id) {
            hypr_json_get_str(slice, "tiledLayout", out, sz);
            free(slice);
            break;
          }
          free(slice);
        }
        obj_start = NULL;
      }
    }
  }
  free(ws_all);
}

static inline void hypr_layout_current_mode(int opt_ws_id, int *out_ws_id,
                                            char *out, size_t sz) {
  int ws_id = opt_ws_id;
  char tiled[64] = "";

  if (ws_id > 0) {
    hypr_workspace_tiled_layout(ws_id, tiled, sizeof(tiled));
  } else {
    char *ws_json = hypr_ipc_query(NULL, NULL, "j/activeworkspace");
    if (ws_json) {
      hypr_json_get_int(ws_json, "id", &ws_id);
      hypr_json_get_str(ws_json, "tiledLayout", tiled, sizeof(tiled));
      free(ws_json);
    }
  }
  if (out_ws_id) *out_ws_id = ws_id;

  out[0] = '\0';
  if (ws_id >= 1) {
    char sh[512], file[640], def_file[640];
    omarchy_state_home(sh, sizeof(sh));
    snprintf(file, sizeof(file), "%s/omarchy/workspace-layouts/%d.lua", sh, ws_id);
    if (!read_lua_attr_word(file, "mode", out, sz)) {
      snprintf(def_file, sizeof(def_file), "%s/omarchy/workspace-layouts/default.lua", sh);
      if (file_exists(def_file)) {
        hypr_layout_default_mode(out, sz);
      }
    }
  }
  if (!out[0] && tiled[0]) snprintf(out, sz, "%s", tiled);
  if (!out[0]) snprintf(out, sz, "dwindle");
}

static inline void omarchy_dir(char *out, size_t sz) {
  const char *p = getenv("OMARCHY_PATH");
  snprintf(out, sz, "%s", (p && p[0]) ? p : "/usr/share/omarchy");
}

static inline void xdg_config_home(char *out, size_t sz) {
  const char *p = getenv("XDG_CONFIG_HOME");
  if (p && p[0]) snprintf(out, sz, "%s", p);
  else snprintf(out, sz, "%s/.config", get_home());
}

static inline void xdg_data_home(char *out, size_t sz) {
  const char *p = getenv("XDG_DATA_HOME");
  if (p && p[0]) snprintf(out, sz, "%s", p);
  else snprintf(out, sz, "%s/.local/share", get_home());
}

static inline void runtime_dir(char *out, size_t sz) {
  const char *p = getenv("XDG_RUNTIME_DIR");
  if (p && p[0]) snprintf(out, sz, "%s", p);
  else snprintf(out, sz, "/run/user/%u", (unsigned)getuid());
}

static inline char *read_file_alloc(const char *path, size_t *out_len) {
  int fd = open(path, O_RDONLY);
  if (fd < 0) return NULL;
  size_t cap = 4096, len = 0;
  struct stat st;
  if (fstat(fd, &st) == 0 && st.st_size > 0 && st.st_size < 64 * 1024 * 1024) {
    cap = (size_t)st.st_size + 1;
  }
  char *buf = malloc(cap);
  if (!buf) {
    close(fd);
    return NULL;
  }
  while (true) {
    if (len + 4096 >= cap) {
      if (cap >= 64 * 1024 * 1024) break;
      size_t ncap = cap * 2;
      char *nb = realloc(buf, ncap);
      if (!nb) {
        free(buf);
        close(fd);
        return NULL;
      }
      buf = nb;
      cap = ncap;
    }
    ssize_t n = read(fd, buf + len, cap - 1 - len);
    if (n > 0) len += (size_t)n;
    else if (n == 0) break;
    else if (errno != EINTR) {
      free(buf);
      close(fd);
      return NULL;
    }
  }
  close(fd);
  buf[len] = '\0';
  if (out_len) *out_len = len;
  return buf;
}

static inline bool write_file_atomic(const char *path, const char *data,
                                     size_t len, mode_t mode) {
  const char *slash = strrchr(path, '/');
  char dir[PATH_MAX];
  if (slash && slash > path) {
    size_t dlen = (size_t)(slash - path);
    if (dlen >= sizeof(dir)) return false;
    memcpy(dir, path, dlen);
    dir[dlen] = '\0';
    mkdir_p(dir);
  }
  char tmp[PATH_MAX];
  int n = snprintf(tmp, sizeof(tmp), "%s.tmp.XXXXXX", path);
  if (n < 0 || (size_t)n >= sizeof(tmp)) return false;
  int fd = mkstemp(tmp);
  if (fd < 0) return false;

  size_t off = 0;
  bool ok = true;
  while (off < len) {
    ssize_t w = write(fd, data + off, len - off);
    if (w <= 0) {
      if (w < 0 && errno == EINTR) continue;
      ok = false;
      break;
    }
    off += (size_t)w;
  }
  if (ok) {
    fchmod(fd, mode);
    fsync(fd);
  }
  close(fd);
  if (!ok || rename(tmp, path) < 0) {
    unlink(tmp);
    return false;
  }
  return true;
}

/* Run argv inheriting stdio and return child exit status. */
static inline int run_cmd_status(char *const argv[]) {
  pid_t pid = fork();
  if (pid < 0) return 127;
  if (pid == 0) {
    execvp(argv[0], argv);
    _exit(127);
  }
  int status = 0;
  while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
  }
  if (WIFEXITED(status)) return WEXITSTATUS(status);
  if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
  return 127;
}

/* Detach and exec argv in background via setsid(). */
static inline pid_t spawn_detached(char *const argv[], bool silence_stdio) {
  pid_t pid = fork();
  if (pid != 0) return pid;
  setsid();
  if (silence_stdio) {
    int devnull = open("/dev/null", O_RDWR);
    if (devnull >= 0) {
      dup2(devnull, STDIN_FILENO);
      dup2(devnull, STDOUT_FILENO);
      dup2(devnull, STDERR_FILENO);
      if (devnull > STDERR_FILENO) close(devnull);
    }
  }
  execvp(argv[0], argv);
  _exit(127);
}

static inline bool proc_pid_uid(const char *pid_str, uid_t *out_uid) {
  char path[288], buf[2048];
  snprintf(path, sizeof(path), "/proc/%s/status", pid_str);
  if (!read_small_file(path, buf, sizeof(buf))) return false;
  const char *p = strstr(buf, "\nUid:");
  if (!p) p = (strncmp(buf, "Uid:", 4) == 0) ? buf : NULL;
  if (!p) return false;
  unsigned long ruid = 0;
  if (sscanf(p + (p == buf ? 4 : 5), "%lu", &ruid) == 1) {
    *out_uid = (uid_t)ruid;
    return true;
  }
  return false;
}

static inline int find_pids_by_comm(const char *const names[], int nnames,
                                    bool filter_uid, uid_t uid_val,
                                    pid_t *out, int max_out) {
  DIR *d = opendir("/proc");
  if (!d) return 0;
  pid_t self = getpid();
  int count = 0;
  struct dirent *ent;
  while ((ent = readdir(d)) != NULL) {
    if (!is_numeric(ent->d_name)) continue;
    pid_t pid = (pid_t)atoi(ent->d_name);
    if (pid <= 1 || pid == self) continue;
    char cpath[288], comm[128];
    snprintf(cpath, sizeof(cpath), "/proc/%s/comm", ent->d_name);
    if (!read_small_file(cpath, comm, sizeof(comm))) continue;
    bool matched = false;
    for (int i = 0; i < nnames; i++) {
      if (strcmp(comm, names[i]) == 0) {
        matched = true;
        break;
      }
    }
    if (!matched) continue;
    if (filter_uid) {
      uid_t u = 0;
      if (!proc_pid_uid(ent->d_name, &u) || u != uid_val) continue;
    }
    if (out && count < max_out) out[count] = pid;
    count++;
  }
  closedir(d);
  return count;
}

/* Signal matching processes; returns total processes matched. */
static inline int signal_pids_by_comm(const char *const names[], int nnames,
                                      bool filter_uid, uid_t uid_val, int sig) {
  pid_t pids[256];
  int n = find_pids_by_comm(names, nnames, filter_uid, uid_val, pids, 256);
  for (int i = 0; i < n; i++) kill(pids[i], sig);
  return n;
}

#endif
