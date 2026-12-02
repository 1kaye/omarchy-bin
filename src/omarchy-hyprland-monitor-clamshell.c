#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#define MAX_MONITORS 32

typedef struct {
  char name[128];
  char scale[64];
  bool disabled;
} MonitorInfo;

static char home_dir[512];
static char toggles_dir[640];
static char clamshell_flag[768];
static char manual_disable_flag[768];
static char scale_state_path[768];
static char monitor_lua_path[640];
static char monitor_settings_path[640];
static char internal_mon[128];

static char *monitor_lua_raw = NULL;
static char *monitor_lua_stripped = NULL;
static bool monitor_lua_loaded = false;

static MonitorInfo monitors[MAX_MONITORS];
static int monitor_count = 0;
static bool monitors_loaded = false;

static bool file_exists(const char *path) {
  struct stat st;
  return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static void mkdir_p(const char *dir) {
  char tmp[768];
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

static char *read_entire_file(const char *path) {
  int fd = open(path, O_RDONLY);
  if (fd < 0) return NULL;
  struct stat st;
  if (fstat(fd, &st) < 0 || st.st_size < 0 || st.st_size > 1024 * 1024) {
    close(fd);
    return NULL;
  }
  size_t sz = (size_t)st.st_size;
  char *buf = malloc(sz + 1);
  if (!buf) {
    close(fd);
    return NULL;
  }
  size_t off = 0;
  while (off < sz) {
    ssize_t n = read(fd, buf + off, sz - off);
    if (n <= 0) {
      if (n < 0 && errno == EINTR) continue;
      break;
    }
    off += (size_t)n;
  }
  buf[off] = '\0';
  close(fd);
  return buf;
}

static void write_file_line(const char *path, const char *text) {
  int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd < 0) return;
  size_t len = strlen(text);
  ssize_t r1 = write(fd, text, len);
  ssize_t r2 = write(fd, "\n", 1);
  (void)r1;
  (void)r2;
  close(fd);
}

static int run_cmd_capture(char *const argv[], char *out, size_t out_sz) {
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

static int run_cmd1(const char *c) {
  char *argv[] = {(char *)c, NULL};
  return run_cmd_capture(argv, NULL, 0);
}

static int run_cmd2(const char *c, const char *a1) {
  char *argv[] = {(char *)c, (char *)a1, NULL};
  return run_cmd_capture(argv, NULL, 0);
}

static int run_cmd3(const char *c, const char *a1, const char *a2) {
  char *argv[] = {(char *)c, (char *)a1, (char *)a2, NULL};
  return run_cmd_capture(argv, NULL, 0);
}

static bool valid_connector_name(const char *s) {
  if (!s || !*s) return true;
  for (; *s; s++) {
    unsigned char c = (unsigned char)*s;
    if (!isalnum(c) && c != '.' && c != '_' && c != '-') return false;
  }
  return true;
}

static bool valid_scale(const char *s) {
  if (!s || !*s) return false;
  const char *p = s;
  if (!isdigit((unsigned char)*p)) return false;
  while (isdigit((unsigned char)*p)) p++;
  if (*p == '.') {
    p++;
    if (!isdigit((unsigned char)*p)) return false;
    while (isdigit((unsigned char)*p)) p++;
  }
  return *p == '\0';
}

static bool scales_match(const char *left, const char *right) {
  if (!valid_scale(left) || !valid_scale(right)) return false;
  double a = strtod(left, NULL);
  double b = strtod(right, NULL);
  return fabs(a - b) < 0.001;
}

static bool valid_lua_ident(const char *s) {
  if (!s || !*s) return false;
  if (!isalpha((unsigned char)*s) && *s != '_') return false;
  for (s++; *s; s++) {
    if (!isalnum((unsigned char)*s) && *s != '_') return false;
  }
  return true;
}

static bool valid_position(const char *s) {
  if (!s || !*s) return false;
  for (; *s; s++) {
    unsigned char c = (unsigned char)*s;
    if (!isalnum(c) && c != '-' && c != '_' && c != '.' && c != '+') return false;
  }
  return true;
}

static bool valid_mode(const char *s) {
  if (!s || !*s) return false;
  const char *p = s;
  if (!isdigit((unsigned char)*p)) return false;
  while (isdigit((unsigned char)*p)) p++;
  if (*p != 'x') return false;
  p++;
  if (!isdigit((unsigned char)*p)) return false;
  while (isdigit((unsigned char)*p)) p++;
  if (*p == '@') {
    p++;
    if (!isdigit((unsigned char)*p) && *p != '.') return false;
    while (isdigit((unsigned char)*p) || *p == '.') p++;
  }
  return *p == '\0';
}

static void load_monitor_lua(void) {
  if (monitor_lua_loaded) return;
  monitor_lua_loaded = true;

  monitor_lua_raw = read_entire_file(monitor_lua_path);
  if (!monitor_lua_raw) return;

  size_t len = strlen(monitor_lua_raw);
  monitor_lua_stripped = malloc(len + 1);
  if (!monitor_lua_stripped) return;

  /* Strip Lua -- line comments and --[[ ... ]] block comments cleanly. */
  const char *src = monitor_lua_raw;
  char *dst = monitor_lua_stripped;
  bool in_block = false;
  while (*src) {
    const char *nl = strchr(src, '\n');
    size_t llen = nl ? (size_t)(nl - src) : strlen(src);
    const char *p = src;
    const char *end = src + llen;

    while (p < end) {
      if (in_block) {
        const char *close = strstr(p, "]]");
        if (!close || close >= end) {
          p = end;
          break;
        }
        p = close + 2;
        in_block = false;
        continue;
      }
      if (p + 1 < end && p[0] == '-' && p[1] == '-') {
        p += 2;
        if (p + 1 < end && p[0] == '[' && p[1] == '[') {
          in_block = true;
          p += 2;
        } else {
          p = end;
          break;
        }
      } else {
        *dst++ = *p++;
      }
    }
    if (nl) *dst++ = '\n';
    src = nl ? nl + 1 : end;
  }
  *dst = '\0';
}

static bool panel_settings_off(void) {
  load_monitor_lua();
  if (!monitor_lua_stripped) return false;

  const char *p = monitor_lua_stripped;
  while (*p) {
    const char *nl = strchr(p, '\n');
    const char *end = nl ? nl : p + strlen(p);
    const char *s = p;
    while (s < end && isspace((unsigned char)*s)) s++;
    const char *key = "omarchy_monitor_panel_settings";
    size_t klen = strlen(key);
    if ((size_t)(end - s) >= klen && strncmp(s, key, klen) == 0) {
      s += klen;
      while (s < end && isspace((unsigned char)*s)) s++;
      if (s < end && *s == '=') {
        s++;
        while (s < end && isspace((unsigned char)*s)) s++;
        if ((size_t)(end - s) >= 5 && strncmp(s, "false", 5) == 0 &&
            (s + 5 == end || (!isalnum((unsigned char)s[5]) && s[5] != '_'))) {
          return true;
        }
      }
    }
    p = nl ? nl + 1 : end;
  }
  return false;
}

static void lua_local_value(const char *name, char *out, size_t out_sz) {
  out[0] = '\0';
  if (!valid_lua_ident(name)) return;
  load_monitor_lua();
  if (!monitor_lua_raw) return;

  size_t nlen = strlen(name);
  const char *p = monitor_lua_raw;
  while (*p) {
    const char *nl = strchr(p, '\n');
    const char *end = nl ? nl : p + strlen(p);
    const char *s = p;
    while (s < end && isspace((unsigned char)*s)) s++;

    if ((size_t)(end - s) > 6 && strncmp(s, "local", 5) == 0 &&
        isspace((unsigned char)s[5])) {
      s += 5;
      while (s < end && isspace((unsigned char)*s)) s++;
      if ((size_t)(end - s) >= nlen && strncmp(s, name, nlen) == 0) {
        s += nlen;
        if (s < end && (isspace((unsigned char)*s) || *s == '=')) {
          while (s < end && isspace((unsigned char)*s)) s++;
          if (s < end && *s == '=') {
            s++;
            while (s < end && isspace((unsigned char)*s)) s++;
            const char *vstart = NULL;
            size_t vlen = 0;
            if (s < end && *s == '"') {
              s++;
              vstart = s;
              while (s < end && *s != '"') s++;
              if (s < end && *s == '"') {
                vlen = (size_t)(s - vstart);
                s++;
              } else {
                vstart = NULL;
              }
            } else if (s < end && *s != '"') {
              vstart = s;
              while (s < end && !isspace((unsigned char)*s) && *s != '"') s++;
              vlen = (size_t)(s - vstart);
            }
            if (vstart) {
              while (s < end && isspace((unsigned char)*s)) s++;
              if (s == end || (s + 1 < end && s[0] == '-' && s[1] == '-')) {
                if (vlen >= out_sz) vlen = out_sz - 1;
                memcpy(out, vstart, vlen);
                out[vlen] = '\0';
                return;
              }
            }
          }
        }
      }
    }
    p = nl ? nl + 1 : end;
  }
}

static void configured_monitor_value(const char *output, const char *key,
                                     char *out, size_t out_sz) {
  out[0] = '\0';
  load_monitor_lua();
  if (!monitor_lua_stripped) return;

  size_t olen = strlen(output);
  size_t klen = strlen(key);
  const char *p = monitor_lua_stripped;

  while (*p) {
    const char *nl = strchr(p, '\n');
    const char *end = nl ? nl : p + strlen(p);
    const char *s = p;
    while (s < end && isspace((unsigned char)*s)) s++;

    if ((size_t)(end - s) >= 12 && strncmp(s, "hl.monitor({", 12) == 0) {
      /* Verify line contains output = "<output>" */
      bool output_match = false;
      for (const char *q = s + 12; q < end; q++) {
        if ((size_t)(end - q) >= 6 && strncmp(q, "output", 6) == 0) {
          const char *r = q + 6;
          while (r < end && isspace((unsigned char)*r)) r++;
          if (r < end && *r == '=') {
            r++;
            while (r < end && isspace((unsigned char)*r)) r++;
            if (r < end && *r == '"') {
              r++;
              if ((size_t)(end - r) > olen && strncmp(r, output, olen) == 0 &&
                  r[olen] == '"') {
                output_match = true;
                break;
              }
            }
          }
        }
      }

      if (output_match) {
        /* Find key = value preceded by '{', ',', ';', or whitespace. */
        const char *best_vstart = NULL;
        size_t best_vlen = 0;
        bool best_quoted = false;

        for (const char *q = s + 11; q + klen < end; q++) {
          char prev = *q;
          if (prev != '{' && prev != ',' && prev != ';' &&
              !isspace((unsigned char)prev)) {
            continue;
          }
          const char *r = q + 1;
          if ((size_t)(end - r) < klen || strncmp(r, key, klen) != 0) continue;
          r += klen;
          if (r >= end || (!isspace((unsigned char)*r) && *r != '=')) continue;
          while (r < end && isspace((unsigned char)*r)) r++;
          if (r >= end || *r != '=') continue;
          r++;
          while (r < end && isspace((unsigned char)*r)) r++;

          const char *vs = NULL;
          size_t vl = 0;
          bool quoted = false;
          if (r < end && *r == '"') {
            quoted = true;
            r++;
            vs = r;
            while (r < end && *r != '"') r++;
            if (r < end && *r == '"') {
              vl = (size_t)(r - vs);
              r++;
            } else {
              vs = NULL;
            }
          } else if (r < end) {
            vs = r;
            while (r < end && *r != ',' && *r != ';' && *r != '}' &&
                   !isspace((unsigned char)*r)) {
              r++;
            }
            vl = (size_t)(r - vs);
          }

          if (vs && vl > 0) {
            while (r < end && isspace((unsigned char)*r)) r++;
            if (r == end || *r == ',' || *r == ';' || *r == '}') {
              best_vstart = vs;
              best_vlen = vl;
              best_quoted = quoted;
            }
          }
        }

        if (best_vstart) {
          char raw[128];
          if (best_vlen >= sizeof(raw)) best_vlen = sizeof(raw) - 1;
          memcpy(raw, best_vstart, best_vlen);
          raw[best_vlen] = '\0';

          if (best_quoted) {
            snprintf(out, out_sz, "%s", raw);
          } else {
            char resolved[128];
            lua_local_value(raw, resolved, sizeof(resolved));
            snprintf(out, out_sz, "%s", resolved[0] ? resolved : raw);
          }
          return;
        }
      }
    }
    p = nl ? nl + 1 : end;
  }
}

static void saved_internal_monitor_value(const char *kind, char *out,
                                         size_t out_sz) {
  out[0] = '\0';
  if (!internal_mon[0] || !file_exists(monitor_settings_path)) return;
  if (panel_settings_off()) return;

  int field = 0;
  if (strcmp(kind, "mode") == 0) field = 1;
  else if (strcmp(kind, "position") == 0) field = 2;
  else if (strcmp(kind, "scale") == 0) field = 3;
  else return;

  static bool id_loaded = false;
  static char identity[256] = "";
  if (!id_loaded) {
    id_loaded = true;
    char *argv[] = {"omarchy-hyprland-monitor-identity", internal_mon, NULL};
    run_cmd_capture(argv, identity, sizeof(identity));
  }
  if (!identity[0]) return;

  char *content = read_entire_file(monitor_settings_path);
  if (!content) return;

  char *saveptr = NULL;
  for (char *line = strtok_r(content, "\n", &saveptr); line;
       line = strtok_r(NULL, "\n", &saveptr)) {
    char *cols[16];
    int ncols = 0;
    char *p = line;
    while (ncols < 16) {
      cols[ncols++] = p;
      char *tab = strchr(p, '\t');
      if (!tab) break;
      *tab = '\0';
      p = tab + 1;
    }
    if (ncols >= field && strcmp(cols[ncols - 1], identity) == 0) {
      snprintf(out, out_sz, "%s", cols[field - 1]);
      break;
    }
  }
  free(content);
}

static void configured_monitor_scale(char *out, size_t out_sz) {
  out[0] = '\0';
  saved_internal_monitor_value("scale", out, out_sz);
  if (!out[0] && internal_mon[0]) {
    configured_monitor_value(internal_mon, "scale", out, out_sz);
  }
  if (!out[0]) {
    configured_monitor_value("", "scale", out, out_sz);
  }
  if (!out[0]) {
    lua_local_value("omarchy_monitor_scale", out, out_sz);
  }
}

static void load_hyprland_monitors(void) {
  if (monitors_loaded) return;
  monitors_loaded = true;
  monitor_count = 0;

  char rdir_buf[128];
  const char *rdir = getenv("XDG_RUNTIME_DIR");
  if (!rdir || !rdir[0]) {
    snprintf(rdir_buf, sizeof(rdir_buf), "/run/user/%u", (unsigned)getuid());
    rdir = rdir_buf;
  }

  char sock_path[320] = "";
  const char *sig = getenv("HYPRLAND_INSTANCE_SIGNATURE");
  if (sig && sig[0]) {
    snprintf(sock_path, sizeof(sock_path), "%.120s/hypr/%.120s/.socket.sock", rdir, sig);
  } else {
    char hypr_dir[160];
    snprintf(hypr_dir, sizeof(hypr_dir), "%.140s/hypr", rdir);
    DIR *hd = opendir(hypr_dir);
    if (hd) {
      struct dirent *he;
      while ((he = readdir(hd)) != NULL) {
        if (he->d_name[0] == '.') continue;
        snprintf(sock_path, sizeof(sock_path), "%.140s/%.120s/.socket.sock",
                 hypr_dir, he->d_name);
        struct stat st;
        if (stat(sock_path, &st) == 0) break;
        sock_path[0] = '\0';
      }
      closedir(hd);
    }
  }
  if (!sock_path[0]) return;

  int sock = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (sock < 0) return;

  struct sockaddr_un addr;
  memset(&addr, 0, sizeof(addr));
  addr.sun_family = AF_UNIX;
  snprintf(addr.sun_path, sizeof(addr.sun_path), "%.107s", sock_path);

  if (connect(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
    close(sock);
    return;
  }

  const char *req = "j/monitors all";
  if (write(sock, req, strlen(req)) < 0) {
    close(sock);
    return;
  }

  size_t cap = 16384;
  size_t len = 0;
  char *json = malloc(cap);
  if (!json) {
    close(sock);
    return;
  }
  while (true) {
    if (len + 4096 >= cap) {
      cap *= 2;
      if (cap > 1024 * 1024) break;
      char *nb = realloc(json, cap);
      if (!nb) break;
      json = nb;
    }
    ssize_t n = read(sock, json + len, cap - 1 - len);
    if (n <= 0) {
      if (n < 0 && errno == EINTR) continue;
      break;
    }
    len += (size_t)n;
  }
  close(sock);
  json[len] = '\0';

  /* Lightweight JSON parser for top-level objects in `monitors all -j`. */
  int depth = 0;
  bool in_str = false;
  bool esc = false;
  MonitorInfo cur;
  memset(&cur, 0, sizeof(cur));

  for (const char *p = json; *p; p++) {
    char c = *p;
    if (in_str) {
      if (esc) {
        esc = false;
      } else if (c == '\\') {
        esc = true;
      } else if (c == '"') {
        in_str = false;
      }
      continue;
    }

    if (c == '"') {
      /* At object depth 1, check key names "name", "scale", "disabled". */
      if (depth == 1) {
        const char *kstart = p + 1;
        const char *kend = kstart;
        while (*kend && *kend != '"') {
          if (*kend == '\\' && kend[1]) kend++;
          kend++;
        }
        size_t klen = (size_t)(kend - kstart);
        const char *after = *kend ? kend + 1 : kend;
        while (*after && isspace((unsigned char)*after)) after++;
        if (*after == ':') {
          after++;
          while (*after && isspace((unsigned char)*after)) after++;
          if (klen == 4 && strncmp(kstart, "name", 4) == 0 && *after == '"') {
            after++;
            size_t i = 0;
            while (*after && *after != '"' && i + 1 < sizeof(cur.name)) {
              if (*after == '\\' && after[1]) after++;
              cur.name[i++] = *after++;
            }
            cur.name[i] = '\0';
            p = *after ? after : after - 1;
            continue;
          } else if (klen == 5 && strncmp(kstart, "scale", 5) == 0) {
            size_t i = 0;
            while (*after && (isdigit((unsigned char)*after) || *after == '.') &&
                   i + 1 < sizeof(cur.scale)) {
              cur.scale[i++] = *after++;
            }
            cur.scale[i] = '\0';
            p = after - 1;
            continue;
          } else if (klen == 8 && strncmp(kstart, "disabled", 8) == 0) {
            if (strncmp(after, "true", 4) == 0) {
              cur.disabled = true;
              p = after + 3;
              continue;
            } else if (strncmp(after, "false", 5) == 0) {
              cur.disabled = false;
              p = after + 4;
              continue;
            }
          }
        }
      }
      in_str = true;
    } else if (c == '{') {
      depth++;
      if (depth == 1) {
        memset(&cur, 0, sizeof(cur));
      }
    } else if (c == '}') {
      if (depth == 1 && cur.name[0] && monitor_count < MAX_MONITORS) {
        monitors[monitor_count++] = cur;
      }
      if (depth > 0) depth--;
    }
  }

  free(json);
}

static void current_internal_scale(char *out, size_t out_sz) {
  out[0] = '\0';
  if (!internal_mon[0]) return;
  load_hyprland_monitors();
  for (int i = 0; i < monitor_count; i++) {
    if (strcmp(monitors[i].name, internal_mon) == 0 && !monitors[i].disabled) {
      snprintf(out, out_sz, "%s", monitors[i].scale);
      return;
    }
  }
}

static bool other_output_enabled(void) {
  load_hyprland_monitors();
  for (int i = 0; i < monitor_count; i++) {
    if (strcmp(monitors[i].name, internal_mon) != 0 &&
        strcmp(monitors[i].name, "FALLBACK") != 0 && !monitors[i].disabled) {
      return true;
    }
  }
  return false;
}

static void remember_internal_scale(void) {
  char scale[64];
  current_internal_scale(scale, sizeof(scale));
  if (!valid_scale(scale)) return;
  mkdir_p(toggles_dir);
  write_file_line(scale_state_path, scale);
}

static void read_monitor_scale(const char *pre_configured, char *out,
                               size_t out_sz) {
  char scale[64];
  if (pre_configured) {
    snprintf(scale, sizeof(scale), "%s", pre_configured);
  } else {
    configured_monitor_scale(scale, sizeof(scale));
  }

  if (valid_scale(scale)) {
    snprintf(out, out_sz, "%s", scale);
    return;
  }

  char *saved = read_entire_file(scale_state_path);
  if (saved) {
    size_t l = strlen(saved);
    while (l > 0 && isspace((unsigned char)saved[l - 1])) saved[--l] = '\0';
    if (valid_scale(saved)) {
      snprintf(out, out_sz, "%s", saved);
      free(saved);
      return;
    }
    free(saved);
  }

  snprintf(out, out_sz, "2");
}

static void read_monitor_position(char *out, size_t out_sz) {
  char pos[128];
  saved_internal_monitor_value("position", pos, sizeof(pos));
  if (!pos[0] && internal_mon[0]) {
    configured_monitor_value(internal_mon, "position", pos, sizeof(pos));
  }
  if (valid_position(pos)) {
    snprintf(out, out_sz, "%s", pos);
  } else {
    snprintf(out, out_sz, "auto");
  }
}

static void enable_internal_output(const char *opt_scale) {
  if (!internal_mon[0]) return;
  char scale[64], position[128], mode[128];

  if (opt_scale && opt_scale[0]) {
    snprintf(scale, sizeof(scale), "%s", opt_scale);
  } else {
    read_monitor_scale(NULL, scale, sizeof(scale));
  }
  read_monitor_position(position, sizeof(position));
  saved_internal_monitor_value("mode", mode, sizeof(mode));
  if (!valid_mode(mode)) snprintf(mode, sizeof(mode), "preferred");

  const char *enable = "";
  if (run_cmd1("omarchy-hw-external-monitors") != 0 && !other_output_enabled()) {
    enable = "disabled = false, ";
  }

  char expr[640];
  snprintf(expr, sizeof(expr),
           "hl.monitor({ output = \"%s\", %smode = \"%s\", position = \"%s\", "
           "scale = %s })",
           internal_mon, enable, mode, position, scale);
  run_cmd3("hyprctl", "eval", expr);
}

static void sync_internal_scale(void) {
  if (!internal_mon[0]) return;

  char configured_scale[64], active_scale[64], desired_scale[64];
  configured_monitor_scale(configured_scale, sizeof(configured_scale));
  current_internal_scale(active_scale, sizeof(active_scale));

  if (!valid_scale(configured_scale) && valid_scale(active_scale)) return;
  if (panel_settings_off() && valid_scale(active_scale)) return;

  read_monitor_scale(configured_scale, desired_scale, sizeof(desired_scale));
  if (scales_match(active_scale, desired_scale)) return;

  enable_internal_output(desired_scale);
}

static void dpms_internal(const char *action) {
  if (!internal_mon[0]) return;
  char expr[256];
  snprintf(expr, sizeof(expr),
           "hl.dsp.dpms({ action = \"%s\", monitor = \"%s\" })", action,
           internal_mon);
  run_cmd3("hyprctl", "dispatch", expr);
}

static void enable_internal(void) {
  bool changed = false;
  if (file_exists(clamshell_flag)) {
    unlink(clamshell_flag);
    changed = true;
  }
  if (changed) {
    run_cmd1("omarchy-restart-hyprctl");
    monitors_loaded = false;
  }
  if (file_exists(manual_disable_flag) &&
      run_cmd1("omarchy-hyprland-monitor-external-active") == 0) {
    return;
  }
  sync_internal_scale();
  if (changed) dpms_internal("enable");
}

static void disable_internal(void) {
  if (!internal_mon[0]) exit(0);
  if (file_exists(manual_disable_flag)) return;

  mkdir_p(toggles_dir);
  remember_internal_scale();

  char config[256];
  snprintf(config, sizeof(config),
           "hl.monitor({ output = \"%s\", disabled = true })", internal_mon);

  bool need_write = true;
  char *existing = read_entire_file(clamshell_flag);
  if (existing) {
    size_t l = strlen(existing);
    while (l > 0 && (existing[l - 1] == '\n' || existing[l - 1] == '\r')) {
      existing[--l] = '\0';
    }
    if (strcmp(existing, config) == 0) need_write = false;
    free(existing);
  }

  if (need_write) {
    write_file_line(clamshell_flag, config);
    run_cmd1("omarchy-restart-hyprctl");
  }
}

int main(void) {
  const char *home = getenv("HOME");
  if (!home || !home[0]) return 1;
  snprintf(home_dir, sizeof(home_dir), "%s", home);

  const char *state_home = getenv("XDG_STATE_HOME");
  char state_base[560];
  if (state_home && state_home[0]) {
    snprintf(state_base, sizeof(state_base), "%s", state_home);
  } else {
    snprintf(state_base, sizeof(state_base), "%s/.local/state", home_dir);
  }

  snprintf(toggles_dir, sizeof(toggles_dir), "%s/.local/state/omarchy/toggles/hypr",
           home_dir);
  snprintf(clamshell_flag, sizeof(clamshell_flag),
           "%s/internal-monitor-clamshell.lua", toggles_dir);
  snprintf(manual_disable_flag, sizeof(manual_disable_flag),
           "%s/internal-monitor-disable.lua", toggles_dir);
  snprintf(scale_state_path, sizeof(scale_state_path),
           "%s/internal-monitor-scale", toggles_dir);
  snprintf(monitor_lua_path, sizeof(monitor_lua_path),
           "%s/.config/hypr/monitors.lua", home_dir);
  snprintf(monitor_settings_path, sizeof(monitor_settings_path),
           "%s/omarchy/monitors/settings", state_base);

  char *get_laptop[] = {"omarchy-hyprland-monitor-laptop", NULL};
  run_cmd_capture(get_laptop, internal_mon, sizeof(internal_mon));

  if (!valid_connector_name(internal_mon)) {
    fprintf(stderr, "Refusing unsafe internal monitor name\n");
    return 1;
  }

  run_cmd2("omarchy-hyprland-monitor-internal", "recover");
  run_cmd2("omarchy-hyprland-monitor-internal-mirror", "recover");

  if (run_cmd1("omarchy-hw-clamshell") == 0 &&
      run_cmd1("omarchy-hyprland-monitor-external-active") == 0) {
    disable_internal();
  } else {
    enable_internal();
  }

  free(monitor_lua_raw);
  free(monitor_lua_stripped);
  return 0;
}
