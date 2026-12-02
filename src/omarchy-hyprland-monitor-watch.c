#define _GNU_SOURCE
#include "common.h"
#include <stdint.h>
#include <sys/file.h>
#include <sys/ioctl.h>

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

/* ---------- Raw system D-Bus watcher for logind (replaces gdbus monitor) ---------- */

static void db_pad(uint8_t *b, size_t *pos, size_t align) {
  while ((*pos % align) != 0) b[(*pos)++] = 0;
}

static void db_u32(uint8_t *b, size_t *pos, uint32_t v) {
  db_pad(b, pos, 4);
  memcpy(b + *pos, &v, 4);
  *pos += 4;
}

static void db_str(uint8_t *b, size_t *pos, const char *s) {
  uint32_t len = (uint32_t)strlen(s);
  db_u32(b, pos, len);
  memcpy(b + *pos, s, len + 1);
  *pos += len + 1;
}

static void db_hdr_str(uint8_t *b, size_t *pos, uint8_t code, char sig_char,
                       const char *val) {
  db_pad(b, pos, 8);
  b[(*pos)++] = code;
  b[(*pos)++] = 1;
  b[(*pos)++] = (uint8_t)sig_char;
  b[(*pos)++] = 0;
  if (sig_char == 'g') {
    uint8_t len = (uint8_t)strlen(val);
    b[(*pos)++] = len;
    memcpy(b + *pos, val, len + 1);
    *pos += len + 1;
  } else {
    db_str(b, pos, val);
  }
}

static bool db_write_all(int fd, const void *data, size_t len) {
  const uint8_t *p = data;
  while (len > 0) {
    ssize_t n = write(fd, p, len);
    if (n <= 0) {
      if (n < 0 && errno == EINTR) continue;
      return false;
    }
    p += n;
    len -= (size_t)n;
  }
  return true;
}

static bool db_read_crlf(int fd, char *out, size_t out_sz) {
  size_t pos = 0;
  while (pos + 1 < out_sz) {
    char c;
    ssize_t n = read(fd, &c, 1);
    if (n <= 0) {
      if (n < 0 && errno == EINTR) continue;
      return false;
    }
    out[pos++] = c;
    if (pos >= 2 && out[pos - 2] == '\r' && out[pos - 1] == '\n') {
      out[pos] = '\0';
      return true;
    }
  }
  return false;
}

static int db_connect_system(void) {
  int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return -1;

  struct sockaddr_un sa;
  memset(&sa, 0, sizeof(sa));
  sa.sun_family = AF_UNIX;
  snprintf(sa.sun_path, sizeof(sa.sun_path), "/run/dbus/system_bus_socket");
  if (connect(fd, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
    close(fd);
    return -1;
  }

  char uid_dec[32], uid_hex[64];
  snprintf(uid_dec, sizeof(uid_dec), "%u", (unsigned)getuid());
  size_t hi = 0;
  for (size_t i = 0; uid_dec[i]; i++) {
    hi += (size_t)snprintf(uid_hex + hi, sizeof(uid_hex) - hi, "%02x",
                           (unsigned char)uid_dec[i]);
  }
  char auth[128], resp[256];
  auth[0] = '\0';
  int alen = snprintf(auth + 1, sizeof(auth) - 1, "AUTH EXTERNAL %s\r\n", uid_hex);
  if (!db_write_all(fd, auth, (size_t)(alen + 1)) ||
      !db_read_crlf(fd, resp, sizeof(resp)) || strncmp(resp, "OK ", 3) != 0 ||
      !db_write_all(fd, "BEGIN\r\n", 7)) {
    close(fd);
    return -1;
  }
  return fd;
}

static uint32_t db_send_call(int fd, uint32_t *serial_ctr, const char *dest,
                             const char *path, const char *iface,
                             const char *member, const char *sig,
                             const uint8_t *body, size_t body_len) {
  uint8_t hdr[1024];
  uint32_t serial = (*serial_ctr)++;
  size_t pos = 16;

  db_hdr_str(hdr, &pos, 1, 'o', path);
  db_hdr_str(hdr, &pos, 2, 's', iface);
  db_hdr_str(hdr, &pos, 3, 's', member);
  db_hdr_str(hdr, &pos, 6, 's', dest);
  if (sig && sig[0]) db_hdr_str(hdr, &pos, 8, 'g', sig);

  uint32_t flen = (uint32_t)(pos - 16);
  db_pad(hdr, &pos, 8);

  hdr[0] = 'l';
  hdr[1] = 1;
  hdr[2] = 0;
  hdr[3] = 1;
  uint32_t blen = (uint32_t)body_len;
  memcpy(hdr + 4, &blen, 4);
  memcpy(hdr + 8, &serial, 4);
  memcpy(hdr + 12, &flen, 4);

  if (!db_write_all(fd, hdr, pos)) return 0;
  if (body_len > 0 && !db_write_all(fd, body, body_len)) return 0;
  return serial;
}

static bool db_add_match(int fd, uint32_t *serial_ctr, const char *rule) {
  uint8_t body[512];
  size_t pos = 0;
  db_str(body, &pos, rule);
  return db_send_call(fd, serial_ctr, "org.freedesktop.DBus",
                      "/org/freedesktop/DBus", "org.freedesktop.DBus",
                      "AddMatch", "s", body, pos) != 0;
}

static bool db_read_str(const uint8_t *body, size_t blen, size_t *pos,
                        const char **out_s, uint32_t *out_len) {
  *pos = (*pos + 3u) & ~3u;
  if (*pos + 4 > blen) return false;
  uint32_t len = 0;
  memcpy(&len, body + *pos, 4);
  *pos += 4;
  if (*pos + len + 1 > blen) return false;
  *out_s = (const char *)(body + *pos);
  if (out_len) *out_len = len;
  *pos += len + 1;
  return true;
}

static bool bytes_contain(const uint8_t *hay, size_t hlen, const char *needle) {
  size_t nlen = strlen(needle);
  if (nlen == 0 || nlen > hlen) return false;
  for (size_t i = 0; i + nlen <= hlen; i++) {
    if (memcmp(hay + i, needle, nlen) == 0) return true;
  }
  return false;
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

  size_t rcap = 16384;
  uint8_t *rbuf = malloc(rcap);
  if (!rbuf) _exit(1);

  while (logind_running) {
    int dfd = db_connect_system();
    if (dfd < 0) {
      reconnecting = true;
      sleep((unsigned int)backoff);
      backoff = backoff * 2 > 60 ? 60 : backoff * 2;
      continue;
    }

    uint32_t serial_ctr = 1;
    bool ok = db_send_call(dfd, &serial_ctr, "org.freedesktop.DBus",
                           "/org/freedesktop/DBus", "org.freedesktop.DBus",
                           "Hello", NULL, NULL, 0) != 0;
    ok = ok && db_add_match(dfd, &serial_ctr,
                            "type='signal',sender='org.freedesktop.login1',"
                            "path='/org/freedesktop/login1',"
                            "interface='org.freedesktop.DBus.Properties',"
                            "member='PropertiesChanged'");
    ok = ok && db_add_match(dfd, &serial_ctr,
                            "type='signal',sender='org.freedesktop.login1',"
                            "path='/org/freedesktop/login1',"
                            "interface='org.freedesktop.login1.Manager',"
                            "member='PrepareForSleep'");
    ok = ok && db_add_match(dfd, &serial_ctr,
                            "type='signal',sender='org.freedesktop.DBus',"
                            "path='/org/freedesktop/DBus',"
                            "interface='org.freedesktop.DBus',"
                            "member='NameOwnerChanged',arg0='org.freedesktop.login1'");

    uint8_t gno_body[64];
    size_t gno_pos = 0;
    db_str(gno_body, &gno_pos, "org.freedesktop.login1");
    uint32_t gno_serial = ok ? db_send_call(dfd, &serial_ctr, "org.freedesktop.DBus",
                                            "/org/freedesktop/DBus",
                                            "org.freedesktop.DBus", "GetNameOwner",
                                            "s", gno_body, gno_pos)
                             : 0;

    if (!ok || !gno_serial) {
      close(dfd);
      reconnecting = true;
      sleep((unsigned int)backoff);
      backoff = backoff * 2 > 60 ? 60 : backoff * 2;
      continue;
    }

    if (reconnecting) {
      spawn_sync_clamshell_once();
      next_sync = mono_seconds() + backstop_seconds;
    }

    char owner[128] = "";
    size_t rlen = 0;

    while (logind_running) {
      child_exited = 0;
      int st;
      while (waitpid(-1, &st, WNOHANG) > 0) {
      }

      time_t now = mono_seconds();
      long remaining = (long)(next_sync - now);
      if (remaining <= 0) {
        spawn_sync_clamshell_once();
        next_sync = now + backstop_seconds;
        remaining = backstop_seconds;
      }

      struct pollfd pf = {.fd = dfd, .events = POLLIN};
      int pr = poll(&pf, 1, (int)(remaining * 1000));
      if (pr < 0) {
        if (errno == EINTR) continue;
        break;
      }
      if (pr == 0) continue;

      if (rlen + 4096 > rcap) {
        if (rcap >= 262144) break;
        rcap *= 2;
        uint8_t *nb = realloc(rbuf, rcap);
        if (!nb) break;
        rbuf = nb;
      }
      ssize_t n = read(dfd, rbuf + rlen, rcap - rlen);
      if (n <= 0) {
        if (n < 0 && errno == EINTR) continue;
        break;
      }
      rlen += (size_t)n;

      size_t off = 0;
      while (rlen - off >= 16) {
        const uint8_t *m = rbuf + off;
        if (m[0] != 'l') {
          off = rlen;
          break;
        }
        uint8_t mtype = m[1];
        uint32_t blen = 0, flen = 0;
        memcpy(&blen, m + 4, 4);
        memcpy(&flen, m + 12, 4);
        size_t padded_f = (flen + 7u) & ~7u;
        size_t mlen = 16u + padded_f + blen;
        if (mlen > 262144) {
          off = rlen;
          break;
        }
        if (rlen - off < mlen) break;

        char iface[128] = "", member[128] = "";
        uint32_t reply_serial = 0;
        const uint8_t *fbuf = m + 16;
        size_t fpos = 0;
        while (fpos + 4 <= flen) {
          fpos = (fpos + 7u) & ~7u;
          if (fpos + 4 > flen) break;
          uint8_t code = fbuf[fpos++];
          uint8_t slen = fbuf[fpos++];
          if (fpos + slen + 1 > flen) break;
          char sig = (char)fbuf[fpos];
          fpos += slen + 1;
          if (sig == 's' || sig == 'o') {
            fpos = (fpos + 3u) & ~3u;
            if (fpos + 4 > flen) break;
            uint32_t vlen = 0;
            memcpy(&vlen, fbuf + fpos, 4);
            fpos += 4;
            if (fpos + vlen + 1 > flen) break;
            if (code == 2) snprintf(iface, sizeof(iface), "%.*s", (int)vlen, (const char *)(fbuf + fpos));
            else if (code == 3) snprintf(member, sizeof(member), "%.*s", (int)vlen, (const char *)(fbuf + fpos));
            fpos += vlen + 1;
          } else if (sig == 'u') {
            fpos = (fpos + 3u) & ~3u;
            if (fpos + 4 > flen) break;
            uint32_t v = 0;
            memcpy(&v, fbuf + fpos, 4);
            if (code == 5) reply_serial = v;
            fpos += 4;
          } else if (sig == 'g') {
            if (fpos + 1 > flen) break;
            uint8_t vlen = fbuf[fpos++];
            if (fpos + vlen + 1 > flen) break;
            fpos += vlen + 1;
          } else {
            break;
          }
        }

        const uint8_t *body = m + 16 + padded_f;
        size_t bpos = 0;

        if (mtype == 2 && reply_serial == gno_serial) {
          const char *ow = NULL;
          uint32_t owlen = 0;
          if (db_read_str(body, blen, &bpos, &ow, &owlen)) {
            backoff = 1;
            if (reconnecting) {
              reconnecting = false;
              next_sync = mono_seconds() + backstop_seconds;
              retry_clamshell_sync(false);
            }
            snprintf(owner, sizeof(owner), "%.*s", (int)owlen, ow);
          }
        } else if (mtype == 4) {
          if (strcmp(iface, "org.freedesktop.DBus.Properties") == 0 &&
              strcmp(member, "PropertiesChanged") == 0 &&
              bytes_contain(body, blen, "LidClosed")) {
            backoff = 1;
            next_sync = mono_seconds() + backstop_seconds;
            retry_clamshell_sync(false);
          } else if (strcmp(iface, "org.freedesktop.login1.Manager") == 0 &&
                     strcmp(member, "PrepareForSleep") == 0 && blen >= 4) {
            uint32_t sleeping = 1;
            memcpy(&sleeping, body, 4);
            if (sleeping == 0) {
              backoff = 1;
              next_sync = mono_seconds() + backstop_seconds;
              retry_clamshell_sync(false);
            }
          } else if (strcmp(iface, "org.freedesktop.DBus") == 0 &&
                     strcmp(member, "NameOwnerChanged") == 0) {
            const char *nm = NULL, *oo = NULL, *no = NULL;
            uint32_t nmlen = 0, nolen = 0;
            if (db_read_str(body, blen, &bpos, &nm, &nmlen) &&
                db_read_str(body, blen, &bpos, &oo, NULL) &&
                db_read_str(body, blen, &bpos, &no, &nolen) &&
                strcmp(nm, "org.freedesktop.login1") == 0 && nolen > 0) {
              backoff = 1;
              if (reconnecting || (owner[0] != '\0' && strcmp(no, owner) != 0)) {
                reconnecting = false;
                next_sync = mono_seconds() + backstop_seconds;
                retry_clamshell_sync(false);
              }
              snprintf(owner, sizeof(owner), "%.*s", (int)nolen, no);
            }
          }
        }

        off += mlen;
      }
      if (off > 0) {
        rlen -= off;
        if (rlen > 0) memmove(rbuf, rbuf + off, rlen);
      }
    }

    close(dfd);
    if (!logind_running) break;

    reconnecting = true;
    sleep((unsigned int)backoff);
    backoff = backoff * 2 > 60 ? 60 : backoff * 2;
  }

  free(rbuf);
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

/* [OMARCHY-CUSTOM-KEEP: nvidia-hdmi-ghost-watchdog]
 * External HDMI/DRM ghost-disconnect watchdog + workspace fast-evacuator +
 * replug DRM/DPMS desync auto-healer.
 *
 * On hybrid NVIDIA laptops (e.g. ASUS TUF FX505DT, GTX 1650 + nvidia-open +
 * Aquamarine/Hyprland), sliding or pulling an HDMI cable slowly breaks TMDS
 * video and DDC I2C pins before Pin 19 (HPD) cleanly drops, leaving nvidia-drm
 * stuck reporting status=connected while the monitor is dark.
 *
 * Behavior to preserve across upstream Omarchy updates:
 * 1. Listen to NETLINK_KOBJECT_UEVENT (SUBSYSTEM=drm, ACTION=change) and poll
 *    the connector's EDID-matched I2C DDC bus (0x50, 16-byte match) every
 *    200ms ONLY while an external monitor is active or ghost-disabled (0
 *    wakeups on laptop-only, skipped when DPMS is off, no periodic DRM ioctls).
 * 2. On 2 consecutive DDC/sysfs misses (~80-280ms), IMMEDIATELY evacuate
 *    occupied workspaces from the dead monitor to the remaining active monitor
 *    BEFORE calling hl.monitor({ output = gone, disabled = true }), so windows
 *    return to monitor 1 without waiting on NVIDIA CRTC teardown / flip timeout.
 * 3. Persist ghost-disabled state in $XDG_RUNTIME_DIR/omarchy-ghost-<NAME>.
 * 4. On replug (2 consecutive valid EDID reads, debounced) or kernel DRM
 *    disconnect, reload Hyprland cleanly; if a plug bounce leaves sysfs
 *    enabled=disabled / dpms=Off while Hyprland & DDC show it active, pulse
 *    DPMS off->on automatically so the screen always lights up. */

#ifndef AF_NETLINK
#define AF_NETLINK 16
#endif
#ifndef NETLINK_KOBJECT_UEVENT
#define NETLINK_KOBJECT_UEVENT 15
#endif
#ifndef I2C_SLAVE
#define I2C_SLAVE 0x0703
#endif

struct nl_sockaddr_abi {
  uint16_t nl_family;
  uint16_t nl_pad;
  uint32_t nl_pid;
  uint32_t nl_groups;
};

struct drm_mode_get_connector_abi {
  uint64_t encoders_ptr;
  uint64_t modes_ptr;
  uint64_t props_ptr;
  uint64_t prop_values_ptr;
  uint32_t count_modes;
  uint32_t count_props;
  uint32_t count_encoders;
  uint32_t encoder_id;
  uint32_t connector_id;
  uint32_t connector_type;
  uint32_t connector_type_id;
  uint32_t connection; /* 1=connected, 2=disconnected, 3=unknown */
  uint32_t mm_width;
  uint32_t mm_height;
  uint32_t subpixel;
  uint32_t pad;
};

#define DRM_IOCTL_MODE_GETCONNECTOR_ABI \
  _IOWR('d', 0xA7, struct drm_mode_get_connector_abi)

typedef struct {
  bool in_use;
  char name[128];
  char card_path[64];
  char sys_conn[256];
  uint32_t conn_id;
  int i2c_bus;
  uint8_t edid_prefix[16];
  bool has_edid_prefix;
  int miss_count;
  int replug_hits;
  int dpms_desync_count;
  long long last_dpms_kick_ms;
  bool ghost_disabled;
  long long disabled_at_ms;
} ExtTrack;

static ExtTrack ext_tracks[MAX_MONITORS];
static long long hotplug_next_check_ms = 0;
static int hotplug_burst_left = 0;

static int drm_open_uevent_socket(void) {
  int fd = socket(AF_NETLINK, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK,
                  NETLINK_KOBJECT_UEVENT);
  if (fd < 0) return -1;
  struct nl_sockaddr_abi sa;
  memset(&sa, 0, sizeof(sa));
  sa.nl_family = AF_NETLINK;
  sa.nl_pid = (uint32_t)getpid();
  sa.nl_groups = 1; /* kernel uevents */
  if (bind(fd, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
    close(fd);
    return -1;
  }
  return fd;
}

static bool drm_drain_uevents(int fd) {
  bool saw_drm_change = false;
  char buf[4096];
  while (true) {
    ssize_t n = recv(fd, buf, sizeof(buf) - 1, 0);
    if (n <= 0) break;
    buf[n] = '\0';
    bool is_drm = false;
    bool is_change = false;
    ssize_t pos = 0;
    while (pos < n) {
      const char *part = buf + pos;
      size_t plen = strlen(part);
      if (strcmp(part, "SUBSYSTEM=drm") == 0) is_drm = true;
      else if (strcmp(part, "ACTION=change") == 0) is_change = true;
      pos += (ssize_t)plen + 1;
    }
    if (is_drm && is_change) saw_drm_change = true;
  }
  return saw_drm_change;
}

static bool find_sysfs_connector(const char *mon_name, char *card_path,
                                 size_t card_sz, char *sys_conn, size_t sys_sz,
                                 uint32_t *conn_id) {
  DIR *d = opendir("/sys/class/drm");
  if (!d) return false;

  bool found = false;
  struct dirent *ent;
  while ((ent = readdir(d)) != NULL) {
    if (strncmp(ent->d_name, "card", 4) != 0) continue;
    const char *dash = strchr(ent->d_name + 4, '-');
    if (!dash) continue;
    if (strcmp(dash + 1, mon_name) != 0) continue;

    size_t clen = (size_t)(dash - ent->d_name);
    if (clen >= 32) continue;
    char card_name[32];
    memcpy(card_name, ent->d_name, clen);
    card_name[clen] = '\0';

    snprintf(card_path, card_sz, "/dev/dri/%s", card_name);
    snprintf(sys_conn, sys_sz, "/sys/class/drm/%s", ent->d_name);

    char id_path[320], id_buf[64];
    snprintf(id_path, sizeof(id_path), "%s/connector_id", sys_conn);
    *conn_id = 0;
    if (read_small_file(id_path, id_buf, sizeof(id_buf))) {
      *conn_id = (uint32_t)strtoul(id_buf, NULL, 10);
    }
    found = true;
    break;
  }
  closedir(d);
  return found;
}

/* Returns 1 if valid EDID header read on /dev/i2c-<bus> addr 0x50,
 * 0 if wire NACK/IO failure/invalid header, -1 if indeterminate (EACCES/EBUSY). */
static int i2c_read_edid_prefix(int bus, uint8_t out[16]) {
  static const uint8_t edid_magic[8] = {0x00, 0xff, 0xff, 0xff,
                                        0xff, 0xff, 0xff, 0x00};
  if (bus < 0) return -1;

  char path[64];
  snprintf(path, sizeof(path), "/dev/i2c-%d", bus);
  int fd = open(path, O_RDWR | O_CLOEXEC);
  if (fd < 0) {
    return -1;
  }
  if (ioctl(fd, I2C_SLAVE, 0x50) < 0) {
    int err = errno;
    close(fd);
    return (err == EBUSY || err == EACCES || err == EPERM) ? -1 : 0;
  }

  uint8_t zero = 0;
  ssize_t w = write(fd, &zero, 1);
  if (w != 1) {
    int err = errno;
    close(fd);
    return (err == EBUSY || err == EACCES || err == EPERM) ? -1 : 0;
  }

  uint8_t buf[16];
  ssize_t r = read(fd, buf, sizeof(buf));
  int err = errno;
  close(fd);
  if (r != (ssize_t)sizeof(buf)) {
    return (r < 0 && (err == EBUSY || err == EACCES || err == EPERM)) ? -1 : 0;
  }
  if (memcmp(buf, edid_magic, sizeof(edid_magic)) != 0) return 0;
  if (out) memcpy(out, buf, sizeof(buf));
  return 1;
}

/* Returns DRM connection state (1=connected, 2=disconnected, 3=unknown),
 * or -1 on indeterminate/error. */
static int drm_probe_connector(const char *card_path, uint32_t conn_id) {
  if (!card_path[0] || conn_id == 0) return -1;
  int fd = open(card_path, O_RDONLY | O_CLOEXEC);
  if (fd < 0) return -1;

  struct drm_mode_get_connector_abi req;
  memset(&req, 0, sizeof(req));
  req.connector_id = conn_id;
  int rc = ioctl(fd, DRM_IOCTL_MODE_GETCONNECTOR_ABI, &req);
  close(fd);
  if (rc < 0) return -1;
  return (int)req.connection;
}

static bool read_sysfs_edid_prefix(const char *sys_conn, uint8_t out[16]) {
  static const uint8_t edid_magic[8] = {0x00, 0xff, 0xff, 0xff,
                                        0xff, 0xff, 0xff, 0x00};
  char path[320];
  snprintf(path, sizeof(path), "%s/edid", sys_conn);
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0) return false;
  uint8_t buf[16];
  ssize_t n = read(fd, buf, sizeof(buf));
  close(fd);
  if (n != (ssize_t)sizeof(buf)) return false;
  if (memcmp(buf, edid_magic, sizeof(edid_magic)) != 0) return false;
  memcpy(out, buf, sizeof(buf));
  return true;
}

static void bind_ddc_bus(ExtTrack *t) {
  if (!t->sys_conn[0]) return;
  uint8_t sys_edid[16];
  if (!read_sysfs_edid_prefix(t->sys_conn, sys_edid)) return;

  /* Direct ddc symlink (AMD/Intel drivers) */
  char ddc_link[320], target[320];
  snprintf(ddc_link, sizeof(ddc_link), "%s/ddc", t->sys_conn);
  ssize_t lr = readlink(ddc_link, target, sizeof(target) - 1);
  if (lr > 0) {
    target[lr] = '\0';
    const char *base = strrchr(target, '/');
    base = base ? base + 1 : target;
    if (strncmp(base, "i2c-", 4) == 0 && is_numeric(base + 4)) {
      int bus = atoi(base + 4);
      uint8_t i2c_edid[16];
      if (i2c_read_edid_prefix(bus, i2c_edid) == 1 &&
          memcmp(i2c_edid, sys_edid, sizeof(sys_edid)) == 0) {
        t->i2c_bus = bus;
        memcpy(t->edid_prefix, sys_edid, sizeof(sys_edid));
        t->has_edid_prefix = true;
        return;
      }
    }
  }

  /* Scan PCI device's i2c-* adapters (NVIDIA exposes i2c-* under cardN/device/) */
  char dev_dir[320];
  snprintf(dev_dir, sizeof(dev_dir), "%s/device/device", t->sys_conn);
  DIR *d = opendir(dev_dir);
  if (!d) return;
  struct dirent *ent;
  while ((ent = readdir(d)) != NULL) {
    if (strncmp(ent->d_name, "i2c-", 4) != 0 || !is_numeric(ent->d_name + 4))
      continue;
    int bus = atoi(ent->d_name + 4);
    uint8_t i2c_edid[16];
    if (i2c_read_edid_prefix(bus, i2c_edid) == 1 &&
        memcmp(i2c_edid, sys_edid, sizeof(sys_edid)) == 0) {
      t->i2c_bus = bus;
      memcpy(t->edid_prefix, sys_edid, sizeof(sys_edid));
      t->has_edid_prefix = true;
      break;
    }
  }
  closedir(d);
}

static ExtTrack *get_ext_track(const char *name) {
  int free_slot = -1;
  for (int i = 0; i < MAX_MONITORS; i++) {
    if (ext_tracks[i].in_use && strcmp(ext_tracks[i].name, name) == 0) {
      return &ext_tracks[i];
    }
    if (!ext_tracks[i].in_use && free_slot < 0) free_slot = i;
  }
  if (free_slot < 0) return NULL;
  ExtTrack *t = &ext_tracks[free_slot];
  memset(t, 0, sizeof(*t));
  t->in_use = true;
  t->i2c_bus = -1;
  snprintf(t->name, sizeof(t->name), "%.127s", name);
  return t;
}

static void hypr_eval_direct(const char *expr) {
  char cmd[1024];
  snprintf(cmd, sizeof(cmd), "eval %s", expr);
  char *resp = hypr_ipc_query(NULL, NULL, cmd);
  free(resp);
}

static void trigger_hypr_reload_if_unpaused(void) {
  if (run_cmd2("omarchy-hyprland-reload-guard", "paused") != 0) {
    run_cmd1("omarchy-restart-hyprctl");
  }
}

static void schedule_hotplug_burst(void) {
  hotplug_burst_left = 6;
  long long target = mono_ms() + 30;
  if (hotplug_next_check_ms == 0 || target < hotplug_next_check_ms) {
    hotplug_next_check_ms = target;
  }
}

static bool sysfs_connector_disconnected(const char *sys_conn) {
  if (!sys_conn[0]) return false;
  char path[320], buf[32];
  snprintf(path, sizeof(path), "%s/status", sys_conn);
  if (!read_small_file(path, buf, sizeof(buf))) return false;
  return strncmp(buf, "disconnected", 12) == 0;
}

static bool sysfs_connector_dark(const char *sys_conn) {
  if (!sys_conn[0]) return false;
  char path[320], buf[32];
  snprintf(path, sizeof(path), "%s/enabled", sys_conn);
  if (read_small_file(path, buf, sizeof(buf)) &&
      strncmp(buf, "disabled", 8) == 0) {
    return true;
  }
  snprintf(path, sizeof(path), "%s/dpms", sys_conn);
  if (read_small_file(path, buf, sizeof(buf)) &&
      strncmp(buf, "Off", 3) == 0) {
    return true;
  }
  return false;
}

static void ghost_marker_path(const char *name, char *out, size_t out_sz) {
  const char *rdir = getenv("XDG_RUNTIME_DIR");
  if (!rdir || !rdir[0]) rdir = "/tmp";
  snprintf(out, out_sz, "%s/omarchy-ghost-%s", rdir, name);
}

static void ghost_marker_save(const char *name, int i2c_bus) {
  char path[320];
  ghost_marker_path(name, path, sizeof(path));
  FILE *fp = fopen(path, "w");
  if (!fp) return;
  fprintf(fp, "%d\n", i2c_bus);
  fclose(fp);
}

static void ghost_marker_clear(const char *name) {
  char path[320];
  ghost_marker_path(name, path, sizeof(path));
  unlink(path);
}

static bool ghost_marker_load(const char *name, int *i2c_bus_out) {
  char path[320], buf[32];
  ghost_marker_path(name, path, sizeof(path));
  if (!read_small_file(path, buf, sizeof(buf))) return false;
  if (i2c_bus_out) *i2c_bus_out = atoi(buf);
  return true;
}

static void check_external_hotplug(void) {
  HyprMonitor mons[MAX_MONITORS];
  int nm = hypr_get_monitors(true, mons, MAX_MONITORS);
  if (nm < 0) return;

  bool seen[MAX_MONITORS];
  memset(seen, 0, sizeof(seen));
  bool need_fast = false;
  bool need_steady = false;
  bool need_reload = false;
  long long now = mono_ms();

  for (int i = 0; i < nm; i++) {
    const HyprMonitor *m = &mons[i];
    if (!m->name[0] || is_internal_prefix(m->name) ||
        strcmp(m->name, "FALLBACK") == 0 || !valid_connector(m->name)) {
      continue;
    }

    ExtTrack *t = get_ext_track(m->name);
    if (!t) continue;
    int tidx = (int)(t - ext_tracks);
    seen[tidx] = true;

    if (!t->sys_conn[0] || t->conn_id == 0) {
      find_sysfs_connector(t->name, t->card_path, sizeof(t->card_path),
                           t->sys_conn, sizeof(t->sys_conn), &t->conn_id);
    }

    if (!m->disabled) {
      if (t->ghost_disabled) {
        t->ghost_disabled = false;
        t->miss_count = 0;
        ghost_marker_clear(t->name);
      }

      /* Never probe DDC as disconnect while display is sleeping (DPMS off). */
      if (!m->dpmsStatus) {
        t->miss_count = 0;
        need_steady = true;
        continue;
      }

      if (!t->has_edid_prefix) bind_ddc_bus(t);
      if (t->has_edid_prefix || t->conn_id > 0) need_steady = true;

      /* Avoid calling DRM_IOCTL_MODE_GETCONNECTOR periodically when DDC is
       * bound: nvidia-modeset takes the DRM modeset lock and can stall on a
       * half-unplugged HDMI cable (triggering Flip event timeout on head 0).
       * Use lock-free sysfs status + fast I2C 0x50 EDID probe instead. */
      if (sysfs_connector_disconnected(t->sys_conn)) {
        t->miss_count += 2;
        t->dpms_desync_count = 0;
      } else if (t->has_edid_prefix) {
        uint8_t edid_now[16];
        int ddc = i2c_read_edid_prefix(t->i2c_bus, edid_now);
        if (ddc == 1 && memcmp(edid_now, t->edid_prefix, sizeof(edid_now)) != 0) {
          ddc = 0;
        }
        if (ddc == 1) {
          t->miss_count = 0;
          /* Heal kernel DRM desync where Hyprland believes the output is on
           * (disabled=false, dpmsStatus=true) and DDC responds, but a replug
           * modeset bounce left sysfs enabled=disabled / dpms=Off. */
          if (sysfs_connector_dark(t->sys_conn)) {
            t->dpms_desync_count++;
            if (t->dpms_desync_count >= 2 &&
                now - t->last_dpms_kick_ms >= 2000) {
              char e_off[256], e_on[256];
              snprintf(e_off, sizeof(e_off),
                       "hl.dispatch(hl.dsp.dpms({ state = \"off\", monitor = \"%s\" }))",
                       t->name);
              snprintf(e_on, sizeof(e_on),
                       "hl.dispatch(hl.dsp.dpms({ state = \"on\", monitor = \"%s\" }))",
                       t->name);
              hypr_eval_direct(e_off);
              usleep(150000);
              hypr_eval_direct(e_on);
              t->last_dpms_kick_ms = mono_ms();
              t->dpms_desync_count = 0;
            } else {
              need_fast = true;
            }
          } else {
            t->dpms_desync_count = 0;
          }
        } else if (ddc == 0) {
          t->miss_count++;
          t->dpms_desync_count = 0;
        }
      } else if (hotplug_burst_left > 0) {
        if (drm_probe_connector(t->card_path, t->conn_id) == 2) {
          t->miss_count += 2;
        }
      }

      if (t->miss_count >= 2) {
        if (m->mirrorOf[0] && strcmp(m->mirrorOf, "none") != 0) {
          char mf[640];
          toggle_flag_path("internal-monitor-mirror", mf, sizeof(mf));
          unlink(mf);
        }
        /* Evacuate occupied workspaces to an active fallback monitor BEFORE
         * disabling the dead HDMI output so windows reach monitor 1 instantly
         * without blocking behind NVIDIA CRTC teardown / flip timeout. */
        char expr[896];
        snprintf(expr, sizeof(expr),
                 "do local g=\"%s\" local tgt=nil "
                 "for _,m in ipairs(hl.get_monitors()) do "
                 "if not m.disabled and not m.is_mirror and m.name~=g then tgt=m.name break end end "
                 "if tgt then for _,w in ipairs(hl.get_workspaces()) do "
                 "if w.monitor and w.monitor.name==g and (w.windows or 0)>0 then "
                 "hl.dispatch(hl.dsp.workspace.move({workspace=tostring(w.id),monitor=tgt})) end end end "
                 "hl.monitor({output=g,disabled=true}) end",
                 t->name);
        hypr_eval_direct(expr);
        t->ghost_disabled = true;
        t->disabled_at_ms = now;
        t->miss_count = 0;
        t->replug_hits = 0;
        t->dpms_desync_count = 0;
        ghost_marker_save(t->name, t->i2c_bus);
        retry_clamshell_sync(true);
        sync_logind_watch();
        need_steady = true;
      } else if (t->miss_count > 0) {
        need_fast = true;
      }
    } else {
      if (!t->ghost_disabled) {
        int saved_bus = -1;
        if (ghost_marker_load(t->name, &saved_bus)) {
          t->ghost_disabled = true;
          t->i2c_bus = saved_bus;
          t->disabled_at_ms = 0;
          t->replug_hits = 0;
        }
      }
      if (t->ghost_disabled) {
        need_steady = true;
        if (sysfs_connector_disconnected(t->sys_conn)) {
          /* Kernel DRM finally registered disconnect; clear runtime disable rule. */
          t->ghost_disabled = false;
          t->has_edid_prefix = false;
          t->miss_count = 0;
          t->replug_hits = 0;
          ghost_marker_clear(t->name);
          need_reload = true;
        } else if (now - t->disabled_at_ms >= 350 && t->i2c_bus >= 0) {
          int ddc = i2c_read_edid_prefix(t->i2c_bus, NULL);
          if (ddc == 1) {
            /* Require 2 consecutive valid EDID reads (~100ms apart) so the plug
             * is firmly seated before Hyprland modesets the monitor. */
            t->replug_hits++;
            if (t->replug_hits >= 2) {
              t->ghost_disabled = false;
              t->has_edid_prefix = false;
              t->miss_count = 0;
              t->replug_hits = 0;
              ghost_marker_clear(t->name);
              need_reload = true;
            } else {
              need_fast = true;
            }
          } else if (ddc == 0) {
            t->replug_hits = 0;
          }
        }
      }
    }
  }

  for (int i = 0; i < MAX_MONITORS; i++) {
    if (!ext_tracks[i].in_use || seen[i]) continue;
    if (ext_tracks[i].ghost_disabled) {
      /* Output was removed cleanly by Hyprland; clear runtime disabled rule. */
      ghost_marker_clear(ext_tracks[i].name);
      need_reload = true;
    }
    ext_tracks[i].ghost_disabled = false;
    ext_tracks[i].has_edid_prefix = false;
    ext_tracks[i].miss_count = 0;
    ext_tracks[i].replug_hits = 0;
    ext_tracks[i].dpms_desync_count = 0;
    ext_tracks[i].i2c_bus = -1;
    ext_tracks[i].sys_conn[0] = '\0';
    ext_tracks[i].card_path[0] = '\0';
    ext_tracks[i].conn_id = 0;
  }

  if (need_reload) {
    trigger_hypr_reload_if_unpaused();
    hotplug_burst_left = 6;
    need_fast = true;
  }

  if (need_fast) {
    hotplug_next_check_ms = now + 80;
  } else if (hotplug_burst_left > 0) {
    hotplug_burst_left--;
    hotplug_next_check_ms = now + 120;
  } else if (need_steady) {
    hotplug_next_check_ms = now + 200;
  } else {
    hotplug_next_check_ms = 0;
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
    schedule_hotplug_burst();
  } else if (strncmp(event, "configreloaded>>", 16) == 0) {
    recover_modeless();
    if (logind_watch_recheck) sync_logind_watch();
    schedule_hotplug_burst();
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

  int uevent_fd = drm_open_uevent_socket();

  retry_clamshell_sync(true);
  sync_logind_watch();
  recover_modeless();
  check_external_hotplug();

  char rbuf[4096];
  size_t rlen = 0;

  while (running) {
    reap_non_logind_children();

    int timeout_ms = -1;
    if (logind_watch_recheck) {
      time_t now_s = mono_seconds();
      long remaining = (long)(logind_recheck_at - now_s);
      if (remaining <= 0) {
        logind_recheck_at = now_s + backstop_seconds;
        sync_logind_watch();
        continue;
      }
      timeout_ms = (int)(remaining * 1000);
    }

    if (hotplug_next_check_ms > 0) {
      long long now_m = mono_ms();
      long long rem = hotplug_next_check_ms - now_m;
      if (rem <= 0) {
        check_external_hotplug();
        continue;
      }
      if (timeout_ms < 0 || rem < timeout_ms) timeout_ms = (int)rem;
    }

    struct pollfd pfs[2];
    nfds_t nfds = 1;
    pfs[0].fd = sock;
    pfs[0].events = POLLIN;
    pfs[0].revents = 0;
    if (uevent_fd >= 0) {
      pfs[1].fd = uevent_fd;
      pfs[1].events = POLLIN;
      pfs[1].revents = 0;
      nfds = 2;
    }

    int pr = poll(pfs, nfds, timeout_ms);
    if (pr < 0) {
      if (errno == EINTR) continue;
      break;
    }
    if (pr == 0) {
      if (logind_watch_recheck && mono_seconds() >= logind_recheck_at) {
        logind_recheck_at = mono_seconds() + backstop_seconds;
        sync_logind_watch();
      }
      if (hotplug_next_check_ms > 0 && mono_ms() >= hotplug_next_check_ms) {
        check_external_hotplug();
      }
      continue;
    }

    if (nfds == 2 && (pfs[1].revents & POLLIN)) {
      if (drm_drain_uevents(uevent_fd)) {
        schedule_hotplug_burst();
      }
    }

    if (pfs[0].revents & (POLLIN | POLLHUP | POLLERR)) {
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
  }

  if (uevent_fd >= 0) close(uevent_fd);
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
