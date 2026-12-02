#include "common.h"

static int split_colon_list(const char *s, char *buf, size_t bsz, char **out,
                            int max_out) {
  if (!s || !s[0]) return 0;
  snprintf(buf, bsz, "%s", s);
  int n = 0;
  char *p = buf;
  while (p && n < max_out) {
    char *col = strchr(p, ':');
    if (col) *col = '\0';
    if (*p) out[n++] = p;
    p = col ? col + 1 : NULL;
  }
  return n;
}

static bool desktop_installed(const char *entry, char **data_dirs, int ndata) {
  if (!entry || !entry[0]) return false;
  for (int i = 0; i < ndata; i++) {
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/applications/%s", data_dirs[i], entry);
    if (access(path, R_OK) != 0) continue;

    char *content = read_file_alloc(path, NULL);
    if (!content) return false;
    char cmd[512] = "";
    char *line = content;
    while (line && *line) {
      char *nl = strchr(line, '\n');
      if (nl) *nl = '\0';
      size_t ll = strlen(line);
      if (ll > 0 && line[ll - 1] == '\r') line[--ll] = '\0';
      if (strncmp(line, "Exec=", 5) == 0) {
        const char *v = line + 5;
        const char *sp = strchr(v, ' ');
        size_t cl = sp ? (size_t)(sp - v) : strlen(v);
        if (cl >= sizeof(cmd)) cl = sizeof(cmd) - 1;
        memcpy(cmd, v, cl);
        cmd[cl] = '\0';
        break;
      }
      line = nl ? nl + 1 : NULL;
    }
    free(content);
    return cmd[0] && cmd_in_path(cmd);
  }
  return false;
}

static bool read_default_http(const char *file, char *out, size_t sz) {
  char *content = read_file_alloc(file, NULL);
  if (!content) return false;
  bool in_sec = false, found = false;
  char *line = content;
  while (line && *line) {
    char *nl = strchr(line, '\n');
    if (nl) *nl = '\0';
    size_t ll = strlen(line);
    if (ll > 0 && line[ll - 1] == '\r') line[--ll] = '\0';
    while (ll > 0 && (line[ll - 1] == ' ' || line[ll - 1] == '\t'))
      line[--ll] = '\0';
    if (strcmp(line, "[Default Applications]") == 0) {
      in_sec = true;
    } else if (line[0] == '[') {
      in_sec = false;
    } else if (in_sec && strncmp(line, "x-scheme-handler/http=", 22) == 0) {
      snprintf(out, sz, "%s", line + 22);
      found = true;
      break;
    }
    line = nl ? nl + 1 : NULL;
  }
  free(content);
  return found;
}

static bool check_tool_default(char *const argv[], bool unset_browser,
                               char **data_dirs, int ndata, char *out,
                               size_t sz) {
  int pfd[2];
  if (pipe(pfd) < 0) return false;
  pid_t pid = fork();
  if (pid < 0) {
    close(pfd[0]);
    close(pfd[1]);
    return false;
  }
  if (pid == 0) {
    if (unset_browser) unsetenv("BROWSER");
    setenv("XDG_CURRENT_DESKTOP", "", 1);
    int dn = open("/dev/null", O_RDWR);
    if (dn >= 0) {
      dup2(dn, STDIN_FILENO);
      dup2(dn, STDERR_FILENO);
      if (dn > STDERR_FILENO) close(dn);
    }
    close(pfd[0]);
    dup2(pfd[1], STDOUT_FILENO);
    close(pfd[1]);
    execvp(argv[0], argv);
    _exit(127);
  }
  close(pfd[1]);
  size_t len = 0;
  while (len + 1 < sz) {
    ssize_t n = read(pfd[0], out + len, sz - 1 - len);
    if (n <= 0) {
      if (n < 0 && errno == EINTR) continue;
      break;
    }
    len += (size_t)n;
  }
  out[len] = '\0';
  while (len > 0 && (out[len - 1] == '\n' || out[len - 1] == '\r'))
    out[--len] = '\0';
  close(pfd[0]);
  int st = 0;
  waitpid(pid, &st, 0);
  return out[0] && strcmp(out, "omarchy-browser.desktop") != 0 &&
         desktop_installed(out, data_dirs, ndata);
}

int main(void) {
  char dh[PATH_MAX], ch[PATH_MAX];
  xdg_data_home(dh, sizeof(dh));
  xdg_config_home(ch, sizeof(ch));

  const char *dd_env = getenv("XDG_DATA_DIRS");
  const char *cd_env = getenv("XDG_CONFIG_DIRS");
  char data_env[4096], cfg_env[4096];
  snprintf(data_env, sizeof(data_env), "%s:%s", dh,
           (dd_env && dd_env[0]) ? dd_env : "/usr/local/share:/usr/share");
  snprintf(cfg_env, sizeof(cfg_env), "%s:%s", ch,
           (cd_env && cd_env[0]) ? cd_env : "/etc/xdg");

  char dbuf[4096], cbuf[4096], deskbuf[512];
  char *data_dirs[32], *cfg_dirs[32], *desktops[16];
  int ndata = split_colon_list(data_env, dbuf, sizeof(dbuf), data_dirs, 32);
  int ncfg = split_colon_list(cfg_env, cbuf, sizeof(cbuf), cfg_dirs, 32);
  int ndesk = split_colon_list(getenv("XDG_CURRENT_DESKTOP"), deskbuf,
                               sizeof(deskbuf), desktops, 16);

  char mime_dirs[64][PATH_MAX];
  int nmime = 0;
  for (int i = 0; i < ncfg && nmime < 64; i++) {
    snprintf(mime_dirs[nmime++], PATH_MAX, "%s", cfg_dirs[i]);
  }
  for (int i = 0; i < ndata && nmime < 64; i++) {
    snprintf(mime_dirs[nmime++], PATH_MAX, "%s/applications", data_dirs[i]);
  }

  for (int i = 0; i < nmime; i++) {
    for (int d = 0; d <= ndesk; d++) {
      char lpath[PATH_MAX];
      if (d < ndesk && desktops[d][0]) {
        char low[128];
        snprintf(low, sizeof(low), "%s", desktops[d]);
        for (size_t k = 0; low[k]; k++)
          low[k] = (char)tolower((unsigned char)low[k]);
        snprintf(lpath, sizeof(lpath), "%s/%s-mimeapps.list", mime_dirs[i], low);
      } else {
        snprintf(lpath, sizeof(lpath), "%s/mimeapps.list", mime_dirs[i]);
      }
      if (access(lpath, R_OK) != 0) continue;

      char handlers[512];
      if (!read_default_http(lpath, handlers, sizeof(handlers))) continue;
      char *p = handlers;
      while (p) {
        char *sc = strchr(p, ';');
        if (sc) *sc = '\0';
        if (*p && strcmp(p, "omarchy-browser.desktop") != 0 &&
            desktop_installed(p, data_dirs, ndata)) {
          printf("%s\n", p);
          return 0;
        }
        p = sc ? sc + 1 : NULL;
      }
    }
  }

  char browser[256] = "";
  char *xs_av[] = {"xdg-settings", "get", "default-web-browser", NULL};
  if (check_tool_default(xs_av, true, data_dirs, ndata, browser,
                         sizeof(browser))) {
    printf("%s\n", browser);
    return 0;
  }

  char *xm_av[] = {"xdg-mime", "query", "default", "x-scheme-handler/https",
                   NULL};
  if (check_tool_default(xm_av, false, data_dirs, ndata, browser,
                         sizeof(browser))) {
    printf("%s\n", browser);
    return 0;
  }

  for (int i = 0; i < ndata; i++) {
    char cpath[PATH_MAX];
    snprintf(cpath, sizeof(cpath), "%s/applications/mimeinfo.cache",
             data_dirs[i]);
    char *cache = read_file_alloc(cpath, NULL);
    if (!cache) continue;
    char *line = cache;
    while (line && *line) {
      char *nl = strchr(line, '\n');
      if (nl) *nl = '\0';
      size_t ll = strlen(line);
      if (ll > 0 && line[ll - 1] == '\r') line[--ll] = '\0';
      if (strncmp(line, "x-scheme-handler/https=", 23) == 0) {
        char *p = line + 23;
        while (p) {
          char *sc = strchr(p, ';');
          if (sc) *sc = '\0';
          if (*p && strcmp(p, "omarchy-browser.desktop") != 0 &&
              desktop_installed(p, data_dirs, ndata)) {
            printf("%s\n", p);
            free(cache);
            return 0;
          }
          p = sc ? sc + 1 : NULL;
        }
      }
      line = nl ? nl + 1 : NULL;
    }
    free(cache);
  }
  return 1;
}
