#include "common.h"
#include <stdint.h>

/*
 * Lightweight static D-Bus client for omarchy-system-sleep-monitor.
 * Replaces systemd-inhibit + bash + dbus-monitor (~12 MB across 3 processes)
 * with a single static binary (~80 KB RSS, 0% CPU) talking directly to
 * /run/dbus/system_bus_socket.
 */

static int dbus_sock = -1;
static int inhibit_fd = -1;
static uint32_t next_serial = 1;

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
      if (n < 0 && errno == EINTR) continue;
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

static bool dbus_connect_and_auth(void) {
  dbus_sock = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (dbus_sock < 0) return false;

  struct sockaddr_un addr;
  memset(&addr, 0, sizeof(addr));
  addr.sun_family = AF_UNIX;
  snprintf(addr.sun_path, sizeof(addr.sun_path), "/run/dbus/system_bus_socket");
  if (connect(dbus_sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
    close(dbus_sock);
    dbus_sock = -1;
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
    close(dbus_sock);
    dbus_sock = -1;
    return false;
  }

  const char *neg = "NEGOTIATE_UNIX_FD\r\n";
  if (!write_all(dbus_sock, neg, strlen(neg)) ||
      !read_line_crlf(dbus_sock, resp, sizeof(resp)) ||
      strncmp(resp, "AGREE_UNIX_FD", 13) != 0) {
    close(dbus_sock);
    dbus_sock = -1;
    return false;
  }

  const char *begin = "BEGIN\r\n";
  if (!write_all(dbus_sock, begin, strlen(begin))) {
    close(dbus_sock);
    dbus_sock = -1;
    return false;
  }
  return true;
}

static uint32_t dbus_send_call(const char *dest, const char *path,
                               const char *iface, const char *member,
                               const char *sig, const uint8_t *body,
                               size_t body_len) {
  uint8_t hdr[1024];
  uint32_t serial = next_serial++;
  size_t pos = 16; /* leave 16 bytes for fixed header + array len */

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
  uint8_t body[2048];
  size_t body_len;
  int received_fd;
} DbusMsg;

static bool recv_exact(int fd, uint8_t *dst, size_t len, int *out_fd) {
  size_t got = 0;
  while (got < len) {
    struct iovec iov = {.iov_base = dst + got, .iov_len = len - got};
    union {
      struct cmsghdr align;
      char buf[CMSG_SPACE(sizeof(int) * 4)];
    } cbuf;
    struct msghdr msg;
    memset(&msg, 0, sizeof(msg));
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    msg.msg_control = cbuf.buf;
    msg.msg_controllen = sizeof(cbuf.buf);

    ssize_t n = recvmsg(fd, &msg, MSG_CMSG_CLOEXEC);
    if (n <= 0) {
      if (n < 0 && errno == EINTR) continue;
      return false;
    }
    for (struct cmsghdr *cm = CMSG_FIRSTHDR(&msg); cm; cm = CMSG_NXTHDR(&msg, cm)) {
      if (cm->cmsg_level == SOL_SOCKET && cm->cmsg_type == SCM_RIGHTS) {
        size_t nfds = (cm->cmsg_len - CMSG_LEN(0)) / sizeof(int);
        int *fds = (int *)CMSG_DATA(cm);
        for (size_t i = 0; i < nfds; i++) {
          if (out_fd && *out_fd < 0) *out_fd = fds[i];
          else close(fds[i]);
        }
      }
    }
    got += (size_t)n;
  }
  return true;
}

static bool dbus_read_msg(DbusMsg *m) {
  memset(m, 0, sizeof(*m));
  m->received_fd = -1;

  uint8_t fixed[16];
  if (!recv_exact(dbus_sock, fixed, 16, &m->received_fd)) return false;
  if (fixed[0] != 'l') return false; /* system bus on x86_64 is little-endian */

  m->type = fixed[1];
  uint32_t body_len = 0, fields_len = 0;
  memcpy(&body_len, fixed + 4, 4);
  memcpy(&fields_len, fixed + 12, 4);

  size_t padded_fields = ((size_t)fields_len + 7u) & ~(size_t)7u;
  if (padded_fields > 65536 || body_len > 65536) return false;

  uint8_t *fbuf = padded_fields ? malloc(padded_fields) : NULL;
  if (padded_fields && (!fbuf || !recv_exact(dbus_sock, fbuf, padded_fields, &m->received_fd))) {
    free(fbuf);
    return false;
  }

  /* Parse header fields */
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
    if (body_len <= sizeof(m->body)) {
      if (!recv_exact(dbus_sock, m->body, body_len, &m->received_fd)) return false;
      m->body_len = body_len;
    } else {
      uint8_t drain[512];
      size_t rem = body_len;
      while (rem > 0) {
        size_t chunk = rem > sizeof(drain) ? sizeof(drain) : rem;
        if (!recv_exact(dbus_sock, drain, chunk, &m->received_fd)) return false;
        rem -= chunk;
      }
      m->body_len = 0;
    }
  }
  return true;
}

static bool dbus_wait_reply(uint32_t serial, int *out_fd) {
  DbusMsg m;
  while (dbus_read_msg(&m)) {
    if ((m.type == 2 || m.type == 3) && m.reply_serial == serial) {
      if (m.type == 2) {
        if (out_fd) *out_fd = m.received_fd;
        else if (m.received_fd >= 0) close(m.received_fd);
        return true;
      }
      if (m.received_fd >= 0) close(m.received_fd);
      return false;
    }
    if (m.received_fd >= 0) close(m.received_fd);
  }
  return false;
}

static void run_sleep_lock(void) {
  /* [OMARCHY-CUSTOM-KEEP: sleep-lock-preserve-stderr] Use run_cmd_status() instead
   * of run_cmd_capture() so omarchy-system-sleep-lock's English stderr diagnostic
   * ("suspending without a secure lock (...)") reaches the systemd journal. */
  char *argv[] = {"omarchy-system-sleep-lock", NULL};
  run_cmd_status(argv);
}

int main(int argc, char **argv) {
  if (argc >= 2 && strcmp(argv[1], "--consume") == 0) {
    char line[512];
    while (fgets(line, sizeof(line), stdin)) {
      if (strstr(line, "boolean true")) {
        run_sleep_lock();
        return 0;
      }
    }
    return 0;
  }

  if (!dbus_connect_and_auth()) return 1;

  /* 1. Hello */
  uint32_t s_hello = dbus_send_call("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                    "org.freedesktop.DBus", "Hello", NULL, NULL, 0);
  if (!s_hello || !dbus_wait_reply(s_hello, NULL)) return 1;

  /* 2. AddMatch for logind PrepareForSleep */
  uint8_t m_body[256];
  size_t m_pos = 0;
  buf_str(m_body, &m_pos,
          "type='signal',sender='org.freedesktop.login1',"
          "interface='org.freedesktop.login1.Manager',member='PrepareForSleep'");
  uint32_t s_match = dbus_send_call("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                    "org.freedesktop.DBus", "AddMatch", "s",
                                    m_body, m_pos);
  if (!s_match || !dbus_wait_reply(s_match, NULL)) return 1;

  /* 3. Acquire sleep delay inhibitor directly from logind (replaces systemd-inhibit) */
  if (!(argc >= 2 && strcmp(argv[1], "--inhibited") == 0)) {
    uint8_t i_body[256];
    size_t i_pos = 0;
    buf_str(i_body, &i_pos, "sleep");
    buf_str(i_body, &i_pos, "Omarchy");
    buf_str(i_body, &i_pos, "Lock screen before suspend");
    buf_str(i_body, &i_pos, "delay");
    uint32_t s_inh = dbus_send_call("org.freedesktop.login1", "/org/freedesktop/login1",
                                    "org.freedesktop.login1.Manager", "Inhibit",
                                    "ssss", i_body, i_pos);
    if (!s_inh || !dbus_wait_reply(s_inh, &inhibit_fd) || inhibit_fd < 0) return 1;
  }

  /* 4. Sleep in recvmsg until PrepareForSleep(true) arrives */
  DbusMsg msg;
  while (dbus_read_msg(&msg)) {
    if (msg.received_fd >= 0) close(msg.received_fd);
    if (msg.type == 4 &&
        strcmp(msg.iface, "org.freedesktop.login1.Manager") == 0 &&
        strcmp(msg.member, "PrepareForSleep") == 0 &&
        msg.body_len >= 4) {
      uint32_t going_to_sleep = 0;
      memcpy(&going_to_sleep, msg.body, 4);
      if (going_to_sleep != 0) {
        run_sleep_lock();
        break;
      }
    }
  }

  if (inhibit_fd >= 0) close(inhibit_fd);
  if (dbus_sock >= 0) close(dbus_sock);
  return 0;
}
