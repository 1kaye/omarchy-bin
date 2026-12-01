#include "common.h"
#include <time.h>

static char cache_dir[320];
static char cache_file[512];

static void cache_unavailable(void) {
  mkdir_p(cache_dir);
  FILE *fp = fopen(cache_file, "w");
  if (fp) {
    fprintf(fp, "unavailable %lld\n", (long long)time(NULL));
    fclose(fp);
  }
}

static bool detect_bus(const char *monitor, char *out_bus, size_t out_sz) {
  out_bus[0] = '\0';
  char *argv[] = {"ddcutil", "--skip-ddc-checks", "detect", "--brief", NULL};
  char buf[8192];
  if (run_cmd_capture(argv, buf, sizeof(buf)) != 0) return false;

  char cur_bus[32] = "";
  char *sp = NULL;
  for (char *line = strtok_r(buf, "\n", &sp); line; line = strtok_r(NULL, "\n", &sp)) {
    if (strstr(line, "I2C bus:")) {
      char *i2c = strstr(line, "/i2c-");
      if (i2c) {
        i2c += 5;
        size_t i = 0;
        while (isdigit((unsigned char)i2c[i]) && i + 1 < sizeof(cur_bus)) {
          cur_bus[i] = i2c[i];
          i++;
        }
        cur_bus[i] = '\0';
      }
    } else if (strstr(line, "DRM connector:")) {
      char *last = strrchr(line, ' ');
      const char *conn = last ? last + 1 : line;
      if (strncmp(conn, "card", 4) == 0) {
        const char *dash = strchr(conn, '-');
        if (dash) conn = dash + 1;
      }
      if (strcmp(conn, monitor) == 0 && cur_bus[0]) {
        snprintf(out_bus, out_sz, "%s", cur_bus);
        return true;
      }
      cur_bus[0] = '\0';
    }
  }
  return false;
}

static bool find_bus(const char *monitor, char *out_bus, size_t out_sz) {
  char line[128] = "", f1[64] = "", f2[64] = "";
  if (read_small_file(cache_file, line, sizeof(line))) {
    sscanf(line, "%63s %63s", f1, f2);
  }

  if (strcmp(f1, "unavailable") == 0) {
    long long now = (long long)time(NULL);
    if (is_numeric(f2) && now - atoll(f2) < 60) return false;
    f1[0] = '\0';
    unlink(cache_file);
  }

  if (!f1[0]) {
    if (!detect_bus(monitor, f1, sizeof(f1)) || !is_numeric(f1)) {
      cache_unavailable();
      return false;
    }
    mkdir_p(cache_dir);
    FILE *fp = fopen(cache_file, "w");
    if (fp) {
      fprintf(fp, "%s\n", f1);
      fclose(fp);
    }
  }

  snprintf(out_bus, out_sz, "%s", f1);
  return true;
}

static bool read_vcp(const char *bus, int *out_cur, int *out_max) {
  char *argv[] = {"ddcutil", "--bus", (char *)bus, "--skip-ddc-checks",
                  "getvcp", "10", "--brief", NULL};
  char buf[1024];
  if (run_cmd_capture(argv, buf, sizeof(buf)) != 0) return false;

  char *sp = NULL;
  for (char *line = strtok_r(buf, "\n", &sp); line; line = strtok_r(NULL, "\n", &sp)) {
    char t1[16], t2[16], t3[16], t4[32], t5[32];
    if (sscanf(line, "%15s %15s %15s %31s %31s", t1, t2, t3, t4, t5) == 5) {
      if (strcmp(t1, "VCP") == 0 && strcmp(t2, "10") == 0 &&
          strcmp(t3, "C") == 0 && is_numeric(t4) && is_numeric(t5)) {
        int c = atoi(t4), m = atoi(t5);
        if (m > 0) {
          *out_cur = c;
          *out_max = m;
          return true;
        }
      }
    }
  }
  return false;
}

static bool read_brightness(const char *monitor, char *out_bus, size_t bus_sz,
                            int *out_cur, int *out_max) {
  char line[128] = "", cb[64] = "", cm[64] = "";
  if (read_small_file(cache_file, line, sizeof(line))) {
    sscanf(line, "%63s %63s", cb, cm);
  }
  if (!find_bus(monitor, out_bus, bus_sz)) return false;
  if (!read_vcp(out_bus, out_cur, out_max)) {
    if (is_numeric(cb) && is_numeric(cm)) unlink(cache_file);
    else cache_unavailable();
    return false;
  }
  mkdir_p(cache_dir);
  FILE *fp = fopen(cache_file, "w");
  if (fp) {
    fprintf(fp, "%s %d %lld\n", out_bus, *out_max, (long long)time(NULL));
    fclose(fp);
  }
  return true;
}

int main(int argc, char **argv) {
  if (argc < 2 || !argv[1][0]) return 1;
  const char *monitor = argv[1];
  const char *step = (argc >= 3) ? argv[2] : "";

  const char *rdir = getenv("XDG_RUNTIME_DIR");
  if (!rdir || !rdir[0]) rdir = "/tmp";
  snprintf(cache_dir, sizeof(cache_dir), "%.240s/omarchy-brightness-display-ddc", rdir);

  char cname[128];
  size_t ci = 0;
  for (const char *p = monitor; *p && ci + 1 < sizeof(cname); p++) {
    unsigned char c = (unsigned char)*p;
    cname[ci++] = (isalnum(c) || c == '_' || c == '.' || c == '-') ? (char)c : '_';
  }
  cname[ci] = '\0';
  snprintf(cache_file, sizeof(cache_file), "%s/%s.bus", cache_dir, cname);

  char bus[64] = "";
  int cur = 0, maxv = 0;

  if (!step[0]) {
    if (!read_brightness(monitor, bus, sizeof(bus), &cur, &maxv)) return 1;
    int pct = (cur * 100 + maxv / 2) / maxv;
    printf("%d\n", pct);
    return 0;
  }

  int target = 0;
  size_t slen = strlen(step);
  if (step[0] == '+' && slen >= 3 && step[slen - 1] == '%') {
    char num[32];
    if (slen - 2 >= sizeof(num)) return 1;
    memcpy(num, step + 1, slen - 2);
    num[slen - 2] = '\0';
    if (!is_numeric(num)) return 1;
    if (!read_brightness(monitor, bus, sizeof(bus), &cur, &maxv)) return 1;
    int pct = (cur * 100 + maxv / 2) / maxv;
    int amt = atoi(num);
    target = (amt == 5 && pct < 5) ? (pct + 1) : (pct + amt);
  } else if (slen >= 3 && step[slen - 2] == '%' && step[slen - 1] == '-') {
    char num[32];
    if (slen - 2 >= sizeof(num)) return 1;
    memcpy(num, step, slen - 2);
    num[slen - 2] = '\0';
    if (!is_numeric(num)) return 1;
    if (!read_brightness(monitor, bus, sizeof(bus), &cur, &maxv)) return 1;
    int pct = (cur * 100 + maxv / 2) / maxv;
    int amt = atoi(num);
    target = (amt == 5 && pct <= 5) ? (pct - 1) : (pct - amt);
  } else if (slen >= 2 && step[slen - 1] == '%') {
    char num[32];
    if (slen - 1 >= sizeof(num)) return 1;
    memcpy(num, step, slen - 1);
    num[slen - 1] = '\0';
    if (!is_numeric(num)) return 1;
    target = atoi(num);

    bool fresh = false;
    char line[128] = "", cb[64] = "", cm[64] = "", ct[64] = "";
    if (read_small_file(cache_file, line, sizeof(line)) &&
        sscanf(line, "%63s %63s %63s", cb, cm, ct) == 3 &&
        is_numeric(cb) && is_numeric(cm) && is_numeric(ct)) {
      int mv = atoi(cm);
      long long ts = atoll(ct);
      long long now = (long long)time(NULL);
      if (mv > 0 && ts <= now && now - ts < 10) {
        snprintf(bus, sizeof(bus), "%s", cb);
        maxv = mv;
        fresh = true;
      }
    }
    if (!fresh && !read_brightness(monitor, bus, sizeof(bus), &cur, &maxv)) return 1;
  } else {
    return 1;
  }

  if (target < 1) target = 1;
  if (target > 100) target = 100;
  int raw_target = (target * maxv + 50) / 100;

  char raw_str[32];
  snprintf(raw_str, sizeof(raw_str), "%d", raw_target);
  char *set_argv[] = {"ddcutil", "--bus", bus, "--skip-ddc-checks", "--noverify",
                      "setvcp", "10", raw_str, NULL};
  if (run_cmd_capture(set_argv, NULL, 0) != 0) {
    unlink(cache_file);
    return 1;
  }
  printf("%d\n", target);
  return 0;
}
