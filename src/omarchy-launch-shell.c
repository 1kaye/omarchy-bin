#include "common.h"
#include <limits.h>
#include <signal.h>
#include <time.h>

static volatile sig_atomic_t terminating = 0;
static volatile sig_atomic_t shell_pid = -1;

static void on_stop(int sig) {
  (void)sig;
  terminating = 1;
  pid_t p = (pid_t)shell_pid;
  if (p > 0) kill(p, SIGTERM);
}

static time_t mono_sec(void) {
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) return ts.tv_sec;
  return time(NULL);
}

static bool compositor_alive(void) {
  for (int attempt = 0; attempt < 3; attempt++) {
    if (terminating) return false;
    char *resp = hypr_ipc_query(NULL, NULL, "j/monitors");
    if (resp && resp[0] == '[') {
      free(resp);
      return true;
    }
    free(resp);
    if (terminating) return false;
    if (attempt < 2) usleep(500000);
  }
  return false;
}

static void log_shell_msg(const char *msg) {
  char *argv[] = {"logger", "-t", "omarchy-shell", (char *)msg, NULL};
  run_cmd_capture(argv, NULL, 0);
}

static int run_shell(const char *omarchy_path) {
  char bg_link[640], bg_resolved[PATH_MAX] = "";
  snprintf(bg_link, sizeof(bg_link), "%s/.local/state/omarchy/current/background", get_home());
  if (!realpath(bg_link, bg_resolved)) bg_resolved[0] = '\0';

  char shell_dir[640];
  snprintf(shell_dir, sizeof(shell_dir), "%.580s/shell", omarchy_path);

  /* [OMARCHY-CUSTOM-KEEP: launch-shell-reap-and-signal-safety]
   * 1) Block stop signals across terminating-check + fork() + shell_pid assignment
   *    (and clearing shell_pid after waitpid) so SIGTERM/SIGINT/SIGHUP can never
   *    miss a newly forked shell or signal a recycled PID.
   * 2) Wait with waitpid(-1, ...) instead of waitpid(pid, ...) so the background
   *    startup-cover quickshell child is reaped immediately on exit instead of
   *    staying <defunct> for the entire session lifetime. */
  sigset_t stop_mask, old_mask;
  sigemptyset(&stop_mask);
  sigaddset(&stop_mask, SIGHUP);
  sigaddset(&stop_mask, SIGINT);
  sigaddset(&stop_mask, SIGTERM);
  sigprocmask(SIG_BLOCK, &stop_mask, &old_mask);

  if (terminating) {
    sigprocmask(SIG_SETMASK, &old_mask, NULL);
    return 0;
  }

  pid_t pid = fork();
  if (pid < 0) {
    sigprocmask(SIG_SETMASK, &old_mask, NULL);
    return 1;
  }
  if (pid == 0) {
    signal(SIGHUP, SIG_DFL);
    signal(SIGINT, SIG_DFL);
    signal(SIGTERM, SIG_DFL);
    sigprocmask(SIG_SETMASK, &old_mask, NULL);
    setenv("OMARCHY_STARTUP_BACKGROUND", bg_resolved, 1);
    const char *mc = getenv("MALLOC_CONF");
    if (!mc || !mc[0]) {
      setenv("MALLOC_CONF",
             "narenas:2,tcache_max:4096,background_thread:true,"
             "dirty_decay_ms:1000,muzzy_decay_ms:0,thp:never",
             1);
    }
    setenv("QS_DISABLE_FILE_WATCHER", "1", 1);
    setenv("QS_NO_RELOAD_POPUP", "1", 1);
    setenv("QS_DISABLE_CRASH_HANDLER", "1", 1);
    execlp("systemd-cat", "systemd-cat", "-t", "omarchy-shell", "--",
           "quickshell", "-n", "-p", shell_dir, (char *)NULL);
    _exit(127);
  }

  shell_pid = (sig_atomic_t)pid;
  sigprocmask(SIG_SETMASK, &old_mask, NULL);

  int status = 0;
  while (true) {
    int st = 0;
    pid_t r = waitpid(-1, &st, 0);
    if (r == pid) {
      status = st;
      break;
    }
    if (r > 0) continue; /* reaped startup-cover or other finished child */
    if (r < 0 && errno == EINTR) continue;
    break;
  }

  sigprocmask(SIG_BLOCK, &stop_mask, &old_mask);
  shell_pid = -1;
  sigprocmask(SIG_SETMASK, &old_mask, NULL);

  if (WIFEXITED(status)) return WEXITSTATUS(status);
  if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
  return 1;
}

int main(void) {
  struct sigaction sa;
  memset(&sa, 0, sizeof(sa));
  sa.sa_handler = on_stop;
  sigaction(SIGHUP, &sa, NULL);
  sigaction(SIGINT, &sa, NULL);
  sigaction(SIGTERM, &sa, NULL);

  const char *omarchy_path = getenv("OMARCHY_PATH");
  if (!omarchy_path || !omarchy_path[0]) omarchy_path = "/usr/share/omarchy";

  const char *home = get_home();
  const char *rdir = getenv("XDG_RUNTIME_DIR");
  char session_marker[640], setup_cover[640], setup_picture[640] = "";
  snprintf(session_marker, sizeof(session_marker),
           "%s/.local/state/omarchy/background-intro.session-id", home);
  snprintf(setup_cover, sizeof(setup_cover),
           "%s/.local/state/omarchy/setup-cover.png", home);

  if (file_exists(setup_cover) && dir_exists("/run/omarchy-provision-owner") &&
      rdir && rdir[0]) {
    char dst[640];
    snprintf(dst, sizeof(dst), "%.580s/omarchy-setup-cover.png", rdir);
    if (rename(setup_cover, dst) == 0 || (copy_file(setup_cover, dst) && unlink(setup_cover) == 0)) {
      snprintf(setup_picture, sizeof(setup_picture), "%s", dst);
    }
  }
  unlink(setup_cover);

  const char *cur_sid = getenv("OMARCHY_SESSION_ID");
  if (!cur_sid || !cur_sid[0]) cur_sid = getenv("HYPRLAND_INSTANCE_SIGNATURE");
  if (!cur_sid) cur_sid = "";

  char saved_sid[256] = "";
  bool matched = read_small_file(session_marker, saved_sid, sizeof(saved_sid)) &&
                 strcmp(saved_sid, cur_sid) == 0;
  if (!matched) {
    pid_t cp = fork();
    if (cp == 0) {
      signal(SIGHUP, SIG_DFL);
      signal(SIGINT, SIG_DFL);
      signal(SIGTERM, SIG_DFL);
      char cover_qml[640];
      snprintf(cover_qml, sizeof(cover_qml), "%.580s/shell/startup-cover.qml", omarchy_path);
      setenv("OMARCHY_STARTUP_COVER_IMAGE", setup_picture, 1);
      setenv("QS_DISABLE_FILE_WATCHER", "1", 1);
      setenv("QS_NO_RELOAD_POPUP", "1", 1);
      setenv("QS_DISABLE_CRASH_HANDLER", "1", 1);
      execlp("systemd-cat", "systemd-cat", "-t", "omarchy-startup-cover", "--",
             "quickshell", "-n", "-p", cover_qml, (char *)NULL);
      _exit(127);
    }
  }

  int attempts = 0;
  time_t window_started = mono_sec();

  while (true) {
    /* Reap startup-cover if finished */
    while (waitpid(-1, NULL, WNOHANG) > 0) {
    }
    if (terminating) return 0;

    int status = run_shell(omarchy_path);
    if (terminating || status == 0) return 0;

    if (!compositor_alive()) return 0;

    time_t now = mono_sec();
    if (now - window_started > 60) {
      attempts = 0;
      window_started = now;
    }

    if (++attempts > 5) {
      char msg[160];
      snprintf(msg, sizeof(msg),
               "Giving up on the Omarchy shell after %d relaunches in under a minute.",
               attempts);
      log_shell_msg(msg);
      return 1;
    }

    char msg[128];
    snprintf(msg, sizeof(msg), "Omarchy shell exited with status %d; relaunching.", status);
    log_shell_msg(msg);
    sleep(1);
  }
}
