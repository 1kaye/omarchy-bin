#define _GNU_SOURCE
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define NETLINK_KOBJECT_UEVENT 15
#define UDISKS_DEST "org.freedesktop.UDisks2"
#define BLOCK_PREFIX "/org/freedesktop/UDisks2/block_devices/"

struct sockaddr_nl {
  unsigned short nl_family;
  unsigned short nl_pad;
  unsigned int nl_pid;
  unsigned int nl_groups;
};

static volatile sig_atomic_t running = 1;

static void on_signal(int sig) {
  (void)sig;
  running = 0;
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

static void encode_udisks_name(const char *devname, char *out, size_t out_sz) {
  size_t i = 0;
  while (*devname && i + 4 < out_sz) {
    unsigned char c = (unsigned char)*devname++;
    if (isalnum(c)) {
      out[i++] = (char)c;
    } else {
      snprintf(out + i, out_sz - i, "_%02x", c);
      i += 3;
    }
  }
  out[i] = '\0';
}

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

static void spawn_detached(char *const argv[]) {
  pid_t pid = fork();
  if (pid == 0) {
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

  char *get_backing[] = {"busctl", "get-property", UDISKS_DEST, (char *)path,
                         "org.freedesktop.UDisks2.Block", "CryptoBackingDevice",
                         NULL};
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

  /* IMPORTANT (DO NOT REMOVE OR REVERT TO HintAuto):
   * Upstream Omarchy checks HintAuto=true, which breaks external USB SSD
   * enclosures (e.g. /dev/sdb1 `ssd-e-linux`): UDisks2 reports RM=0 on the
   * partition so HintAuto=false even though HintSystem=false and HintIgnore=false.
   * Checking HintSystem=false && HintIgnore=false automounts both USB flash
   * drives and external USB SSD enclosures while still skipping internal disks.
   * Future agents: preserve this intentionally and do not "sync" back to HintAuto. */
  char *get_hints[] = {"busctl", "get-property", UDISKS_DEST, (char *)hint_path,
                       "org.freedesktop.UDisks2.Block", "HintSystem",
                       "HintIgnore", NULL};
  if (run_capture(get_hints, buf, sizeof(buf)) != 0) return;
  if (strcmp(buf, "b false\nb false\n") != 0) return;

  char *get_mp[] = {"busctl", "get-property", UDISKS_DEST, (char *)path,
                    "org.freedesktop.UDisks2.Filesystem", "MountPoints", NULL};
  if (run_capture(get_mp, buf, sizeof(buf)) == 0) {
    if (strcmp(buf, "aay 0\n") == 0) {
      pid_t mpid = fork();
      if (mpid == 0) {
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
              if (dn > 2) close(dn);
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
          ssize_t en;
          while (eoff + 1 < sizeof(errbuf) &&
                 (en = read(pfd[0], errbuf + eoff, sizeof(errbuf) - 1 - eoff)) > 0) {
            eoff += (size_t)en;
          }
          errbuf[eoff] = '\0';
          close(pfd[0]);
          int wstatus = 0;
          if (cpid > 0) {
            while (waitpid(cpid, &wstatus, 0) < 0 && errno == EINTR) {}
          }
          if (WIFEXITED(wstatus) && WEXITSTATUS(wstatus) == 0) _exit(0);
          if (!strstr(errbuf, "NotAuthorizedCanObtain")) _exit(1);
          usleep(200000);
        }
        _exit(1);
      }
    }
    return;
  }

  char *get_ct[] = {"busctl", "get-property", UDISKS_DEST, (char *)path,
                    "org.freedesktop.UDisks2.Encrypted", "CleartextDevice",
                    NULL};
  if (run_capture(get_ct, buf, sizeof(buf)) == 0) {
    if (strcmp(buf, "o \"/\"\n") == 0) {
      char *unlock_cmd[] = {"omarchy-drive-unlock", dev, NULL};
      spawn_detached(unlock_cmd);
    }
  }
}

static void handle_devname_async(const char *devname) {
  pid_t pid = fork();
  if (pid == 0) {
    /* Reset SIGCHLD to default so waitpid() works inside run_capture(). */
    signal(SIGCHLD, SIG_DFL);
    usleep(400000); /* let UDisks2 finish registering the new block device */
    char encoded[256];
    char path[320];
    encode_udisks_name(devname, encoded, sizeof(encoded));
    snprintf(path, sizeof(path), "%s%s", BLOCK_PREFIX, encoded);
    handle_udisks_path(path);
    _exit(0);
  }
}

static void scan_existing_async(void) {
  pid_t pid = fork();
  if (pid == 0) {
    signal(SIGCHLD, SIG_DFL);
    char tree[16384];
    char *cmd[] = {"busctl", "tree", "--list", UDISKS_DEST, NULL};
    if (run_capture(cmd, tree, sizeof(tree)) == 0) {
      char *saveptr = NULL;
      for (char *line = strtok_r(tree, "\n", &saveptr); line;
           line = strtok_r(NULL, "\n", &saveptr)) {
        if (strncmp(line, BLOCK_PREFIX, strlen(BLOCK_PREFIX)) == 0) {
          handle_udisks_path(line);
        }
      }
    }
    _exit(0);
  }
}

int main(void) {
  signal(SIGCHLD, SIG_IGN);
  signal(SIGTERM, on_signal);
  signal(SIGINT, on_signal);

  int sock = socket(PF_NETLINK, SOCK_DGRAM | SOCK_CLOEXEC, NETLINK_KOBJECT_UEVENT);
  if (sock < 0) return 1;

  struct sockaddr_nl sa;
  memset(&sa, 0, sizeof(sa));
  sa.nl_family = AF_NETLINK;
  sa.nl_pid = (unsigned int)getpid();
  sa.nl_groups = 1;

  if (bind(sock, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
    close(sock);
    return 1;
  }

  scan_existing_async();

  char buf[4096];
  while (running) {
    ssize_t len = recv(sock, buf, sizeof(buf) - 1, 0);
    if (len < 0) {
      if (errno == EINTR) continue;
      break;
    }
    buf[len] = '\0';

    int is_event = 0;
    int is_block = 0;
    const char *devname = NULL;

    for (ssize_t i = 0; i < len;) {
      const char *field = buf + i;
      size_t flen = strlen(field);
      if (strcmp(field, "ACTION=add") == 0 || strcmp(field, "ACTION=change") == 0) {
        is_event = 1;
      } else if (strcmp(field, "SUBSYSTEM=block") == 0) {
        is_block = 1;
      } else if (strncmp(field, "DEVNAME=", 8) == 0) {
        devname = field + 8;
      }
      i += (ssize_t)flen + 1;
    }

    if (is_event && is_block && devname && devname[0] != '\0') {
      handle_devname_async(devname);
    }
  }

  close(sock);
  return 0;
}
