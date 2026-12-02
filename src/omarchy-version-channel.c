#include "common.h"

static bool match_server_prefix(const char *line, const char *p1,
                                const char *p2) {
  while (*line == ' ' || *line == '\t') line++;
  if (strncmp(line, "Server", 6) != 0) return false;
  line += 6;
  while (*line == ' ' || *line == '\t') line++;
  if (*line != '=') return false;
  line++;
  while (*line == ' ' || *line == '\t') line++;
  if (strncmp(line, p1, strlen(p1)) == 0) return true;
  if (p2 && strncmp(line, p2, strlen(p2)) == 0) return true;
  return false;
}

static const char *detect_mirror(void) {
  char *txt = read_file_alloc("/etc/pacman.d/mirrorlist", NULL);
  if (!txt) return "unknown";
  bool stable = false, rc = false, edge = false;
  char *line = txt;
  while (line && *line) {
    char *nl = strchr(line, '\n');
    if (nl) *nl = '\0';
    if (match_server_prefix(line, "https://stable-mirror.omarchy.org/",
                            "https://arm-stable-mirror.omarchy.org/")) {
      stable = true;
    } else if (match_server_prefix(line, "https://rc-mirror.omarchy.org/",
                                   "https://arm-rc-mirror.omarchy.org/")) {
      rc = true;
    } else if (match_server_prefix(line, "https://mirror.omarchy.org/",
                                   "https://arm-mirror.omarchy.org/")) {
      edge = true;
    }
    line = nl ? nl + 1 : NULL;
  }
  free(txt);
  if (stable) return "stable";
  if (rc) return "rc";
  if (edge) return "edge";
  return "unknown";
}

static const char *detect_pkgs(void) {
  char *txt = read_file_alloc("/etc/pacman.conf", NULL);
  if (!txt) return "unknown";
  bool stable = false, rc = false, edge = false;
  char *line = txt;
  while (line && *line) {
    char *nl = strchr(line, '\n');
    if (nl) *nl = '\0';
    if (match_server_prefix(line, "https://pkgs.omarchy.org/stable/", NULL)) {
      stable = true;
    } else if (match_server_prefix(line, "https://pkgs.omarchy.org/rc/",
                                   NULL)) {
      rc = true;
    } else if (match_server_prefix(line, "https://pkgs.omarchy.org/edge/",
                                   NULL)) {
      edge = true;
    }
    line = nl ? nl + 1 : NULL;
  }
  free(txt);
  if (stable) return "stable";
  if (rc) return "rc";
  if (edge) return "edge";
  return "unknown";
}

int main(void) {
  const char *mirror = detect_mirror();
  const char *pkgs = detect_pkgs();
  if (strcmp(mirror, pkgs) == 0) printf("%s\n", mirror);
  else printf("%s / %s\n", mirror, pkgs);
  return 0;
}
