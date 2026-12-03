/* [OMARCHY-CUSTOM-KEEP: custom-tool]
 * Non-upstream static C replacement for /usr/share/omarchy/shell/plugins/services/idle/screensaver.py
 * (used by cloned ~/.config/omarchy/plugins/ikaye.idle/). */
#include "common.h"
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <time.h>

/*
 * Lightweight static C rewrite of
 * /usr/share/omarchy/shell/plugins/services/idle/screensaver.py.
 *
 * Replaces python3 + PyGObject + Gio/GLib (~31.5 MB RSS) with a single static
 * musl binary (~90 KB RSS, 0% CPU) speaking raw D-Bus directly on the session
 * bus. Owns org.freedesktop.ScreenSaver on /org/freedesktop/ScreenSaver and
 * /ScreenSaver, publishing JSON lines to stdout on every inhibit change.
 */

#define MAX_INHIBITORS 256
#define MAX_TEXT 4096
#define NO_SESSION_BUS_EXIT 78

static const char *INTROSPECT_XML =
    "<!DOCTYPE node PUBLIC \"-//freedesktop//DTD D-BUS Object Introspection 1.0//EN\"\n"
    "\"http://www.freedesktop.org/standards/dbus/1.0/introspect.dtd\">\n"
    "<node>\n"
    "  <interface name=\"org.freedesktop.ScreenSaver\">\n"
    "    <method name=\"Inhibit\">\n"
    "      <arg name=\"application_name\" type=\"s\" direction=\"in\"/>\n"
    "      <arg name=\"reason_for_inhibit\" type=\"s\" direction=\"in\"/>\n"
    "      <arg name=\"cookie\" type=\"u\" direction=\"out\"/>\n"
    "    </method>\n"
    "    <method name=\"UnInhibit\">\n"
    "      <arg name=\"cookie\" type=\"u\" direction=\"in\"/>\n"
    "    </method>\n"
    "  </interface>\n"
    "  <interface name=\"org.freedesktop.DBus.Peer\">\n"
    "    <method name=\"Ping\"/>\n"
    "  </interface>\n"
    "  <interface name=\"org.freedesktop.DBus.Introspectable\">\n"
    "    <method name=\"Introspect\">\n"
    "      <arg name=\"xml_data\" type=\"s\" direction=\"out\"/>\n"
    "    </method>\n"
    "  </interface>\n"
    "</node>\n";

typedef struct {
  uint32_t cookie;
  char *app;
  char *reason;
  char owner[128];
} Inhibitor;

static Inhibitor inhibitors[MAX_INHIBITORS];
static int inhibitor_count = 0;
static uint32_t next_cookie = 1;
static bool name_owned = false;
static volatile sig_atomic_t running = 1;

static int dbus_sock = -1;
static uint32_t next_serial = 1;
static uint32_t req_name_serial = 0;

static void on_sig(int sig) {
  (void)sig;
  running = 0;
}

static void init_random_cookie(void) {
  uint32_t r = 0;
  int fd = open("/dev/urandom", O_RDONLY);
  if (fd >= 0) {
    if (read(fd, &r, sizeof(r)) != sizeof(r)) r = (uint32_t)time(NULL) ^ (uint32_t)getpid();
    close(fd);
  } else {
    r = (uint32_t)time(NULL) ^ (uint32_t)getpid();
  }
  next_cookie = (r & 0x7FFFFFFFu);
  if (next_cookie == 0) next_cookie = 1;
}

static bool cookie_in_use(uint32_t c) {
  for (int i = 0; i < inhibitor_count; i++) {
    if (inhibitors[i].cookie == c) return true;
  }
  return false;
}

static uint32_t allocate_cookie(void) {
  while (next_cookie == 0 || cookie_in_use(next_cookie)) {
    next_cookie = (next_cookie == 0xFFFFFFFFu) ? 1u : (next_cookie + 1u);
  }
  uint32_t c = next_cookie;
  next_cookie = (next_cookie == 0xFFFFFFFFu) ? 1u : (next_cookie + 1u);
  return c;
}

static void free_inhibitor(int idx) {
  free(inhibitors[idx].app);
  free(inhibitors[idx].reason);
  for (int j = idx; j + 1 < inhibitor_count; j++) {
    inhibitors[j] = inhibitors[j + 1];
  }
  inhibitor_count--;
}

static void clear_inhibitors(void) {
  for (int i = 0; i < inhibitor_count; i++) {
    free(inhibitors[i].app);
    free(inhibitors[i].reason);
  }
  inhibitor_count = 0;
}

/* ---------- Stdout JSON publisher ---------- */

static bool write_all_fd(int fd, const void *data, size_t len) {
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

/* [OMARCHY-CUSTOM-KEEP: idle-screensaver-hardening]
 * Track OOM in StrBuf so publish() never emits truncated JSON, widen 64-bit
 * D-Bus header alignment math, accept omitted interface on Ping/Introspect,
 * and verify startup AddMatch/RequestName writes. */
typedef struct {
  char *data;
  size_t len;
  size_t cap;
  bool oom;
} StrBuf;

static bool sb_grow(StrBuf *sb, size_t add) {
  if (sb->oom) return false;
  if (sb->len + add + 1 <= sb->cap) return true;
  size_t ncap = sb->cap ? sb->cap * 2 : 512;
  while (ncap < sb->len + add + 1) ncap *= 2;
  char *nd = realloc(sb->data, ncap);
  if (!nd) {
    sb->oom = true;
    return false;
  }
  sb->data = nd;
  sb->cap = ncap;
  return true;
}

static void sb_raw(StrBuf *sb, const char *s) {
  size_t l = strlen(s);
  if (!sb_grow(sb, l)) return;
  memcpy(sb->data + sb->len, s, l);
  sb->len += l;
  sb->data[sb->len] = '\0';
}

static void sb_json_str(StrBuf *sb, const char *s) {
  sb_raw(sb, "\"");
  for (; *s; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '"') sb_raw(sb, "\\\"");
    else if (c == '\\') sb_raw(sb, "\\\\");
    else if (c == '\b') sb_raw(sb, "\\b");
    else if (c == '\f') sb_raw(sb, "\\f");
    else if (c == '\n') sb_raw(sb, "\\n");
    else if (c == '\r') sb_raw(sb, "\\r");
    else if (c == '\t') sb_raw(sb, "\\t");
    else if (c < 0x20) {
      char esc[8];
      snprintf(esc, sizeof(esc), "\\u%04x", c);
      sb_raw(sb, esc);
    } else {
      if (sb_grow(sb, 1)) {
        sb->data[sb->len++] = (char)c;
        sb->data[sb->len] = '\0';
      }
    }
  }
  sb_raw(sb, "\"");
}

static bool publish(void) {
  StrBuf sb = {NULL, 0, 0, false};
  sb_raw(&sb, "{\"inhibitors\": [");
  for (int i = 0; i < inhibitor_count; i++) {
    if (i > 0) sb_raw(&sb, ", ");
    sb_raw(&sb, "{\"app\": ");
    sb_json_str(&sb, inhibitors[i].app ? inhibitors[i].app : "");
    sb_raw(&sb, ", \"reason\": ");
    sb_json_str(&sb, inhibitors[i].reason ? inhibitors[i].reason : "");
    sb_raw(&sb, "}");
  }
  sb_raw(&sb, "]}\n");

  if (sb.oom || !sb.data) {
    free(sb.data);
    return false;
  }

  bool ok = write_all_fd(STDOUT_FILENO, sb.data, sb.len);
  free(sb.data);
  if (!ok) {
    int devnull = open("/dev/null", O_WRONLY);
    if (devnull >= 0) {
      dup2(devnull, STDOUT_FILENO);
      if (devnull > STDERR_FILENO) close(devnull);
    }
    running = 0;
  }
  return ok;
}

/* ---------- Raw D-Bus wire encoding / decoding ---------- */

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

static void buf_hdr_u32(uint8_t *b, size_t *pos, uint8_t code, uint32_t val) {
  buf_pad(b, pos, 8);
  b[(*pos)++] = code;
  b[(*pos)++] = 1;
  b[(*pos)++] = 'u';
  b[(*pos)++] = 0;
  buf_u32(b, pos, val);
}

static uint32_t dbus_send_call(const char *dest, const char *path,
                               const char *iface, const char *member,
                               const char *sig, const uint8_t *body,
                               size_t body_len) {
  uint8_t hdr[1024];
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

  if (!write_all_fd(dbus_sock, hdr, pos)) return 0;
  if (body_len > 0 && !write_all_fd(dbus_sock, body, body_len)) return 0;
  return serial;
}

static void dbus_send_return(const char *dest, uint32_t reply_serial,
                             const char *sig, const uint8_t *body,
                             size_t body_len) {
  uint8_t hdr[512];
  uint32_t serial = next_serial++;
  size_t pos = 16;

  buf_hdr_u32(hdr, &pos, 5, reply_serial);
  if (dest && dest[0]) buf_hdr_str(hdr, &pos, 6, 's', dest);
  if (sig && sig[0]) buf_hdr_str(hdr, &pos, 8, 'g', sig);

  uint32_t fields_len = (uint32_t)(pos - 16);
  buf_pad(hdr, &pos, 8);

  hdr[0] = 'l';
  hdr[1] = 2; /* METHOD_RETURN */
  hdr[2] = 0;
  hdr[3] = 1;
  uint32_t blen = (uint32_t)body_len;
  memcpy(hdr + 4, &blen, 4);
  memcpy(hdr + 8, &serial, 4);
  memcpy(hdr + 12, &fields_len, 4);

  write_all_fd(dbus_sock, hdr, pos);
  if (body_len > 0) write_all_fd(dbus_sock, body, body_len);
}

static void dbus_send_error(const char *dest, uint32_t reply_serial,
                            const char *err_name, const char *err_msg) {
  uint8_t hdr[512], body[512];
  uint32_t serial = next_serial++;
  size_t pos = 16, bpos = 0;

  buf_hdr_str(hdr, &pos, 4, 's', err_name);
  buf_hdr_u32(hdr, &pos, 5, reply_serial);
  if (dest && dest[0]) buf_hdr_str(hdr, &pos, 6, 's', dest);
  buf_hdr_str(hdr, &pos, 8, 'g', "s");

  buf_str(body, &bpos, err_msg);

  uint32_t fields_len = (uint32_t)(pos - 16);
  buf_pad(hdr, &pos, 8);

  hdr[0] = 'l';
  hdr[1] = 3; /* ERROR */
  hdr[2] = 0;
  hdr[3] = 1;
  uint32_t blen = (uint32_t)bpos;
  memcpy(hdr + 4, &blen, 4);
  memcpy(hdr + 8, &serial, 4);
  memcpy(hdr + 12, &fields_len, 4);

  write_all_fd(dbus_sock, hdr, pos);
  write_all_fd(dbus_sock, body, bpos);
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

static bool resolve_session_bus_path(char *out, size_t out_sz) {
  const char *addr = getenv("DBUS_SESSION_BUS_ADDRESS");
  if (addr && addr[0]) {
    const char *p = strstr(addr, "unix:");
    if (p) {
      const char *path = strstr(p, "path=");
      if (path) {
        path += 5;
        size_t i = 0;
        while (path[i] && path[i] != ',' && path[i] != ';' && i + 1 < out_sz) {
          if (path[i] == '%' && isxdigit((unsigned char)path[i + 1]) &&
              isxdigit((unsigned char)path[i + 2])) {
            char hx[3] = {path[i + 1], path[i + 2], '\0'};
            out[i] = (char)strtol(hx, NULL, 16);
            path += 2;
            i++;
          } else {
            out[i] = path[i];
            i++;
          }
        }
        out[i] = '\0';
        return i > 0;
      }
    }
  }
  const char *rdir = getenv("XDG_RUNTIME_DIR");
  if (rdir && rdir[0]) {
    snprintf(out, out_sz, "%.90s/bus", rdir);
    return true;
  }
  return false;
}

static bool dbus_connect_session(void) {
  char sock_path[256];
  if (!resolve_session_bus_path(sock_path, sizeof(sock_path))) return false;

  dbus_sock = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (dbus_sock < 0) return false;

  struct sockaddr_un sa;
  memset(&sa, 0, sizeof(sa));
  sa.sun_family = AF_UNIX;
  snprintf(sa.sun_path, sizeof(sa.sun_path), "%.107s", sock_path);
  if (connect(dbus_sock, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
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
  if (!write_all_fd(dbus_sock, auth, (size_t)(alen + 1))) return false;
  if (!read_line_crlf(dbus_sock, resp, sizeof(resp)) || strncmp(resp, "OK ", 3) != 0) {
    return false;
  }
  const char *begin = "BEGIN\r\n";
  return write_all_fd(dbus_sock, begin, strlen(begin));
}

/* ---------- Message body parsing & dispatch ---------- */

static bool read_body_str(const uint8_t *body, size_t blen, size_t *pos,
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

static bool read_body_u32(const uint8_t *body, size_t blen, size_t *pos, uint32_t *out_v) {
  *pos = (*pos + 3u) & ~3u;
  if (*pos + 4 > blen) return false;
  memcpy(out_v, body + *pos, 4);
  *pos += 4;
  return true;
}

static char *dup_capped(const char *s, uint32_t len, size_t max_len) {
  size_t n = (len > max_len) ? max_len : len;
  char *out = malloc(n + 1);
  if (!out) return NULL;
  memcpy(out, s, n);
  out[n] = '\0';
  return out;
}

static void handle_dbus_message(const uint8_t *msg, size_t total_len) {
  if (total_len < 16 || msg[0] != 'l') return;

  uint8_t type = msg[1];
  uint8_t flags = msg[2];
  uint32_t body_len = 0, serial = 0, fields_len = 0;
  memcpy(&body_len, msg + 4, 4);
  memcpy(&serial, msg + 8, 4);
  memcpy(&fields_len, msg + 12, 4);

  size_t padded_fields = ((size_t)fields_len + 7u) & ~(size_t)7u;
  if (16u + padded_fields + (size_t)body_len > total_len) return;

  char path[128] = "", iface[128] = "", member[128] = "", sender[128] = "";
  uint32_t reply_serial = 0;

  const uint8_t *fbuf = msg + 16;
  size_t pos = 0;
  while (pos + 4 <= fields_len) {
    pos = (pos + 7u) & ~7u;
    if (pos + 4 > fields_len) break;
    uint8_t code = fbuf[pos++];
    uint8_t slen = fbuf[pos++];
    if (pos + slen + 1 > fields_len) break;
    char sig = (char)fbuf[pos];
    pos += slen + 1;

    if (sig == 's' || sig == 'o') {
      pos = (pos + 3u) & ~3u;
      if (pos + 4 > fields_len) break;
      uint32_t vlen = 0;
      memcpy(&vlen, fbuf + pos, 4);
      pos += 4;
      if (pos + vlen + 1 > fields_len) break;
      const char *val = (const char *)(fbuf + pos);
      if (code == 1) snprintf(path, sizeof(path), "%.*s", (int)vlen, val);
      else if (code == 2) snprintf(iface, sizeof(iface), "%.*s", (int)vlen, val);
      else if (code == 3) snprintf(member, sizeof(member), "%.*s", (int)vlen, val);
      else if (code == 7) snprintf(sender, sizeof(sender), "%.*s", (int)vlen, val);
      pos += vlen + 1;
    } else if (sig == 'u') {
      pos = (pos + 3u) & ~3u;
      if (pos + 4 > fields_len) break;
      uint32_t v = 0;
      memcpy(&v, fbuf + pos, 4);
      if (code == 5) reply_serial = v;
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

  const uint8_t *body = msg + 16 + padded_fields;
  size_t bpos = 0;

  if (type == 2 && reply_serial == req_name_serial && req_name_serial != 0) {
    uint32_t rv = 0;
    if (read_body_u32(body, body_len, &bpos, &rv) && (rv == 1 || rv == 4)) {
      name_owned = true;
    }
    return;
  }

  if (type == 4 && strcmp(iface, "org.freedesktop.DBus") == 0) {
    if (strcmp(member, "NameOwnerChanged") == 0) {
      const char *name = NULL, *old_o = NULL, *new_o = NULL;
      if (read_body_str(body, body_len, &bpos, &name, NULL) &&
          read_body_str(body, body_len, &bpos, &old_o, NULL) &&
          read_body_str(body, body_len, &bpos, &new_o, NULL)) {
        if (strcmp(name, old_o) == 0 && new_o[0] == '\0') {
          bool removed = false;
          for (int i = inhibitor_count - 1; i >= 0; i--) {
            if (strcmp(inhibitors[i].owner, old_o) == 0) {
              free_inhibitor(i);
              removed = true;
            }
          }
          if (removed) publish();
        }
      }
    } else if (strcmp(member, "NameAcquired") == 0) {
      const char *n = NULL;
      if (read_body_str(body, body_len, &bpos, &n, NULL) &&
          strcmp(n, "org.freedesktop.ScreenSaver") == 0) {
        name_owned = true;
      }
    } else if (strcmp(member, "NameLost") == 0) {
      const char *n = NULL;
      if (read_body_str(body, body_len, &bpos, &n, NULL) &&
          strcmp(n, "org.freedesktop.ScreenSaver") == 0) {
        if (name_owned) {
          name_owned = false;
          if (inhibitor_count > 0) {
            clear_inhibitors();
            publish();
          }
        }
      }
    }
    return;
  }

  if (type != 1) return; /* only METHOD_CALL below */
  bool no_reply = (flags & 0x01) != 0;

  if ((iface[0] == '\0' || strcmp(iface, "org.freedesktop.DBus.Peer") == 0) &&
      strcmp(member, "Ping") == 0) {
    if (!no_reply) dbus_send_return(sender, serial, NULL, NULL, 0);
    return;
  }

  if ((iface[0] == '\0' || strcmp(iface, "org.freedesktop.DBus.Introspectable") == 0) &&
      strcmp(member, "Introspect") == 0) {
    if (!no_reply) {
      uint8_t rbody[2048];
      size_t rpos = 0;
      buf_str(rbody, &rpos, INTROSPECT_XML);
      dbus_send_return(sender, serial, "s", rbody, rpos);
    }
    return;
  }

  bool valid_path = (strcmp(path, "/org/freedesktop/ScreenSaver") == 0 ||
                     strcmp(path, "/ScreenSaver") == 0);
  bool valid_iface = (iface[0] == '\0' || strcmp(iface, "org.freedesktop.ScreenSaver") == 0);

  if (valid_path && valid_iface && strcmp(member, "Inhibit") == 0) {
    const char *app = NULL, *reason = NULL;
    uint32_t app_len = 0, reason_len = 0;
    if (!read_body_str(body, body_len, &bpos, &app, &app_len) ||
        !read_body_str(body, body_len, &bpos, &reason, &reason_len)) {
      if (!no_reply) {
        dbus_send_error(sender, serial, "org.freedesktop.DBus.Error.InvalidArgs",
                        "expected (ss)");
      }
      return;
    }
    if (inhibitor_count >= MAX_INHIBITORS) {
      if (!no_reply) {
        dbus_send_error(sender, serial, "org.freedesktop.DBus.Error.LimitsExceeded",
                        "too many outstanding inhibits");
      }
      return;
    }

    uint32_t cookie = allocate_cookie();
    int idx = inhibitor_count++;
    inhibitors[idx].cookie = cookie;
    inhibitors[idx].app = dup_capped(app, app_len, MAX_TEXT);
    inhibitors[idx].reason = dup_capped(reason, reason_len, MAX_TEXT);
    snprintf(inhibitors[idx].owner, sizeof(inhibitors[idx].owner), "%s", sender);

    if (!publish()) {
      free_inhibitor(idx);
      if (!no_reply) {
        dbus_send_error(sender, serial, "org.freedesktop.DBus.Error.Failed",
                        "idle service disconnected");
      }
      return;
    }
    if (!no_reply) {
      uint8_t rbody[8];
      size_t rpos = 0;
      buf_u32(rbody, &rpos, cookie);
      dbus_send_return(sender, serial, "u", rbody, rpos);
    }
    return;
  }

  if (valid_path && valid_iface && strcmp(member, "UnInhibit") == 0) {
    uint32_t cookie = 0;
    if (!read_body_u32(body, body_len, &bpos, &cookie)) {
      if (!no_reply) {
        dbus_send_error(sender, serial, "org.freedesktop.DBus.Error.InvalidArgs",
                        "expected (u)");
      }
      return;
    }
    if (!no_reply) dbus_send_return(sender, serial, NULL, NULL, 0);
    for (int i = 0; i < inhibitor_count; i++) {
      if (inhibitors[i].cookie == cookie && strcmp(inhibitors[i].owner, sender) == 0) {
        free_inhibitor(i);
        publish();
        break;
      }
    }
    return;
  }

  if (!no_reply) {
    dbus_send_error(sender, serial, "org.freedesktop.DBus.Error.UnknownMethod",
                    "Unknown method");
  }
}

int main(void) {
  signal(SIGPIPE, SIG_IGN);
  struct sigaction sa;
  memset(&sa, 0, sizeof(sa));
  sa.sa_handler = on_sig;
  sigaction(SIGTERM, &sa, NULL);
  sigaction(SIGINT, &sa, NULL);

  init_random_cookie();

  if (!dbus_connect_session()) {
    return NO_SESSION_BUS_EXIT;
  }

  /* 1. Hello */
  if (!dbus_send_call("org.freedesktop.DBus", "/org/freedesktop/DBus",
                      "org.freedesktop.DBus", "Hello", NULL, NULL, 0)) {
    return NO_SESSION_BUS_EXIT;
  }

  /* 2. Subscribe to NameOwnerChanged */
  uint8_t m_body[256];
  size_t m_pos = 0;
  buf_str(m_body, &m_pos,
          "type='signal',sender='org.freedesktop.DBus',"
          "interface='org.freedesktop.DBus',member='NameOwnerChanged',"
          "path='/org/freedesktop/DBus'");
  if (!dbus_send_call("org.freedesktop.DBus", "/org/freedesktop/DBus",
                      "org.freedesktop.DBus", "AddMatch", "s", m_body, m_pos)) {
    close(dbus_sock);
    return 1;
  }

  /* 3. RequestName org.freedesktop.ScreenSaver (flags = 0 -> queue if busy) */
  uint8_t r_body[128];
  size_t r_pos = 0;
  buf_str(r_body, &r_pos, "org.freedesktop.ScreenSaver");
  buf_u32(r_body, &r_pos, 0);
  req_name_serial = dbus_send_call("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                   "org.freedesktop.DBus", "RequestName", "su",
                                   r_body, r_pos);
  if (!req_name_serial) {
    close(dbus_sock);
    return 1;
  }

  if (!publish()) {
    close(dbus_sock);
    return 0;
  }

  size_t rcap = 16384, rlen = 0;
  uint8_t *rbuf = malloc(rcap);
  if (!rbuf) {
    close(dbus_sock);
    return 1;
  }

  while (running) {
    struct pollfd pfds[2] = {
        {.fd = dbus_sock, .events = POLLIN},
        {.fd = STDIN_FILENO, .events = POLLIN | POLLHUP | POLLERR},
    };
    int pr = poll(pfds, 2, -1);
    if (pr < 0) {
      if (errno == EINTR) continue;
      break;
    }

    if (pfds[1].revents & (POLLHUP | POLLERR | POLLNVAL)) {
      break;
    }
    if (pfds[1].revents & POLLIN) {
      char sink[4096];
      ssize_t n = read(STDIN_FILENO, sink, sizeof(sink));
      if (n <= 0) break;
    }

    if (pfds[0].revents & (POLLHUP | POLLERR | POLLNVAL)) {
      break;
    }
    if (pfds[0].revents & POLLIN) {
      if (rlen + 4096 > rcap) {
        if (rcap >= 1024 * 1024) break;
        rcap *= 2;
        uint8_t *nb = realloc(rbuf, rcap);
        if (!nb) break;
        rbuf = nb;
      }
      ssize_t n = read(dbus_sock, rbuf + rlen, rcap - rlen);
      if (n <= 0) {
        if (n < 0 && errno == EINTR) continue;
        break;
      }
      rlen += (size_t)n;

      size_t off = 0;
      while (rlen - off >= 16) {
        uint32_t blen = 0, flen = 0;
        memcpy(&blen, rbuf + off + 4, 4);
        memcpy(&flen, rbuf + off + 12, 4);
        size_t padded_f = ((size_t)flen + 7u) & ~(size_t)7u;
        size_t msg_len = 16u + padded_f + (size_t)blen;
        if (msg_len > 1024 * 1024) {
          running = 0;
          break;
        }
        if (rlen - off < msg_len) break;
        handle_dbus_message(rbuf + off, msg_len);
        off += msg_len;
      }
      if (off > 0) {
        rlen -= off;
        if (rlen > 0) memmove(rbuf, rbuf + off, rlen);
      }
    }
  }

  free(rbuf);
  clear_inhibitors();
  if (dbus_sock >= 0) close(dbus_sock);
  return 0;
}
