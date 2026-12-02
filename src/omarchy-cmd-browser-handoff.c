#include "common.h"
#include "json.h"

static bool resolve_in_path(const char *cmd, char *out, size_t sz) {
  if (!cmd || !cmd[0]) return false;
  if (strchr(cmd, '/')) {
    if (access(cmd, X_OK) == 0 && !dir_exists(cmd)) {
      snprintf(out, sz, "%s", cmd);
      return true;
    }
    return false;
  }
  const char *path = getenv("PATH");
  if (!path) return false;
  char *dup = strdup(path);
  if (!dup) return false;
  bool ok = false;
  char *p = dup;
  while (p) {
    char *col = strchr(p, ':');
    if (col) *col = '\0';
    char cand[PATH_MAX];
    snprintf(cand, sizeof(cand), "%s/%s", *p ? p : ".", cmd);
    if (access(cand, X_OK) == 0 && !dir_exists(cand)) {
      snprintf(out, sz, "%s", cand);
      ok = true;
      break;
    }
    p = col ? col + 1 : NULL;
  }
  free(dup);
  return ok;
}

static bool allowed_flag(const char *w) {
  static const char *const exact[] = {"--no-default-browser-check",
                                      "--no-first-run",
                                      "--enable-gpu-rasterization",
                                      "--enable-zero-copy",
                                      "--enable-wayland-ime",
                                      "--ignore-gpu-blocklist",
                                      NULL};
  for (int i = 0; exact[i]; i++) {
    if (strcmp(w, exact[i]) == 0) return true;
  }
  static const char *const prefixes[] = {"--ozone-platform=",
                                         "--ozone-platform-hint=",
                                         "--password-store=",
                                         "--enable-features=",
                                         "--disable-features=",
                                         "--load-extension=",
                                         "--use-gl=",
                                         "--use-angle=",
                                         "--wayland-text-input-version=",
                                         NULL};
  for (int i = 0; prefixes[i]; i++) {
    if (strncmp(w, prefixes[i], strlen(prefixes[i])) == 0) return true;
  }
  return false;
}

static bool flags_file_ok(const char *path) {
  if (access(path, R_OK) != 0) return true;
  char *txt = read_file_alloc(path, NULL);
  if (!txt) return true;
  bool ok = true;
  char *line = txt;
  while (line && *line && ok) {
    char *nl = strchr(line, '\n');
    if (nl) *nl = '\0';
    char *hash = strchr(line, '#');
    if (hash) *hash = '\0';
    char *p = line;
    while (*p) {
      while (*p && isspace((unsigned char)*p)) p++;
      if (!*p) break;
      char *tok = p;
      while (*p && !isspace((unsigned char)*p)) p++;
      if (*p) *p++ = '\0';
      if (!allowed_flag(tok)) {
        ok = false;
        break;
      }
    }
    line = nl ? nl + 1 : NULL;
  }
  free(txt);
  return ok;
}

int main(int argc, char **argv) {
  if (argc < 2) return 1;

  char resolved[PATH_MAX] = "";
  if (!resolve_in_path(argv[1], resolved, sizeof(resolved))) return 1;

  const char *profile = NULL;
  const char *flags = NULL;
  if (strcmp(resolved, "/usr/bin/chromium") == 0) {
    profile = "chromium";
    flags = "chromium-flags.conf";
  } else if (strcmp(resolved, "/usr/bin/google-chrome-stable") == 0) {
    profile = "google-chrome";
    flags = "chrome-flags.conf";
  } else if (strcmp(resolved, "/usr/bin/brave") == 0) {
    profile = "BraveSoftware/Brave-Browser";
    flags = "brave-flags.conf";
  } else if (strcmp(resolved, "/usr/bin/brave-origin") == 0) {
    profile = "BraveSoftware/Brave-Origin";
    flags = "brave-origin-flags.conf";
  } else if (strcmp(resolved, "/usr/bin/microsoft-edge-stable") == 0) {
    profile = "microsoft-edge";
    flags = "microsoft-edge-stable-flags.conf";
  } else {
    return 1;
  }

  const char *ud = getenv("CHROME_USER_DATA_DIR");
  const char *ch = getenv("CHROME_CONFIG_HOME");
  if ((ud && ud[0]) || (ch && ch[0])) return 1;

  for (int i = 2; i < argc; i++) {
    if (strncmp(argv[i], "--user-data-dir", 15) == 0) return 1;
  }

  char config[PATH_MAX];
  xdg_config_home(config, sizeof(config));

  char socket_path[PATH_MAX];
  snprintf(socket_path, sizeof(socket_path), "%s/%s/SingletonSocket", config,
           profile);
  struct stat st;
  if (stat(socket_path, &st) != 0 || !S_ISSOCK(st.st_mode) ||
      st.st_uid != geteuid()) {
    return 1;
  }

  char etc_flags[PATH_MAX], usr_flags[PATH_MAX];
  snprintf(etc_flags, sizeof(etc_flags), "/etc/%s", flags);
  snprintf(usr_flags, sizeof(usr_flags), "%s/%s", config, flags);
  if (!flags_file_ok(etc_flags) || !flags_file_ok(usr_flags)) return 1;

  int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return 1;
  struct sockaddr_un addr;
  memset(&addr, 0, sizeof(addr));
  addr.sun_family = AF_UNIX;
  if (strlen(socket_path) >= sizeof(addr.sun_path)) {
    close(fd);
    return 1;
  }
  snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", socket_path);
  if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
    close(fd);
    return 1;
  }

  char cwd[PATH_MAX] = "/";
  if (!getcwd(cwd, sizeof(cwd))) snprintf(cwd, sizeof(cwd), "/");

  JSB sb = {0};
  jsb_append_n(&sb, "START", 5);
  jsb_append_c(&sb, '\0');
  jsb_append(&sb, cwd);
  jsb_append_c(&sb, '\0');
  jsb_append_n(&sb, "browser", 7);
  for (int i = 2; i < argc; i++) {
    jsb_append_c(&sb, '\0');
    jsb_append(&sb, argv[i]);
  }

  size_t off = 0;
  bool sent_ok = true;
  while (off < sb.len) {
    ssize_t w = write(fd, sb.buf + off, sb.len - off);
    if (w <= 0) {
      if (w < 0 && errno == EINTR) continue;
      sent_ok = false;
      break;
    }
    off += (size_t)w;
  }
  free(sb.buf);
  if (!sent_ok) {
    close(fd);
    return 1;
  }
  shutdown(fd, SHUT_WR);

  char reply[64] = "";
  size_t rlen = 0;
  long long deadline = monotonic_ms_now() + 2000;
  while (rlen + 1 < sizeof(reply)) {
    long long rem = deadline - monotonic_ms_now();
    if (rem <= 0) break;
    struct pollfd pf = {.fd = fd, .events = POLLIN};
    int pr = poll(&pf, 1, (int)rem);
    if (pr <= 0) break;
    ssize_t n = read(fd, reply + rlen, sizeof(reply) - 1 - rlen);
    if (n <= 0) break;
    rlen += (size_t)n;
  }
  close(fd);
  reply[rlen] = '\0';
  return strcmp(reply, "ACK") == 0 ? 0 : 1;
}
