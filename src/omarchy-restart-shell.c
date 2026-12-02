#include "common.h"
#include "json.h"

static bool get_session_omarchy_path(char *out, size_t sz) {
  char *argv[] = {"systemctl", "--user", "show-environment", NULL};
  char *env_out = NULL;
  out[0] = '\0';
  if (run_cmd_alloc(argv, 2000, false, &env_out) == 0 && env_out) {
    char *line = env_out;
    while (line && *line) {
      char *nl = strchr(line, '\n');
      if (nl) *nl = '\0';
      if (strncmp(line, "OMARCHY_PATH=", 13) == 0) {
        snprintf(out, sz, "%s", line + 13);
      }
      if (!nl) break;
      line = nl + 1;
    }
  }
  free(env_out);
  if (!out[0]) {
    omarchy_dir(out, sz);
  }
  return out[0] != '\0';
}

static void ensure_hypr_sig(const char *rdir) {
  const char *sig = getenv("HYPRLAND_INSTANCE_SIGNATURE");
  if (sig && sig[0]) return;
  char hdir[PATH_MAX];
  snprintf(hdir, sizeof(hdir), "%s/hypr", rdir);
  DIR *d = opendir(hdir);
  if (!d) return;
  char best[256] = "";
  time_t best_mt = 0;
  long best_ns = -1;
  struct dirent *ent;
  while ((ent = readdir(d)) != NULL) {
    if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
    char full[PATH_MAX];
    snprintf(full, sizeof(full), "%s/%s", hdir, ent->d_name);
    struct stat st;
    if (stat(full, &st) == 0 && S_ISDIR(st.st_mode)) {
      if (!best[0] || st.st_mtim.tv_sec > best_mt ||
          (st.st_mtim.tv_sec == best_mt && st.st_mtim.tv_nsec > best_ns)) {
        best_mt = st.st_mtim.tv_sec;
        best_ns = st.st_mtim.tv_nsec;
        snprintf(best, sizeof(best), "%s", ent->d_name);
      }
    }
  }
  closedir(d);
  if (best[0]) setenv("HYPRLAND_INSTANCE_SIGNATURE", best, 1);
}

static bool lock_status_str(const char *session_om_path, char *out, size_t sz) {
  pid_t pid;
  int pfd[2];
  if (pipe(pfd) < 0) return false;
  pid = fork();
  if (pid < 0) {
    close(pfd[0]);
    close(pfd[1]);
    return false;
  }
  if (pid == 0) {
    setenv("OMARCHY_PATH", session_om_path, 1);
    setenv("OMARCHY_SHELL_IPC_TIMEOUT", "0.5s", 1);
    int dn = open("/dev/null", O_RDWR);
    if (dn >= 0) {
      dup2(dn, STDIN_FILENO);
      dup2(dn, STDERR_FILENO);
      if (dn > STDERR_FILENO) close(dn);
    }
    close(pfd[0]);
    dup2(pfd[1], STDOUT_FILENO);
    close(pfd[1]);
    char *av[] = {"omarchy-shell", "lock", "status", NULL};
    execvp(av[0], av);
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
  close(pfd[0]);
  int st = 0;
  waitpid(pid, &st, 0);
  return WIFEXITED(st) && WEXITSTATUS(st) == 0 && len > 0;
}

static int run_omarchy_shell_env(const char *session_om_path, const char *timeout,
                                 const char *a1, const char *a2, char *out,
                                 size_t sz) {
  int pfd[2] = {-1, -1};
  if (out && sz > 0 && pipe(pfd) < 0) return 127;
  pid_t pid = fork();
  if (pid < 0) {
    if (pfd[0] >= 0) {
      close(pfd[0]);
      close(pfd[1]);
    }
    return 127;
  }
  if (pid == 0) {
    setenv("OMARCHY_PATH", session_om_path, 1);
    if (timeout) setenv("OMARCHY_SHELL_IPC_TIMEOUT", timeout, 1);
    int dn = open("/dev/null", O_RDWR);
    if (dn >= 0) {
      dup2(dn, STDIN_FILENO);
      dup2(dn, STDERR_FILENO);
      if (pfd[1] < 0) dup2(dn, STDOUT_FILENO);
      if (dn > STDERR_FILENO) close(dn);
    }
    if (pfd[1] >= 0) {
      close(pfd[0]);
      dup2(pfd[1], STDOUT_FILENO);
      close(pfd[1]);
    }
    char *av[] = {"omarchy-shell", (char *)a1, (char *)a2, NULL};
    execvp(av[0], av);
    _exit(127);
  }
  if (pfd[0] >= 0) {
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
  }
  int st = 0;
  waitpid(pid, &st, 0);
  return WIFEXITED(st) ? WEXITSTATUS(st) : 127;
}

static bool relock_session(const char *session_om_path) {
  long long deadline = monotonic_ms_now() + 30000;
  while (monotonic_ms_now() < deadline) {
    char st_json[2048];
    const char *state = "idle";
    JVal *v = NULL;
    if (lock_status_str(session_om_path, st_json, sizeof(st_json))) {
      v = jparse(st_json);
      if (v && v->type == J_OBJ) {
        JVal *sec = jobj_get(v, "secure");
        JVal *req = jobj_get(v, "requested");
        if (sec && sec->type == J_BOOL && sec->u.b) state = "secure";
        else if (req && req->type == J_BOOL && req->u.b) state = "locking";
      }
      jval_free(v);
    }
    if (strcmp(state, "secure") == 0) return true;
    if (strcmp(state, "locking") != 0) {
      run_omarchy_shell_env(session_om_path, "0.5s", "lock", "lock", NULL, 0);
    }
    usleep(100000);
  }
  return false;
}

static bool notifications_ready(void) {
  char *av[] = {"busctl", "--user", "--timeout=1s", "call",
                "org.freedesktop.DBus", "/org/freedesktop/DBus",
                "org.freedesktop.DBus", "NameHasOwner", "s",
                "org.freedesktop.Notifications", NULL};
  char *out = NULL;
  int rc = run_cmd_alloc(av, 2000, false, &out);
  bool ready = (rc == 0 && out && strcmp(out, "b true") == 0);
  free(out);
  return ready;
}

static void reveal_cover(const char *cover_socket) {
  if (!cover_socket || !cover_socket[0]) return;
  int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return;
  struct sockaddr_un addr;
  memset(&addr, 0, sizeof(addr));
  addr.sun_family = AF_UNIX;
  if (strlen(cover_socket) < sizeof(addr.sun_path)) {
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", cover_socket);
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0) {
      ssize_t w = write(fd, "reveal\n", 7);
      (void)w;
    }
  }
  close(fd);
}

static bool proc_has_omarchy_path(pid_t pid, const char *tree) {
  char path[128];
  snprintf(path, sizeof(path), "/proc/%d/environ", (int)pid);
  size_t len = 0;
  char *buf = read_file_alloc(path, &len);
  if (!buf) return false;
  char needle[PATH_MAX + 32];
  int nlen = snprintf(needle, sizeof(needle), "OMARCHY_PATH=%s", tree);
  bool found = false;
  for (size_t off = 0; off < len;) {
    size_t sl = strlen(buf + off);
    if ((int)sl == nlen && strcmp(buf + off, needle) == 0) {
      found = true;
      break;
    }
    off += sl + 1;
  }
  free(buf);
  return found;
}

static int find_omarchy_shell_pids(pid_t *out, int max_out) {
  char *av[] = {"quickshell", "list", "-a", "-j", NULL};
  char *jout = NULL;
  int rc = run_cmd_alloc(av, 5000, false, &jout);
  if (rc != 0 || !jout) {
    free(jout);
    return 0;
  }
  JVal *arr = jparse(jout);
  free(jout);
  if (!arr || arr->type != J_ARR) {
    jval_free(arr);
    return 0;
  }

  int count = 0;
  for (size_t i = 0; i < arr->u.arr.count; i++) {
    JVal *item = arr->u.arr.items[i];
    if (!item || item->type != J_OBJ) continue;
    JVal *jpid = jobj_get(item, "pid");
    const char *cpath = jobj_get_str(item, "config_path", NULL);
    if (!jpid || jpid->type != J_NUM || !cpath) continue;
    if (!ends_with(cpath, "/shell/shell.qml")) continue;
    pid_t pid = (pid_t)jpid->u.num.d;
    size_t cplen = strlen(cpath);
    size_t suflen = strlen("/shell/shell.qml");
    char tree[PATH_MAX];
    if (cplen <= suflen || cplen - suflen >= sizeof(tree)) continue;
    memcpy(tree, cpath, cplen - suflen);
    tree[cplen - suflen] = '\0';

    char launcher[PATH_MAX];
    snprintf(launcher, sizeof(launcher), "%s/bin/omarchy-launch-shell", tree);
    if (access(launcher, X_OK) == 0 || proc_has_omarchy_path(pid, tree)) {
      if (count < max_out) out[count++] = pid;
    }
  }
  jval_free(arr);
  return count;
}

int main(void) {
  char session_om_path[PATH_MAX];
  get_session_omarchy_path(session_om_path, sizeof(session_om_path));

  char config_dir[PATH_MAX], shell_qml[PATH_MAX];
  snprintf(config_dir, sizeof(config_dir), "%s/shell", session_om_path);
  snprintf(shell_qml, sizeof(shell_qml), "%s/shell.qml", config_dir);
  if (!file_exists(shell_qml)) {
    fprintf(stderr, "Omarchy shell config not found: %s\n", config_dir);
    return 1;
  }

  char rdir[PATH_MAX];
  runtime_dir(rdir, sizeof(rdir));
  ensure_hypr_sig(rdir);

  int relock = 0;
  char *locked_av[] = {"omarchy-hyprland-session-locked", NULL};
  if (run_cmd_alloc(locked_av, 2000, false, NULL) == 0) {
    char st_json[2048];
    bool locking = false;
    if (lock_status_str(session_om_path, st_json, sizeof(st_json))) {
      JVal *v = jparse(st_json);
      if (v && v->type == J_OBJ) {
        JVal *sec = jobj_get(v, "secure");
        JVal *req = jobj_get(v, "requested");
        if ((sec && sec->type == J_BOOL && sec->u.b) ||
            (req && req->type == J_BOOL && req->u.b)) {
          locking = true;
        }
      }
      jval_free(v);
    }
    if (locking) {
      fprintf(stderr,
              "Refusing to restart Omarchy shell while the session is locked.\n");
      return 1;
    }
    relock = 1;
  }

  bool notifications_were_running = notifications_ready();

  const char *hsig = getenv("HYPRLAND_INSTANCE_SIGNATURE");
  char cover_socket[PATH_MAX] = "";
  snprintf(cover_socket, sizeof(cover_socket), "%s/hypr/%s/restart-cover.sock",
           rdir, hsig ? hsig : "");

  pid_t cover_pid = -1;
  if (relock == 0) {
    unlink(cover_socket);
    char cover_qml[PATH_MAX];
    snprintf(cover_qml, sizeof(cover_qml), "%s/restart-cover.qml", config_dir);
    char *cav[] = {"quickshell", "-n", "-p", cover_qml, NULL};
    cover_pid = spawn_detached(cav, true);
    long long cdeadline = monotonic_ms_now() + 2000;
    while (monotonic_ms_now() < cdeadline) {
      int wstat = 0;
      if (cover_pid > 0 && waitpid(cover_pid, &wstat, WNOHANG) == cover_pid) {
        cover_pid = -1;
        break;
      }
      struct stat st;
      if (stat(cover_socket, &st) == 0 && S_ISSOCK(st.st_mode)) break;
      usleep(50000);
    }
  }

  int exit_code = 0;

  while (true) {
    char *kav[] = {"quickshell", "kill", "-p", config_dir, "--any-display",
                   NULL};
    if (run_cmd_alloc(kav, 30000, false, NULL) != 0) break;
  }
  pid_t pids[64];
  int npids = find_omarchy_shell_pids(pids, 64);
  for (int i = 0; i < npids; i++) {
    char pbuf[32];
    snprintf(pbuf, sizeof(pbuf), "%d", (int)pids[i]);
    char *kav[] = {"quickshell", "kill", "--pid", pbuf, NULL};
    run_cmd_alloc(kav, 30000, false, NULL);
  }
  long long kdeadline = monotonic_ms_now() + 30000;
  while (monotonic_ms_now() < kdeadline && find_omarchy_shell_pids(pids, 64) > 0) {
    usleep(100000);
  }

  free(hypr_ipc_query(NULL, NULL, "dispatch hl.dsp.exec_cmd(\"omarchy-launch-shell\")"));

  bool shell_ready = false;
  long long sdeadline = monotonic_ms_now() + 60000;
  while (monotonic_ms_now() < sdeadline) {
    if (run_omarchy_shell_env(session_om_path, "0.5s", "shell", "ping", NULL, 0) == 0) {
      shell_ready = true;
      break;
    }
    usleep(100000);
  }
  if (!shell_ready) {
    fprintf(stderr, "Omarchy shell did not become ready after restart.\n");
    exit_code = 1;
    goto cleanup;
  }

  if (cover_pid > 0) {
    long long ddeadline = monotonic_ms_now() + 3000;
    while (monotonic_ms_now() < ddeadline) {
      int wstat = 0;
      if (waitpid(cover_pid, &wstat, WNOHANG) == cover_pid) {
        cover_pid = -1;
        break;
      }
      char dr[64] = "";
      if (run_omarchy_shell_env(session_om_path, "0.5s", "shell", "desktopReady",
                                dr, sizeof(dr)) == 0 &&
          strcmp(dr, "true") == 0) {
        break;
      }
      usleep(50000);
    }
  }

  if (relock && !relock_session(session_om_path)) {
    fprintf(stderr,
            "Omarchy shell restarted, but the session lock was not re-secured.\n");
    exit_code = 1;
    goto cleanup;
  }

  if (notifications_were_running) {
    bool nready = false;
    for (int attempt = 0; attempt < 20; attempt++) {
      if (notifications_ready()) {
        nready = true;
        break;
      }
      usleep(100000);
    }
    if (!nready) {
      fprintf(stderr,
              "Omarchy shell restarted, but its notification service did not become ready.\n");
      exit_code = 1;
      goto cleanup;
    }
  }

  char *inv_av[] = {"systemctl", "--user", "try-restart",
                    "omarchy-*-invitation.service", NULL};
  run_cmd_alloc(inv_av, 5000, false, NULL);

cleanup:
  if (relock == 0) reveal_cover(cover_socket);
  if (cover_pid > 0) waitpid(cover_pid, NULL, WNOHANG);
  return exit_code;
}
