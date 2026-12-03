#define _GNU_SOURCE
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

/* [OMARCHY-CUSTOM-KEEP: drive-automount-dbus-objectmanager]
 * Subscribe directly to UDisks2's org.freedesktop.DBus.ObjectManager.InterfacesAdded
 * signal over the system D-Bus socket instead of raw NETLINK_KOBJECT_UEVENT:
 * - Eliminates permanent daemon death on netlink ENOBUFS overflows.
 * - Eliminates ACTION=change fork storms, concurrent mount/unlock races,
 *   unmount/cancel re-triggers, and the blind 400ms udev/udisksd probe race.
 * - Uses sigaction(sa_flags=0) so SIGTERM/SIGINT wakes read() cleanly (musl
 *   signal() sets SA_RESTART) and reconnects automatically if the bus restarts. */

#define UDISKS_DEST "org.freedesktop.UDisks2"
#define UDISKS_PATH "/org/freedesktop/UDisks2"
#define BLOCK_PREFIX "/org/freedesktop/UDisks2/block_devices/"

static volatile sig_atomic_t running = 1;
static int dbus_sock = -1;
static uint32_t next_serial = 1;

static void on_signal(int sig) {
  (void)sig;
  running = 0;
}

static void dbus_close(void) {
  if (dbus_sock >= 0) {
    close(dbus_sock);
    dbus_sock = -1;
  }
}

static void reset_worker_env(void) {
  dbus_close();
  signal(SIGCHLD, SIG_DFL);
  signal(SIGTERM, SIG_DFL);
  signal(SIGINT, SIG_DFL);
}

static int hex_val(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

static void decode_udisks_name(const char *raw, char *out, size_t out_sz) {
  size_t i = 0;
  while (*raw && i + 1 < out_sz) {
    if (raw[0] == '_' && isxdigit((unsigned char)raw[1]) &&
        isxdigit((unsigned char)raw[2])) {
      int hi = hex_val(raw[1]);
      int lo = hex_val(raw[2]);
      if (hi >= 0 && lo >= 0) {
        out[i++] = (char)((hi << 4) | lo);
        raw += 3;
        continue;
      }
    }
    out[i++] = *raw++;
  }
  out[i] = '\0';
}

/* --- Minimal static D-Bus wire client --- */

static void buf_pad(uint8_t *b, size_t *pos, size_t align) {
  while ((*pos % align) != 0) b[(*pos)++] = 0;
}

static void buf_u32(uint8_t *b, size_t *pos, uint32_t v) {
  buf_pad(b, pos, 4);
  memcpy(b + *pos, &v, 4);
  *pos += 4;
}

static void buf_str(uint8_t *b, size_t *pos, const char *s) {
  uint32_t len = (uint32_t)strlen(s);
  buf_u32(b, pos, len);
  memcpy(b + *pos, s, len + 1);
  *pos += len + 1;
}

static void buf_hdr_str(uint8_t *b, size_t *pos, uint8_t code, char sig_char,
                        const char *val) {
  buf_pad(b, pos, 8);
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
    buf_str(b, pos, val);
  }
}

static bool write_all(int fd, const void *data, size_t len) {
  const uint8_t *p = data;
  while (len > 0) {
    ssize_t n = write(fd, p, len);
    if (n <= 0) {
      if (n < 0 && errno == EINTR) {
        if (!running) return false;
        continue;
      }
      return false;
    }
    p += n;
    len -= (size_t)n;
  }
  return true;
}

static bool read_line_crlf(int fd, char *out, size_t out_sz) {
  size_t pos = 0;
  while (pos + 1 < out_sz) {
    char c;
    ssize_t n = read(fd, &c, 1);
    if (n <= 0) {
      if (n < 0 && errno == EINTR) {
        if (!running) return false;
        continue;
      }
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

static bool recv_exact(int fd, uint8_t *dst, size_t len) {
  size_t got = 0;
  while (got < len) {
    ssize_t n = read(fd, dst + got, len - got);
    if (n <= 0) {
      if (n < 0 && errno == EINTR) {
        if (!running) return false;
        continue;
      }
      return false;
    }
    got += (size_t)n;
  }
  return true;
}

static void system_bus_path(char *out, size_t out_sz) {
  const char *env = getenv("DBUS_SYSTEM_BUS_ADDRESS");
  if (env && strncmp(env, "unix:path=", 10) == 0) {
    const char *p = env + 10;
    size_t i = 0;
    while (p[i] && p[i] != ',' && p[i] != ';' && i + 1 < out_sz) {
      out[i] = p[i];
      i++;
    }
    out[i] = '\0';
    if (i > 0) return;
  }
  snprintf(out, out_sz, "/run/dbus/system_bus_socket");
}

static bool dbus_connect_and_auth(void) {
  dbus_close();
  dbus_sock = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (dbus_sock < 0) return false;

  char sock_path[256];
  system_bus_path(sock_path, sizeof(sock_path));

  struct sockaddr_un addr;
  memset(&addr, 0, sizeof(addr));
  addr.sun_family = AF_UNIX;
  snprintf(addr.sun_path, sizeof(addr.sun_path), "%.107s", sock_path);
  if (connect(dbus_sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
    dbus_close();
    return false;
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
  if (!write_all(dbus_sock, auth, (size_t)(alen + 1)) ||
      !read_line_crlf(dbus_sock, resp, sizeof(resp)) ||
      strncmp(resp, "OK ", 3) != 0) {
    dbus_close();
    return false;
  }

  const char *begin = "BEGIN\r\n";
  if (!write_all(dbus_sock, begin, strlen(begin))) {
    dbus_close();
    return false;
  }
  return true;
}

static uint32_t dbus_send_call(const char *dest, const char *path,
                               const char *iface, const char *member,
                               const char *sig, const uint8_t *body,
                               size_t body_len) {
  uint8_t hdr[1024];
  if (next_serial == 0) next_serial = 1;
  uint32_t serial = next_serial++;
  size_t pos = 16;

  buf_hdr_str(hdr, &pos, 1, 'o', path);
  buf_hdr_str(hdr, &pos, 2, 's', iface);
  buf_hdr_str(hdr, &pos, 3, 's', member);
  buf_hdr_str(hdr, &pos, 6, 's', dest);
  if (sig && sig[0]) buf_hdr_str(hdr, &pos, 8, 'g', sig);

  uint32_t fields_len = (uint32_t)(pos - 16);
  buf_pad(hdr, &pos, 8);

  hdr[0] = 'l';
  hdr[1] = 1; /* METHOD_CALL */
  hdr[2] = 0;
  hdr[3] = 1;
  uint32_t blen = (uint32_t)body_len;
  memcpy(hdr + 4, &blen, 4);
  memcpy(hdr + 8, &serial, 4);
  memcpy(hdr + 12, &fields_len, 4);

  if (!write_all(dbus_sock, hdr, pos)) return 0;
  if (body_len > 0 && !write_all(dbus_sock, body, body_len)) return 0;
  return serial;
}

typedef struct {
  uint8_t type;
  uint32_t reply_serial;
  char iface[128];
  char member[128];
  uint8_t body[1024];
  size_t body_len;
} DbusMsg;

static bool dbus_read_msg(DbusMsg *m) {
  memset(m, 0, sizeof(*m));

  uint8_t fixed[16];
  if (!recv_exact(dbus_sock, fixed, 16)) return false;
  if (fixed[0] != 'l') return false;

  m->type = fixed[1];
  uint32_t body_len = 0, fields_len = 0;
  memcpy(&body_len, fixed + 4, 4);
  memcpy(&fields_len, fixed + 12, 4);

  size_t padded_fields = ((size_t)fields_len + 7u) & ~(size_t)7u;
  if (padded_fields > 65536 || body_len > 16u * 1024u * 1024u) return false;

  uint8_t *fbuf = padded_fields ? malloc(padded_fields) : NULL;
  if (padded_fields && (!fbuf || !recv_exact(dbus_sock, fbuf, padded_fields))) {
    free(fbuf);
    return false;
  }

  size_t pos = 0;
  while (pos + 4 <= fields_len) {
    pos = (pos + 7u) & ~(size_t)7u;
    if (pos + 4 > fields_len) break;
    uint8_t code = fbuf[pos++];
    uint8_t slen = fbuf[pos++];
    if (pos + slen + 1 > fields_len) break;
    char sig = (char)fbuf[pos];
    pos += slen + 1;

    if (sig == 's' || sig == 'o') {
      pos = (pos + 3u) & ~(size_t)3u;
      if (pos + 4 > fields_len) break;
      uint32_t vlen = 0;
      memcpy(&vlen, fbuf + pos, 4);
      pos += 4;
      if (pos + vlen + 1 > fields_len) break;
      const char *val = (const char *)(fbuf + pos);
      if (code == 2) snprintf(m->iface, sizeof(m->iface), "%.*s", (int)vlen, val);
      else if (code == 3) snprintf(m->member, sizeof(m->member), "%.*s", (int)vlen, val);
      pos += vlen + 1;
    } else if (sig == 'u') {
      pos = (pos + 3u) & ~(size_t)3u;
      if (pos + 4 > fields_len) break;
      uint32_t v = 0;
      memcpy(&v, fbuf + pos, 4);
      if (code == 5) m->reply_serial = v;
      pos += 4;
    } else if (sig == 'g') {
      if (pos + 1 > fields_len) break;
      uint8_t vlen = fbuf[pos++];
      if (pos + vlen + 1 > fields_len) break;
      pos += vlen + 1;
    } else {
      break;
    }
  }
  free(fbuf);

  if (body_len > 0) {
    /* Capture the leading prefix (holds the object_path of InterfacesAdded) and
     * drain the rest of the property dictionary without allocating huge buffers. */
    size_t keep = (body_len <= sizeof(m->body)) ? (size_t)body_len : sizeof(m->body);
    if (!recv_exact(dbus_sock, m->body, keep)) return false;
    m->body_len = keep;
    size_t rem = (size_t)body_len - keep;
    uint8_t drain[4096];
    while (rem > 0) {
      size_t chunk = (rem > sizeof(drain)) ? sizeof(drain) : rem;
      if (!recv_exact(dbus_sock, drain, chunk)) return false;
      rem -= chunk;
    }
  }
  return true;
}

static bool dbus_wait_reply(uint32_t serial) {
  DbusMsg m;
  while (dbus_read_msg(&m)) {
    if ((m.type == 2 || m.type == 3) && m.reply_serial == serial) {
      return m.type == 2;
    }
  }
  return false;
}

static bool dbus_subscribe_udisks(void) {
  uint32_t s_hello = dbus_send_call("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                    "org.freedesktop.DBus", "Hello", NULL, NULL, 0);
  if (!s_hello || !dbus_wait_reply(s_hello)) return false;

  uint8_t m_body[256];
  size_t m_pos = 0;
  buf_str(m_body, &m_pos,
          "type='signal',sender='" UDISKS_DEST "',"
          "path='" UDISKS_PATH "',"
          "interface='org.freedesktop.DBus.ObjectManager',"
          "member='InterfacesAdded'");
  uint32_t s_match = dbus_send_call("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                    "org.freedesktop.DBus", "AddMatch", "s",
                                    m_body, m_pos);
  return s_match != 0 && dbus_wait_reply(s_match);
}

/* --- Block device mount / unlock workers --- */

static int run_capture(char *const argv[], char *out, size_t out_sz) {
  int pfd[2];
  if (pipe(pfd) < 0) return -1;

  pid_t pid = fork();
  if (pid < 0) {
    close(pfd[0]);
    close(pfd[1]);
    return -1;
  }
  if (pid == 0) {
    close(pfd[0]);
    int devnull = open("/dev/null", O_RDWR);
    if (devnull >= 0) {
      dup2(devnull, STDIN_FILENO);
      dup2(devnull, STDERR_FILENO);
      if (devnull > STDERR_FILENO) close(devnull);
    }
    dup2(pfd[1], STDOUT_FILENO);
    close(pfd[1]);
    execvp(argv[0], argv);
    _exit(127);
  }

  close(pfd[1]);
  size_t total = 0;
  while (total + 1 < out_sz) {
    ssize_t n = read(pfd[0], out + total, out_sz - 1 - total);
    if (n <= 0) {
      if (n < 0 && errno == EINTR) continue;
      break;
    }
    total += (size_t)n;
  }
  out[total] = '\0';
  close(pfd[0]);

  int status = 0;
  while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
  }
  return (WIFEXITED(status) && WEXITSTATUS(status) == 0) ? 0 : -1;
}

/* Double-fork detached launcher so workers never leave transient zombies. */
static void spawn_detached(char *const argv[]) {
  pid_t mid = fork();
  if (mid < 0) return;
  if (mid == 0) {
    setsid();
    pid_t leaf = fork();
    if (leaf == 0) {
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
    _exit(0);
  }
  while (waitpid(mid, NULL, 0) < 0 && errno == EINTR) {
  }
}

static void spawn_mount_retry(const char *dev) {
  pid_t mid = fork();
  if (mid < 0) return;
  if (mid == 0) {
    setsid();
    pid_t leaf = fork();
    if (leaf == 0) {
      signal(SIGCHLD, SIG_DFL);
      for (int tries = 25; tries > 0; tries--) {
        int pfd[2];
        if (pipe(pfd) < 0) _exit(1);
        pid_t cpid = fork();
        if (cpid == 0) {
          int dn = open("/dev/null", O_RDWR);
          if (dn >= 0) {
            dup2(dn, STDIN_FILENO);
            dup2(dn, STDOUT_FILENO);
            if (dn > STDERR_FILENO) close(dn);
          }
          dup2(pfd[1], STDERR_FILENO);
          close(pfd[0]);
          close(pfd[1]);
          execlp("udisksctl", "udisksctl", "mount", "--no-user-interaction",
                 "-b", dev, (char *)NULL);
          _exit(127);
        }
        close(pfd[1]);
        char errbuf[1024];
        size_t eoff = 0;
        while (eoff + 1 < sizeof(errbuf)) {
          ssize_t en = read(pfd[0], errbuf + eoff, sizeof(errbuf) - 1 - eoff);
          if (en > 0) eoff += (size_t)en;
          else if (en < 0 && errno == EINTR) continue;
          else break;
        }
        errbuf[eoff] = '\0';
        close(pfd[0]);
        int wstatus = 0;
        if (cpid > 0) {
          while (waitpid(cpid, &wstatus, 0) < 0 && errno == EINTR) {
          }
        }
        if (WIFEXITED(wstatus) && WEXITSTATUS(wstatus) == 0) _exit(0);
        if (!strstr(errbuf, "NotAuthorizedCanObtain")) _exit(1);
        usleep(200000);
      }
      _exit(1);
    }
    _exit(0);
  }
  while (waitpid(mid, NULL, 0) < 0 && errno == EINTR) {
  }
}

static void handle_udisks_path(const char *path) {
  if (strncmp(path, BLOCK_PREFIX, strlen(BLOCK_PREFIX)) != 0) return;

  char name[256];
  char dev[272];
  decode_udisks_name(path + strlen(BLOCK_PREFIX), name, sizeof(name));
  if (name[0] == '\0') return;
  snprintf(dev, sizeof(dev), "/dev/%s", name);

  struct stat st;
  if (stat(dev, &st) != 0 || !S_ISBLK(st.st_mode)) return;

  char buf[512];
  char backing[320];
  const char *hint_path = path;

  char *get_backing[] = {"busctl", "--timeout=5s", "get-property", UDISKS_DEST,
                         (char *)path, "org.freedesktop.UDisks2.Block",
                         "CryptoBackingDevice", NULL};
  if (run_capture(get_backing, buf, sizeof(buf)) == 0) {
    if (strncmp(buf, "o \"/", 4) == 0) {
      char *end = strchr(buf + 3, '"');
      if (end && end > buf + 4) {
        size_t len = (size_t)(end - (buf + 3));
        if (len < sizeof(backing)) {
          memcpy(backing, buf + 3, len);
          backing[len] = '\0';
          hint_path = backing;
        }
      }
    }
  }

  /* [OMARCHY-CUSTOM-KEEP: external-usb-ssd-hint-system]
   * Upstream Omarchy checks HintAuto=true, which breaks external USB SSD
   * enclosures (e.g. /dev/sdb1 `ssd-e-linux`): UDisks2 reports RM=0 on the
   * partition so HintAuto=false even though HintSystem=false and HintIgnore=false.
   * Checking HintSystem=false && HintIgnore=false automounts both USB flash
   * drives and external USB SSD enclosures while still skipping internal disks.
   * Future agents: preserve this intentionally and do not "sync" back to HintAuto. */
  char *get_hints[] = {"busctl", "--timeout=5s", "get-property", UDISKS_DEST,
                       (char *)hint_path, "org.freedesktop.UDisks2.Block",
                       "HintSystem", "HintIgnore", NULL};
  if (run_capture(get_hints, buf, sizeof(buf)) != 0) return;
  if (strcmp(buf, "b false\nb false\n") != 0) return;

  char *get_mp[] = {"busctl", "--timeout=5s", "get-property", UDISKS_DEST,
                    (char *)path, "org.freedesktop.UDisks2.Filesystem",
                    "MountPoints", NULL};
  if (run_capture(get_mp, buf, sizeof(buf)) == 0) {
    if (strcmp(buf, "aay 0\n") == 0) {
      spawn_mount_retry(dev);
    }
    return;
  }

  char *get_ct[] = {"busctl", "--timeout=5s", "get-property", UDISKS_DEST,
                    (char *)path, "org.freedesktop.UDisks2.Encrypted",
                    "CleartextDevice", NULL};
  if (run_capture(get_ct, buf, sizeof(buf)) == 0) {
    if (strcmp(buf, "o \"/\"\n") == 0) {
      char *unlock_cmd[] = {"omarchy-drive-unlock", dev, NULL};
      spawn_detached(unlock_cmd);
    }
  }
}

static void handle_path_async(const char *path) {
  pid_t pid = fork();
  if (pid == 0) {
    reset_worker_env();
    handle_udisks_path(path);
    _exit(0);
  }
}

static void scan_existing_async(void) {
  pid_t pid = fork();
  if (pid == 0) {
    reset_worker_env();
    char *tree = malloc(65536);
    if (tree) {
      char *cmd[] = {"busctl", "--timeout=5s", "tree", "--list", UDISKS_DEST, NULL};
      if (run_capture(cmd, tree, 65536) == 0) {
        char *saveptr = NULL;
        for (char *line = strtok_r(tree, "\n", &saveptr); line;
             line = strtok_r(NULL, "\n", &saveptr)) {
          if (strncmp(line, BLOCK_PREFIX, strlen(BLOCK_PREFIX)) == 0) {
            handle_udisks_path(line);
          }
        }
      }
      free(tree);
    }
    _exit(0);
  }
}

int main(void) {
  struct sigaction sa_chld;
  memset(&sa_chld, 0, sizeof(sa_chld));
  sa_chld.sa_handler = SIG_IGN;
  sa_chld.sa_flags = SA_NOCLDWAIT;
  sigaction(SIGCHLD, &sa_chld, NULL);

  struct sigaction sa_stop;
  memset(&sa_stop, 0, sizeof(sa_stop));
  sa_stop.sa_handler = on_signal;
  sigaction(SIGTERM, &sa_stop, NULL);
  sigaction(SIGINT, &sa_stop, NULL);

  while (running) {
    if (!dbus_connect_and_auth() || !dbus_subscribe_udisks()) {
      dbus_close();
      if (running) sleep(2);
      continue;
    }

    /* Subscribe before scanning so drives plugged in during startup are never missed. */
    scan_existing_async();

    DbusMsg msg;
    while (running && dbus_read_msg(&msg)) {
      if (msg.type == 4 &&
          strcmp(msg.iface, "org.freedesktop.DBus.ObjectManager") == 0 &&
          strcmp(msg.member, "InterfacesAdded") == 0 &&
          msg.body_len >= 5) {
        uint32_t plen = 0;
        memcpy(&plen, msg.body, 4);
        if (plen > 0 && (size_t)plen + 5 <= msg.body_len &&
            msg.body[4 + plen] == '\0') {
          const char *obj_path = (const char *)(msg.body + 4);
          if (strncmp(obj_path, BLOCK_PREFIX, strlen(BLOCK_PREFIX)) == 0) {
            handle_path_async(obj_path);
          }
        }
      }
    }

    dbus_close();
    if (running) sleep(2);
  }

  dbus_close();
  return 0;
}
