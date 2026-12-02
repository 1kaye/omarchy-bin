#include "common.h"
#include "json.h"

static bool has_use_angle(const char *conf) {
  if (!file_exists(conf)) return false;
  char *txt = read_file_alloc(conf, NULL);
  if (!txt) return false;
  bool found = false;
  char *line = txt;
  while (line && *line) {
    char *nl = strchr(line, '\n');
    if (nl) *nl = '\0';
    for (char *c = line; *c; c++) {
      if (*c == '#' && (c == line || isspace((unsigned char)c[-1]))) {
        *c = '\0';
        break;
      }
    }
    const char *p = line;
    while ((p = strstr(p, "--use-angle=")) != NULL) {
      if (p == line || isspace((unsigned char)p[-1])) {
        found = true;
        break;
      }
      p += 12;
    }
    if (found) break;
    line = nl ? nl + 1 : NULL;
  }
  free(txt);
  return found;
}

static int append_line(const char *conf, const char *text) {
  size_t len = 0;
  char *txt = read_file_alloc(conf, &len);
  if (!txt) return 1;
  JSB sb = {0};
  jsb_append_n(&sb, txt, len);
  free(txt);
  if (len > 0 && sb.buf[len - 1] != '\n') jsb_append_c(&sb, '\n');
  jsb_append(&sb, text);
  jsb_append_c(&sb, '\n');

  char *resolved = realpath(conf, NULL);
  const char *target = resolved ? resolved : conf;
  struct stat st;
  mode_t mode = (stat(target, &st) == 0) ? (st.st_mode & 0777) : 0644;
  bool ok = write_file_atomic(target, sb.buf, sb.len, mode);
  free(sb.buf);
  free(resolved);
  return ok ? 0 : 1;
}

int main(void) {
  char *qav[] = {"omarchy-hw-aarch64-qualcomm", NULL};
  if (run_cmd_alloc(qav, 2000, false, NULL) != 0) return 0;

  const char *home = get_home();
  char c1[PATH_MAX], c2[PATH_MAX];
  snprintf(c1, sizeof(c1), "%s/.config/chromium-flags.conf", home);
  snprintf(c2, sizeof(c2), "%s/.config/chrome-flags.conf", home);
  const char *confs[2] = {c1, c2};

  int status = 0;
  for (int i = 0; i < 2; i++) {
    if (!file_exists(confs[i])) continue;
    if (!has_use_angle(confs[i])) {
      if (append_line(confs[i], "--use-angle=gles-egl") != 0) status = 1;
    }
  }

  char *fav[] = {"omarchy-chromium-add-feature", "AcceleratedVideoDecoder",
                 NULL};
  if (run_cmd_status(fav) != 0) status = 1;
  return status;
}
