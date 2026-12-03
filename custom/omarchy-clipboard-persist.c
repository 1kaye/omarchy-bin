/* [OMARCHY-CUSTOM-KEEP: custom-tool]
 * Non-upstream static C replacement for shell clipboard plugin's persist helper
 * (used by cloned ~/.config/omarchy/plugins/ikaye.clipboard/). */
#include "common.h"
#include "json.h"

/* [OMARCHY-CUSTOM-KEEP: clipboard-persist-nul-and-fast-probe]
 * Probe `wl-paste --list-types` with a pipe + poll() so exit wakes instantly
 * instead of incurring run_cmd_alloc's mandatory 25ms usleep, preserve embedded
 * NUL bytes via JVal.str_len, ignore SIGPIPE, and retry waitpid on EINTR. */
static bool clipboard_empty(void) {
  int pfd[2];
  if (pipe(pfd) < 0) return false;
  pid_t pid = fork();
  if (pid < 0) {
    close(pfd[0]);
    close(pfd[1]);
    return false;
  }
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
    char *av[] = {"wl-paste", "--list-types", NULL};
    execvp(av[0], av);
    _exit(127);
  }
  close(pfd[1]);
  int fl = fcntl(pfd[0], F_GETFL, 0);
  if (fl >= 0) fcntl(pfd[0], F_SETFL, fl | O_NONBLOCK);

  long long deadline = monotonic_ms_now() + 1000;
  bool timed_out = false, pipe_eof = false;
  while (!pipe_eof) {
    long long rem = deadline - monotonic_ms_now();
    if (rem <= 0) {
      timed_out = true;
      break;
    }
    struct pollfd pf = {.fd = pfd[0], .events = POLLIN};
    int pr = poll(&pf, 1, (int)rem);
    if (pr < 0) {
      if (errno == EINTR) continue;
      break;
    }
    if (pr == 0) {
      timed_out = true;
      break;
    }
    char discard[1024];
    while (true) {
      ssize_t n = read(pfd[0], discard, sizeof(discard));
      if (n > 0) continue;
      if (n == 0) {
        pipe_eof = true;
        break;
      }
      if (errno == EINTR) continue;
      if (errno == EAGAIN || errno == EWOULDBLOCK) break;
      pipe_eof = true;
      break;
    }
  }
  close(pfd[0]);

  int st = 0;
  pid_t wr = 0;
  if (!timed_out) {
    while ((wr = waitpid(pid, &st, WNOHANG)) == 0) {
      if (monotonic_ms_now() >= deadline) {
        timed_out = true;
        break;
      }
      usleep(1000);
    }
    if (wr < 0 && errno == EINTR) {
      while ((wr = waitpid(pid, &st, 0)) < 0 && errno == EINTR) {
      }
    }
  }
  if (timed_out) {
    kill(pid, SIGTERM);
    long long kill_at = monotonic_ms_now() + 100;
    while ((wr = waitpid(pid, &st, WNOHANG)) == 0) {
      if (monotonic_ms_now() >= kill_at) {
        kill(pid, SIGKILL);
        while ((wr = waitpid(pid, &st, 0)) < 0 && errno == EINTR) {
        }
        break;
      }
      usleep(5000);
    }
    return false;
  }
  return wr == pid && WIFEXITED(st) && WEXITSTATUS(st) == 1;
}

static char *read_stdin_alloc(size_t *out_len) {
  size_t cap = 4096, len = 0;
  char *buf = malloc(cap);
  if (!buf) return NULL;
  while (true) {
    if (len + 4096 >= cap) {
      if (cap >= 64 * 1024 * 1024) break;
      size_t nc = cap * 2;
      char *nb = realloc(buf, nc);
      if (!nb) break;
      buf = nb;
      cap = nc;
    }
    ssize_t n = read(STDIN_FILENO, buf + len, cap - 1 - len);
    if (n > 0) len += (size_t)n;
    else if (n == 0) break;
    else if (errno != EINTR) break;
  }
  buf[len] = '\0';
  if (out_len) *out_len = len;
  return buf;
}

int main(int argc, char **argv) {
  signal(SIGPIPE, SIG_IGN);
  const char *mode = (argc >= 2) ? argv[1] : "";

  if (strcmp(mode, "text") == 0) {
    if (!clipboard_empty()) return 2;
    char *raw = read_stdin_alloc(NULL);
    if (!raw) return 1;
    JVal *v = jparse(raw);
    free(raw);
    if (!v || v->type != J_STR) {
      jval_free(v);
      return 1;
    }

    int pfd[2];
    if (pipe(pfd) < 0) {
      jval_free(v);
      return 1;
    }
    pid_t pid = fork();
    if (pid < 0) {
      close(pfd[0]);
      close(pfd[1]);
      jval_free(v);
      return 1;
    }
    if (pid == 0) {
      close(pfd[1]);
      dup2(pfd[0], STDIN_FILENO);
      close(pfd[0]);
      int dn = open("/dev/null", O_WRONLY);
      if (dn >= 0) {
        dup2(dn, STDOUT_FILENO);
        dup2(dn, STDERR_FILENO);
        if (dn > STDERR_FILENO) close(dn);
      }
      char *av[] = {"wl-copy", "--type", "text/plain", NULL};
      execvp(av[0], av);
      _exit(127);
    }
    close(pfd[0]);
    const char *s = v->u.s;
    size_t slen = v->str_len, off = 0;
    bool wok = true;
    while (off < slen) {
      ssize_t w = write(pfd[1], s + off, slen - off);
      if (w <= 0) {
        if (w < 0 && errno == EINTR) continue;
        wok = false;
        break;
      }
      off += (size_t)w;
    }
    close(pfd[1]);
    int st = 0;
    pid_t wr;
    while ((wr = waitpid(pid, &st, 0)) < 0 && errno == EINTR) {
    }
    jval_free(v);
    return (wok && wr == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0) ? 0 : 1;
  }

  if (strcmp(mode, "image") == 0) {
    const char *mime = (argc >= 3) ? argv[2] : "";
    const char *path = (argc >= 4) ? argv[3] : "";
    if (!mime[0] || access(path, R_OK) != 0) return 2;
    if (!clipboard_empty()) return 2;

    pid_t pid = fork();
    if (pid < 0) return 1;
    if (pid == 0) {
      int fd = open(path, O_RDONLY);
      if (fd < 0) _exit(1);
      dup2(fd, STDIN_FILENO);
      close(fd);
      int dn = open("/dev/null", O_WRONLY);
      if (dn >= 0) {
        dup2(dn, STDOUT_FILENO);
        dup2(dn, STDERR_FILENO);
        if (dn > STDERR_FILENO) close(dn);
      }
      char *av[] = {"wl-copy", "--type", (char *)mime, NULL};
      execvp(av[0], av);
      _exit(127);
    }
    int st = 0;
    pid_t wr;
    while ((wr = waitpid(pid, &st, 0)) < 0 && errno == EINTR) {
    }
    return (wr == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0) ? 0 : 1;
  }

  return 2;
}
