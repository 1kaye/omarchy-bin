#include "common.h"

static bool is_hiddev_char(const char *path) {
  if (!path || !path[0]) return false;
  if (strncmp(path, "/dev/hiddev", 11) != 0 &&
      strncmp(path, "/dev/usb/hiddev", 15) != 0) {
    return false;
  }
  struct stat st;
  return stat(path, &st) == 0 && S_ISCHR(st.st_mode);
}

static bool detect_apple_device(char *out, size_t out_sz) {
  out[0] = '\0';
  char *argv[64];
  char paths[56][64];
  int n = 0;
  argv[n++] = "sudo";
  argv[n++] = "asdcontrol";
  argv[n++] = "--detect";

  const char *dirs[] = {"/dev/usb", "/dev"};
  int pcount = 0;
  for (int di = 0; di < 2; di++) {
    DIR *d = opendir(dirs[di]);
    if (!d) continue;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL && pcount < 56) {
      if (strncmp(ent->d_name, "hiddev", 6) != 0) continue;
      snprintf(paths[pcount], sizeof(paths[0]), "%s/%.48s", dirs[di], ent->d_name);
      argv[n++] = paths[pcount++];
    }
    closedir(d);
  }
  if (pcount == 0) return false;
  argv[n] = NULL;

  char buf[2048];
  if (run_cmd_capture(argv, buf, sizeof(buf)) != 0) return false;

  char *sp = NULL;
  for (char *line = strtok_r(buf, "\n", &sp); line; line = strtok_r(NULL, "\n", &sp)) {
    if (strncmp(line, "/dev/hiddev", 11) == 0 ||
        strncmp(line, "/dev/usb/hiddev", 15) == 0) {
      char *colon = strchr(line, ':');
      if (colon) *colon = '\0';
      snprintf(out, out_sz, "%s", line);
      return true;
    }
  }
  return false;
}

static bool find_apple_device(const char *cache_path, char *out, size_t out_sz) {
  char cached[128] = "";
  if (cache_path[0] && read_small_file(cache_path, cached, sizeof(cached)) &&
      is_hiddev_char(cached)) {
    snprintf(out, out_sz, "%s", cached);
    return true;
  }
  if (!detect_apple_device(out, out_sz) || !out[0]) return false;
  if (cache_path[0]) {
    FILE *fp = fopen(cache_path, "w");
    if (fp) {
      fprintf(fp, "%s\n", out);
      fclose(fp);
    }
  }
  return true;
}

static bool read_current_brightness(const char *device, int *out_pct) {
  char *argv[] = {"sudo", "asdcontrol", (char *)device, NULL};
  char buf[1024];
  if (run_cmd_capture(argv, buf, sizeof(buf)) != 0) return false;
  char *p = strstr(buf, "BRIGHTNESS=");
  if (!p) return false;
  long raw = strtol(p + 11, NULL, 10);
  *out_pct = (int)(raw * 100L / 60000L);
  return true;
}

int main(int argc, char **argv) {
  char cache_path[320] = "";
  const char *rdir = getenv("XDG_RUNTIME_DIR");
  if (rdir && rdir[0]) {
    snprintf(cache_path, sizeof(cache_path), "%.250s/omarchy-brightness-display-apple.device", rdir);
  }

  bool no_osd = false;
  int idx = 1;
  if (idx < argc && strcmp(argv[idx], "--no-osd") == 0) {
    no_osd = true;
    idx++;
  }

  char device[128];
  if (!find_apple_device(cache_path, device, sizeof(device))) {
    fprintf(stderr, "No Apple Display HID device found\n");
    return 1;
  }

  if (idx >= argc) {
    int pct = 0;
    if (read_current_brightness(device, &pct)) {
      printf("%d\n", pct);
      return 0;
    }
    if (cache_path[0]) unlink(cache_path);
    if (!find_apple_device(cache_path, device, sizeof(device))) {
      fprintf(stderr, "No Apple Display HID device found\n");
      return 1;
    }
    if (!read_current_brightness(device, &pct)) return 1;
    printf("%d\n", pct);
    return 0;
  }

  char step[64];
  const char *in_step = argv[idx];
  size_t slen = strlen(in_step);
  if (slen >= 3 && in_step[slen - 2] == '%' && in_step[slen - 1] == '-') {
    char num[32];
    size_t nlen = slen - 2;
    if (nlen < sizeof(num)) {
      memcpy(num, in_step, nlen);
      num[nlen] = '\0';
      if (is_numeric(num)) {
        snprintf(step, sizeof(step), "-%s%%", num);
      } else {
        snprintf(step, sizeof(step), "%s", in_step);
      }
    } else {
      snprintf(step, sizeof(step), "%s", in_step);
    }
  } else {
    snprintf(step, sizeof(step), "%s", in_step);
  }

  char *set_argv[] = {"sudo", "asdcontrol", device, "--", step, NULL};
  if (run_cmd_capture(set_argv, NULL, 0) != 0) {
    if (cache_path[0]) unlink(cache_path);
    if (!find_apple_device(cache_path, device, sizeof(device))) {
      fprintf(stderr, "No Apple Display HID device found\n");
      return 1;
    }
    if (run_cmd_capture(set_argv, NULL, 0) != 0) return 1;
  }

  if (!no_osd) {
    int pct = 0;
    if (read_current_brightness(device, &pct)) {
      char pstr[16];
      snprintf(pstr, sizeof(pstr), "%d", pct);
      char *osd[] = {"omarchy-osd", "-i", "brightness", "-p", pstr, NULL};
      run_cmd_capture(osd, NULL, 0);
    }
  }
  return 0;
}
