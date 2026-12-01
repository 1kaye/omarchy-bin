#include "common.h"

static void append_json_str(char *dst, size_t dst_sz, size_t *pos, const char *s) {
  if (*pos + 2 >= dst_sz) return;
  dst[(*pos)++] = '"';
  for (; *s && *pos + 8 < dst_sz; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '"' || c == '\\') {
      dst[(*pos)++] = '\\';
      dst[(*pos)++] = (char)c;
    } else if (c == '\n') {
      dst[(*pos)++] = '\\';
      dst[(*pos)++] = 'n';
    } else if (c == '\r') {
      dst[(*pos)++] = '\\';
      dst[(*pos)++] = 'r';
    } else if (c == '\t') {
      dst[(*pos)++] = '\\';
      dst[(*pos)++] = 't';
    } else if (c < 0x20) {
      *pos += (size_t)snprintf(dst + *pos, dst_sz - *pos, "\\u%04x", c);
    } else {
      dst[(*pos)++] = (char)c;
    }
  }
  if (*pos + 1 < dst_sz) dst[(*pos)++] = '"';
  dst[*pos] = '\0';
}

static void append_raw(char *dst, size_t dst_sz, size_t *pos, const char *s) {
  while (*s && *pos + 1 < dst_sz) dst[(*pos)++] = *s++;
  dst[*pos] = '\0';
}

int main(int argc, char **argv) {
  const char *icon = "";
  const char *message = "";
  const char *progress = "";
  const char *duration = "";
  char progress_text[128] = "";

  for (int i = 1; i < argc; i++) {
    if ((strcmp(argv[i], "-i") == 0 || strcmp(argv[i], "--icon") == 0) && i + 1 < argc) {
      icon = argv[++i];
    } else if ((strcmp(argv[i], "-m") == 0 || strcmp(argv[i], "--message") == 0) && i + 1 < argc) {
      message = argv[++i];
    } else if ((strcmp(argv[i], "-p") == 0 || strcmp(argv[i], "--progress") == 0) && i + 1 < argc) {
      progress = argv[++i];
    } else if ((strcmp(argv[i], "-d") == 0 || strcmp(argv[i], "--duration") == 0) && i + 1 < argc) {
      duration = argv[++i];
    } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
      char *h[] = {"omarchy", "osd", "--help", NULL};
      execvp(h[0], h);
      return 0;
    } else {
      fprintf(stderr, "Unknown OSD option: %s\n", argv[i]);
      return 1;
    }
  }

  if (progress[0]) {
    char loc[64] = "";
    char *i18n[] = {"omarchy-i18n", "--number", (char *)progress, NULL};
    if (run_cmd_capture(i18n, loc, sizeof(loc)) == 0 && loc[0]) {
      snprintf(progress_text, sizeof(progress_text), "%s%%", loc);
    } else {
      snprintf(progress_text, sizeof(progress_text), "%s%%", progress);
    }
  }

  char payload[2048];
  size_t pos = 0;
  payload[0] = '\0';
  append_raw(payload, sizeof(payload), &pos, "{\"icon\":");
  append_json_str(payload, sizeof(payload), &pos, icon);
  append_raw(payload, sizeof(payload), &pos, ",\"message\":");
  append_json_str(payload, sizeof(payload), &pos, message);
  append_raw(payload, sizeof(payload), &pos, ",\"value\":");
  append_json_str(payload, sizeof(payload), &pos, progress);
  append_raw(payload, sizeof(payload), &pos, ",\"progressText\":");
  append_json_str(payload, sizeof(payload), &pos, progress_text);
  append_raw(payload, sizeof(payload), &pos, ",\"max\":\"100\",\"duration\":");
  append_json_str(payload, sizeof(payload), &pos, duration);
  append_raw(payload, sizeof(payload), &pos, "}");

  char *sh[] = {"omarchy-shell", "-q", "osd", "show", payload, NULL};
  execvp(sh[0], sh);
  return 127;
}
