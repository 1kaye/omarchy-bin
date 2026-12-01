#include "common.h"
#include <poll.h>
#include <signal.h>
#include <time.h>

#define BUDGET_CAP_MS 12000L
#define LOCK_TIMEOUT_MS 1000L
#define STATUS_TIMEOUT_MS 500L

static long long boottime_ms(void) {
  struct timespec ts;
  if (clock_gettime(CLOCK_BOOTTIME, &ts) == 0) {
    return (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
  }
  return (long long)time(NULL) * 1000LL;
}

static int run_cmd_timeout(char *const argv[], long timeout_ms,
                           const char *extra_env_k, const char *extra_env_v,
                           char *out, size_t out_sz) {
  if (out && out_sz > 0) out[0] = '\0';
  if (timeout_ms <= 0) return 124;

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
    if (extra_env_k && extra_env_v) setenv(extra_env_k, extra_env_v, 1);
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

  if (pfd[1] >= 0) close(pfd[1]);

  long long deadline = boottime_ms() + timeout_ms;
  size_t total = 0;
  bool timed_out = false;
  int status = 0;
  bool exited = false;

  if (pfd[0] >= 0) {
    fcntl(pfd[0], F_SETFL, O_NONBLOCK);
  }

  while (!exited) {
    if (pfd[0] >= 0 && total + 1 < out_sz) {
      ssize_t n = read(pfd[0], out + total, out_sz - 1 - total);
      if (n > 0) total += (size_t)n;
    }

    pid_t r = waitpid(pid, &status, WNOHANG);
    if (r == pid) {
      exited = true;
      break;
    }

    long long rem = deadline - boottime_ms();
    if (rem <= 0) {
      timed_out = true;
      break;
    }

    if (pfd[0] >= 0) {
      struct pollfd pf = {.fd = pfd[0], .events = POLLIN};
      poll(&pf, 1, (int)(rem > 25 ? 25 : rem));
    } else {
      usleep((useconds_t)((rem > 25 ? 25 : rem) * 1000));
    }
  }

  if (timed_out) {
    kill(pid, SIGTERM);
    long long kill_at = boottime_ms() + 100;
    while (waitpid(pid, &status, WNOHANG) == 0) {
      if (boottime_ms() >= kill_at) {
        kill(pid, SIGKILL);
        waitpid(pid, &status, 0);
        break;
      }
      usleep(10000);
    }
  } else if (pfd[0] >= 0) {
    while (total + 1 < out_sz) {
      ssize_t n = read(pfd[0], out + total, out_sz - 1 - total);
      if (n <= 0) break;
      total += (size_t)n;
    }
  }

  if (pfd[0] >= 0) {
    close(pfd[0]);
    out[total] = '\0';
    while (total > 0 && (out[total - 1] == '\n' || out[total - 1] == '\r')) {
      out[--total] = '\0';
    }
  }

  if (timed_out) return 124;
  return WIFEXITED(status) ? WEXITSTATUS(status) : 127;
}

static long derive_budget_ms(void) {
  char out[128] = "";
  char *argv[] = {"busctl", "get-property", "org.freedesktop.login1",
                  "/org/freedesktop/login1", "org.freedesktop.login1.Manager",
                  "InhibitDelayMaxUSec", NULL};
  long long win_us = 5000000LL;
  if (run_cmd_timeout(argv, 1000, NULL, NULL, out, sizeof(out)) == 0 && out[0]) {
    char *sp = strrchr(out, ' ');
    const char *num = sp ? sp + 1 : out;
    if (is_numeric(num)) {
      long long v = atoll(num);
      if (v > 0) win_us = v;
    }
  }

  long long win_ms = win_us / 1000LL;
  long long reserve = (win_ms / 5LL > 1000LL) ? (win_ms / 5LL) : 1000LL;
  win_ms -= reserve;
  if (win_ms < 1) win_ms = 1;
  return (win_ms < BUDGET_CAP_MS) ? (long)win_ms : BUDGET_CAP_MS;
}

static long long deadline_ms = 0;

static long remaining_ms(void) {
  long long r = deadline_ms - boottime_ms();
  return (r > 0) ? (long)r : 0L;
}

static int lock_ipc(long limit_ms, const char *a1, const char *a2,
                    char *out, size_t out_sz) {
  long rem = remaining_ms();
  if (rem <= 0) return 1;
  if (limit_ms > rem) limit_ms = rem;
  char sec[32];
  snprintf(sec, sizeof(sec), "%ld.%03ld", limit_ms / 1000L, limit_ms % 1000L);
  char *argv[] = {"omarchy-shell", (char *)a1, (char *)a2, NULL};
  return run_cmd_timeout(argv, limit_ms, "OMARCHY_SHELL_IPC_TIMEOUT", sec, out, out_sz);
}

static void report_unsecured(const char *reason, const char *user_msg) {
  fprintf(stderr, "omarchy-system-sleep-lock: suspending without a secure lock (%s)\n",
          reason);
  char title[256] = "";
  char *i18n[] = {"omarchy-i18n", "lock.didNotLock", NULL};
  run_cmd_capture(i18n, title, sizeof(title));
  char *nav[] = {"omarchy-notification-send", "-u", "critical", "-g",
                 "\xf3\xb0\x8c\xbe", title, (char *)user_msg, NULL};
  run_cmd_capture(nav, NULL, 0);
  exit(1);
}

static void request_lock(void) {
  char out[128] = "";
  lock_ipc(LOCK_TIMEOUT_MS, "lock", "lock", out, sizeof(out));
  if (strcmp(out, "missing-pam") == 0) {
    char msg[256] = "";
    char *i18n[] = {"omarchy-i18n", "lock.unlockedNoLockScreen", NULL};
    run_cmd_capture(i18n, msg, sizeof(msg));
    report_unsecured("no lock screen is configured", msg);
  }
}

static int lock_state(void) {
  char out[512] = "";
  if (lock_ipc(STATUS_TIMEOUT_MS, "lock", "status", out, sizeof(out)) != 0 || !out[0]) {
    return 0; /* idle / unknown */
  }
  if (strstr(out, "\"secure\":true") || strstr(out, "\"secure\": true")) return 2;
  if (strstr(out, "\"requested\":true") || strstr(out, "\"requested\": true")) return 1;
  return 0;
}

static void sync_clamshell(void) {
  char *argv[] = {"omarchy-hyprland-monitor-clamshell", NULL};
  run_cmd_timeout(argv, 400, NULL, NULL, NULL, 0);
}

int main(int argc, char **argv) {
  long budget_ms = -1;
  if (argc >= 2 && is_numeric(argv[1])) {
    long v = atol(argv[1]);
    if (v >= 1 && v <= BUDGET_CAP_MS) budget_ms = v;
  }
  if (budget_ms < 0) budget_ms = derive_budget_ms();

  deadline_ms = boottime_ms() + budget_ms;

  char *pwl[] = {"omarchy-setup-security-passwordless-login", "--active", NULL};
  if (run_cmd_capture(pwl, NULL, 0) == 0) {
    sync_clamshell();
    return 0;
  }

  request_lock();
  sync_clamshell();

  while (remaining_ms() > 0) {
    int st = lock_state();
    if (st == 2) return 0;
    if (st == 0) request_lock();
    usleep(100000);
  }

  char reason[128], bstr[32], msg[256] = "";
  snprintf(reason, sizeof(reason), "the shell did not secure the session within %ldms",
           budget_ms);
  snprintf(bstr, sizeof(bstr), "%ld", budget_ms);
  char *i18n[] = {"omarchy-i18n", "lock.unlockedTimeout", bstr, NULL};
  run_cmd_capture(i18n, msg, sizeof(msg));
  report_unsecured(reason, msg);
  return 1;
}
