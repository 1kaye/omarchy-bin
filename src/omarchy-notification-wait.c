#include "common.h"

/* [OMARCHY-CUSTOM-KEEP: notification-wait-monotonic-timeout]
 * Bound the wait strictly by a CLOCK_MONOTONIC deadline instead of counting
 * iterations, clamp OMARCHY_SHELL_IPC_TIMEOUT and busctl --timeout to the
 * remaining budget, and capture stdout in run_cmd_alloc() so poll(POLLHUP)
 * wakes immediately on exit without a 25ms sleep. Prevents a wedged shell or
 * notification bus from blocking callers (e.g. omarchy-crash-watch) for minutes. */
static int run_bounded_silent(char *const argv[], int timeout_ms) {
  char *unused = NULL;
  int rc = run_cmd_alloc(argv, timeout_ms, false, &unused);
  free(unused);
  return rc;
}

int main(int argc, char **argv) {
  long timeout = 10;
  if (argc >= 2 && is_numeric(argv[1])) {
    char *end = NULL;
    errno = 0;
    long v = strtol(argv[1], &end, 10);
    if (errno == ERANGE || v > 86400L) v = 86400L;
    if (end && *end == '\0' && v >= 0) timeout = v;
  }
  if (timeout <= 0) return 1;

  const char *dbus_addr = getenv("DBUS_SESSION_BUS_ADDRESS");
  if (!dbus_addr || !dbus_addr[0]) {
    char rdir_buf[128], bus_path[160];
    const char *rdir = getenv("XDG_RUNTIME_DIR");
    if (!rdir || !rdir[0]) {
      snprintf(rdir_buf, sizeof(rdir_buf), "/run/user/%u", (unsigned)getuid());
      rdir = rdir_buf;
    }
    snprintf(bus_path, sizeof(bus_path), "%s/bus", rdir);
    struct stat st;
    if (stat(bus_path, &st) == 0 && S_ISSOCK(st.st_mode)) {
      unsetenv("DBUS_SESSION_BUS_ADDRESS");
      setenv("XDG_RUNTIME_DIR", rdir, 1);
    }
  }

  long long deadline = monotonic_ms_now() + (long long)timeout * 1000LL;
  char *ping_argv[] = {"omarchy-shell", "notifications", "ping", NULL};

  while (true) {
    long long rem = deadline - monotonic_ms_now();
    if (rem <= 0) break;

    int step_ms = (rem > 1000LL) ? 1000 : (int)rem;
    char ipc_to[32];
    snprintf(ipc_to, sizeof(ipc_to), "%dms", step_ms);
    setenv("OMARCHY_SHELL_IPC_TIMEOUT", ipc_to, 1);

    if (run_bounded_silent(ping_argv, step_ms) == 0) {
      rem = deadline - monotonic_ms_now();
      if (rem <= 0) break;
      int dbus_ms = (rem > 1000LL) ? 1000 : (int)rem;
      char bus_to[32];
      snprintf(bus_to, sizeof(bus_to), "--timeout=%dms", dbus_ms);
      char *dbus_argv[] = {"busctl", "--user", bus_to, "call",
                           "org.freedesktop.Notifications",
                           "/org/freedesktop/Notifications",
                           "org.freedesktop.Notifications",
                           "GetServerInformation", NULL};
      if (run_bounded_silent(dbus_argv, dbus_ms) == 0) {
        return 0;
      }
    }

    rem = deadline - monotonic_ms_now();
    if (rem <= 0) break;
    int sleep_ms = (rem > 100LL) ? 100 : (int)rem;
    usleep((useconds_t)sleep_ms * 1000U);
  }
  return 1;
}
