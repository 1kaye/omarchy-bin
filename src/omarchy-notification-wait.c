#include "common.h"

int main(int argc, char **argv) {
  int timeout = 10;
  if (argc >= 2 && is_numeric(argv[1])) {
    timeout = atoi(argv[1]);
    if (timeout < 0) timeout = 0;
  }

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

  char *ping_argv[] = {"omarchy-shell", "notifications", "ping", NULL};
  char *dbus_argv[] = {"busctl", "--user", "call",
                       "org.freedesktop.Notifications",
                       "/org/freedesktop/Notifications",
                       "org.freedesktop.Notifications",
                       "GetServerInformation", NULL};

  int attempts = timeout * 10;
  while (attempts > 0) {
    if (run_cmd_capture(ping_argv, NULL, 0) == 0 &&
        run_cmd_capture(dbus_argv, NULL, 0) == 0) {
      return 0;
    }
    attempts--;
    usleep(100000);
  }
  return 1;
}
