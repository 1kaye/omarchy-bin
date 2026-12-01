#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static char lock_path[512];
static char lock_wait_path[520];
static char modeless_lock_path[512];
static int backstop_seconds = 60;

static volatile sig_atomic_t running = 1;
static volatile sig_atomic_t logind_running = 1;
static volatile sig_atomic_t child_exited = 0;
static pid_t logind_watch_pid = -1;
static bool logind_watch_recheck = false;
static time_t logind_recheck_at = 0;

static void on_main_signal(int sig) {
  (void)sig;
  running = 0;
}

static void on_logind_signal(int sig) {
  (void)sig;
  logind_running = 0;
}

static void on_sigchld(int sig) {
  (void)sig;
  child_exited = 1;
}

static time_t mono_seconds(void) {
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) return ts.tv_sec;
  return time(NULL);
}

static long long mono_ms(void) {
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) {
    return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
  }
  return (long long)time(NULL) * 1000LL;
}

static void reap_non_logind_children(void) {
  child_exited = 0;
  int status;
  pid_t pid;
  while ((pid = waitpid(-1, &status, WNOHANG)) > 0) {
    if (pid == logind_watch_pid) {
      logind_watch_pid = -1;
    }
  }
}

static int run_cmd(char *const argv[]) {
  pid_t pid = fork();
  if (pid < 0) return 127;
  if (pid == 0) {
    signal(SIGTERM, SIG_DFL);
    signal(SIGINT, SIG_DFL);
    signal(SIGCHLD, SIG_DFL);
    int devnull = open("/dev/null", O_RDWR);
    if (devnull >= 0) {
      dup2(devnull, STDIN_FILENO);
      dup2(devnull, STDOUT_FILENO);
      dup2(devnull, STDERR_FILENO);
      if (devnull > STDERR_FILENO) close(devnull);
    }
    execvp(argv[0], argv);
    _exit(127);
  }
  int status = 0;
  while (waitpid(pid, &status, 0) < 0) {
    if (errno == EINTR) {
      if (!running) break;
      continue;
    }
    return 127;
  }
  if (WIFEXITED(status)) return WEXITSTATUS(status);
  return 127;
}

static int run_cmd1(const char *cmd) {
  char *argv[] = {(char *)cmd, NULL};
  return run_cmd(argv);
}

static int run_cmd2(const char *cmd, const char *arg1) {
  char *argv[] = {(char *)cmd, (char *)arg1, NULL};
  return run_cmd(argv);
}

static int sync_clamshell(void) {
  int fd = open(lock_path, O_CREAT | O_RDWR | O_CLOEXEC, 0600);
  if (fd < 0) return -1;
  if (flock(fd, LOCK_EX | LOCK_NB) < 0) {
    close(fd);
    return -1;
  }
  run_cmd1("omarchy-hyprland-monitor-clamshell");
  run_cmd1("omarchy-system-lid-inhibit");
  close(fd);
  return 0;
}

static void spawn_sync_clamshell_once(void) {
  pid_t pid = fork();
  if (pid == 0) {
    signal(SIGTERM, SIG_DFL);
    signal(SIGINT, SIG_DFL);
    signal(SIGCHLD, SIG_DFL);
    sync_clamshell();
    _exit(0);
  }
}

static void retry_clamshell_sync(bool immediate) {
  pid_t pid = fork();
  if (pid != 0) return;

  signal(SIGTERM, SIG_DFL);
  signal(SIGINT, SIG_DFL);
  signal(SIGCHLD, SIG_DFL);

  bool ran = false;
  if (immediate && sync_clamshell() == 0) ran = true;

  static const unsigned int delays[] = {1, 3, 7};
  for (size_t i = 0; i < sizeof(delays) / sizeof(delays[0]); i++) {
    sleep(delays[i]);
    if (sync_clamshell() == 0) ran = true;
  }

  if (immediate && !ran) {
    int wfd = open(lock_wait_path, O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (wfd >= 0) {
      if (flock(wfd, LOCK_EX | LOCK_NB) == 0) {
        int lfd = open(lock_path, O_CREAT | O_RDWR | O_CLOEXEC, 0600);
        if (lfd >= 0) {
          if (flock(lfd, LOCK_EX) == 0) {
            close(wfd);
            wfd = -1;
            run_cmd1("omarchy-hyprland-monitor-clamshell");
            run_cmd1("omarchy-system-lid-inhibit");
          }
          close(lfd);
        }
      }
      if (wfd >= 0) close(wfd);
    }
  }
  _exit(0);
}

static void recover_modeless(void) {
  pid_t pid = fork();
  if (pid != 0) return;

  signal(SIGTERM, SIG_DFL);
  signal(SIGINT, SIG_DFL);
  signal(SIGCHLD, SIG_DFL);

  int fd = open(modeless_lock_path, O_CREAT | O_RDWR | O_CLOEXEC, 0600);
  if (fd < 0) _exit(0);

  bool locked = false;
  for (int i = 0; i < 10; i++) {
    if (flock(fd, LOCK_EX | LOCK_NB) == 0) {
      locked = true;
      break;
    }
    usleep(100000);
  }
  if (!locked) {
    close(fd);
    _exit(0);
  }

  unsigned int delay = 3;
  int unanswered = 0;
  while (true) {
    int state = run_cmd1("omarchy-hyprland-monitor-modeless");
    if (state == 1) break;
    if (state == 2) {
      if (++unanswered > 20) break;
    } else if (state == 0) {
      unanswered = 0;
    }

    bool reloaded = false;
    if (state == 0 && run_cmd2("omarchy-hyprland-reload-guard", "paused") != 0) {
      run_cmd1("omarchy-restart-hyprctl");
      reloaded = true;
    }

    sleep(delay);
    if (reloaded) {
      delay = delay * 2 > 60 ? 60 : delay * 2;
    }
  }

  close(fd);
  _exit(0);
}

static void watch_logind_events(void) {
  setpgid(0, 0);
  struct sigaction lsa;
  memset(&lsa, 0, sizeof(lsa));
  lsa.sa_handler = on_logind_signal;
  sigaction(SIGTERM, &lsa, NULL);
  sigaction(SIGINT, &lsa, NULL);
  lsa.sa_handler = on_sigchld;
  sigaction(SIGCHLD, &lsa, NULL);

  int backoff = 1;
  bool reconnecting = false;
  time_t next_sync = mono_seconds() + backstop_seconds;

  while (logind_running) {
    int pfd[2];
    if (pipe(pfd) < 0) {
      sleep((unsigned int)backoff);
      continue;
    }
    fcntl(pfd[0], F_SETFD, FD_CLOEXEC);
    fcntl(pfd[1], F_SETFD, FD_CLOEXEC);

    pid_t gdbus_pid = fork();
    if (gdbus_pid == 0) {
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
      setenv("LC_ALL", "C", 1);
      execlp("gdbus", "gdbus", "monitor", "--system", "--dest",
             "org.freedesktop.login1", "--object-path",
             "/org/freedesktop/login1", (char *)NULL);
      _exit(127);
    }
    close(pfd[1]);

    if (reconnecting) {
      spawn_sync_clamshell_once();
      next_sync = mono_seconds() + backstop_seconds;
    }

    char owner[128] = "";
    char rbuf[4096];
    size_t rlen = 0;

    while (logind_running) {
      child_exited = 0;
      int st;
      pid_t rp;
      while ((rp = waitpid(-1, &st, WNOHANG)) > 0) {
        if (rp == gdbus_pid) gdbus_pid = -1;
      }

      time_t now = mono_seconds();
      long remaining = (long)(next_sync - now);
      if (remaining <= 0) {
        spawn_sync_clamshell_once();
        next_sync = now + backstop_seconds;
        remaining = backstop_seconds;
      }

      struct pollfd pf = {.fd = pfd[0], .events = POLLIN};
      int pr = poll(&pf, 1, (int)(remaining * 1000));
      if (pr < 0) {
        if (errno == EINTR) continue;
        break;
      }
      if (pr == 0) continue;

      ssize_t n = read(pfd[0], rbuf + rlen, sizeof(rbuf) - 1 - rlen);
      if (n <= 0) break;
      rlen += (size_t)n;
      rbuf[rlen] = '\0';

      char *line_start = rbuf;
      char *nl;
      while ((nl = strchr(line_start, '\n')) != NULL) {
        *nl = '\0';
        if ((strstr(line_start, "org.freedesktop.DBus.Properties.PropertiesChanged") &&
             strstr(line_start, "'LidClosed'")) ||
            strstr(line_start, "org.freedesktop.login1.Manager.PrepareForSleep (false,")) {
          backoff = 1;
          next_sync = mono_seconds() + backstop_seconds;
          retry_clamshell_sync(false);
        } else {
          const char *prefix = "The name org.freedesktop.login1 is owned by ";
          if (strncmp(line_start, prefix, strlen(prefix)) == 0) {
            backoff = 1;
            const char *new_owner = strrchr(line_start, ' ');
            new_owner = new_owner ? new_owner + 1 : "";
            if (reconnecting || (owner[0] != '\0' && strcmp(new_owner, owner) != 0)) {
              reconnecting = false;
              next_sync = mono_seconds() + backstop_seconds;
              retry_clamshell_sync(false);
            }
            snprintf(owner, sizeof(owner), "%s", new_owner);
          }
        }
        line_start = nl + 1;
      }
      rlen = strlen(line_start);
      if (rlen > 0 && line_start != rbuf) memmove(rbuf, line_start, rlen);
      if (rlen >= sizeof(rbuf) - 1) rlen = 0;
    }

    close(pfd[0]);
    if (gdbus_pid > 0) {
      kill(gdbus_pid, SIGTERM);
      waitpid(gdbus_pid, NULL, 0);
    }
    if (!logind_running) break;

    reconnecting = true;
    sleep((unsigned int)backoff);
    backoff = backoff * 2 > 60 ? 60 : backoff * 2;
  }

  signal(SIGTERM, SIG_IGN);
  signal(SIGINT, SIG_IGN);
  kill(-getpid(), SIGTERM);
  while (waitpid(-1, NULL, 0) > 0 || errno == EINTR) {
  }
  _exit(0);
}

static bool logind_watch_alive(void) {
  if (logind_watch_pid <= 0) return false;
  int st;
  pid_t r = waitpid(logind_watch_pid, &st, WNOHANG);
  if (r == logind_watch_pid || (r < 0 && errno == ECHILD)) {
    logind_watch_pid = -1;
    return false;
  }
  return true;
}

static void start_logind_watch(void) {
  if (logind_watch_alive()) return;
  pid_t pid = fork();
  if (pid == 0) {
    watch_logind_events();
  } else if (pid > 0) {
    logind_watch_pid = pid;
  }
}

static void stop_logind_watch(void) {
  if (logind_watch_pid > 0) {
    if (logind_watch_alive()) {
      kill(-logind_watch_pid, SIGTERM);
      while (waitpid(logind_watch_pid, NULL, 0) < 0 && errno == EINTR) {
      }
    }
    logind_watch_pid = -1;
  }
}

static void sync_logind_watch(void) {
  if (run_cmd1("omarchy-hw-laptop") != 0) {
    logind_watch_recheck = false;
    stop_logind_watch();
    return;
  }

  int state = run_cmd1("omarchy-hyprland-monitor-external-active");
  if (state == 0) {
    bool rechecked = logind_watch_recheck;
    logind_watch_recheck = false;
    start_logind_watch();
    if (rechecked) retry_clamshell_sync(false);
  } else if (state == 1) {
    bool rechecked = logind_watch_recheck;
    logind_watch_recheck = false;
    stop_logind_watch();
    if (rechecked) retry_clamshell_sync(true);
  } else {
    if (!logind_watch_recheck) {
      logind_recheck_at = mono_seconds() + backstop_seconds;
    }
    logind_watch_recheck = true;
    if (run_cmd1("omarchy-hw-external-monitors") == 0) {
      start_logind_watch();
    }
  }
}

static void handle_hypr_event(const char *event) {
  static long long last_monitor_ms = 0;

  if (strncmp(event, "monitoradded>>", 14) == 0 ||
      strncmp(event, "monitoraddedv2>>", 16) == 0 ||
      strncmp(event, "monitorremoved>>", 16) == 0 ||
      strncmp(event, "monitorremovedv2>>", 18) == 0) {
    /* Hyprland emits v1 and v2 back-to-back; coalesce within 250ms. */
    long long now = mono_ms();
    if (now - last_monitor_ms < 250) return;
    last_monitor_ms = now;

    retry_clamshell_sync(true);
    sync_logind_watch();
    recover_modeless();
  } else if (strncmp(event, "configreloaded>>", 16) == 0) {
    recover_modeless();
    if (logind_watch_recheck) sync_logind_watch();
  }
}

int main(void) {
  if (getpgrp() != getpid()) {
    setsid();
  }

  const char *runtime_dir = getenv("XDG_RUNTIME_DIR");
  const char *sig = getenv("HYPRLAND_INSTANCE_SIGNATURE");
  if (!runtime_dir || !sig || !runtime_dir[0] || !sig[0]) return 1;

  const char *lock_dir = runtime_dir[0] ? runtime_dir : "/tmp";
  snprintf(lock_path, sizeof(lock_path), "%s/omarchy-monitor-clamshell.lock", lock_dir);
  snprintf(lock_wait_path, sizeof(lock_wait_path), "%s.wait", lock_path);
  snprintf(modeless_lock_path, sizeof(modeless_lock_path), "%s/omarchy-monitor-modeless.lock", lock_dir);

  const char *bs = getenv("OMARCHY_CLAMSHELL_BACKSTOP_SECONDS");
  if (bs && bs[0]) {
    char *end = NULL;
    long v = strtol(bs, &end, 10);
    if (end && *end == '\0' && v > 0 && v < 86400) backstop_seconds = (int)v;
  }

  struct sigaction sa;
  memset(&sa, 0, sizeof(sa));
  sa.sa_handler = on_main_signal;
  sigaction(SIGTERM, &sa, NULL);
  sigaction(SIGINT, &sa, NULL);
  sa.sa_handler = on_sigchld;
  sigaction(SIGCHLD, &sa, NULL);

  int sock = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (sock < 0) return 1;

  struct sockaddr_un addr;
  memset(&addr, 0, sizeof(addr));
  addr.sun_family = AF_UNIX;
  snprintf(addr.sun_path, sizeof(addr.sun_path), "%s/hypr/%s/.socket2.sock",
           runtime_dir, sig);

  if (connect(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
    close(sock);
    return 1;
  }

  retry_clamshell_sync(true);
  sync_logind_watch();
  recover_modeless();

  char rbuf[4096];
  size_t rlen = 0;

  while (running) {
    reap_non_logind_children();

    int timeout_ms = -1;
    if (logind_watch_recheck) {
      time_t now = mono_seconds();
      long remaining = (long)(logind_recheck_at - now);
      if (remaining <= 0) {
        logind_recheck_at = now + backstop_seconds;
        sync_logind_watch();
        continue;
      }
      timeout_ms = (int)(remaining * 1000);
    }

    struct pollfd pf = {.fd = sock, .events = POLLIN};
    int pr = poll(&pf, 1, timeout_ms);
    if (pr < 0) {
      if (errno == EINTR) continue;
      break;
    }
    if (pr == 0) {
      if (logind_watch_recheck) {
        logind_recheck_at = mono_seconds() + backstop_seconds;
        sync_logind_watch();
      }
      continue;
    }

    ssize_t n = read(sock, rbuf + rlen, sizeof(rbuf) - 1 - rlen);
    if (n <= 0) {
      if (n < 0 && errno == EINTR) continue;
      break;
    }
    rlen += (size_t)n;
    rbuf[rlen] = '\0';

    char *line_start = rbuf;
    char *nl;
    while ((nl = strchr(line_start, '\n')) != NULL) {
      *nl = '\0';
      handle_hypr_event(line_start);
      line_start = nl + 1;
    }
    rlen = strlen(line_start);
    if (rlen > 0 && line_start != rbuf) memmove(rbuf, line_start, rlen);
    if (rlen >= sizeof(rbuf) - 1) rlen = 0;
  }

  close(sock);
  signal(SIGTERM, SIG_IGN);
  signal(SIGINT, SIG_IGN);
  stop_logind_watch();
  if (getpgrp() == getpid()) {
    kill(-getpid(), SIGTERM);
  }
  while (waitpid(-1, NULL, 0) > 0 || errno == EINTR) {
  }
  return 0;
}
