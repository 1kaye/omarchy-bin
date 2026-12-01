#include "common.h"
#include <stdint.h>
#include <sys/file.h>

/*
 * Static C rewrite of /usr/share/omarchy/bin/omarchy-audio-mv7plus.
 * Controls Shure MV7+ (USB ID 14ed:1019) onboard DSP directly over /dev/hidraw*
 * with zero Python startup overhead.
 */

typedef enum {
  FMT_U8,
  FMT_U16X100,
  FMT_I16,
} FeatFmt;

typedef struct {
  const char *name;
  uint8_t prefix;
  uint8_t feat_hi;
  uint8_t feat_lo;
  FeatFmt fmt;
  double min_val;
  double max_val;
} FeatureDef;

static const FeatureDef FEATURES[] = {
    {"auto_level", 0x00, 0x01, 0x85, FMT_U8, 0, 1},
    {"gain_db", 0x00, 0x01, 0x02, FMT_U16X100, 0.0, 36.0},
    {"mute", 0x00, 0x01, 0x04, FMT_U8, 0, 1},
    {"hpf", 0x00, 0x01, 0x06, FMT_U8, 0, 2},
    {"limiter", 0x00, 0x01, 0x51, FMT_U8, 0, 1},
    {"compressor", 0x00, 0x01, 0x5C, FMT_U8, 0, 3},
    {"denoiser", 0x00, 0x01, 0x58, FMT_U8, 0, 1},
    {"popper_stopper", 0x00, 0x03, 0x81, FMT_U8, 0, 1},
    {"tone_pct", 0x00, 0x02, 0x04, FMT_I16, -100, 100},
    {"reverb_output", 0x00, 0x03, 0x82, FMT_U8, 0, 1},
    {"reverb_type", 0x00, 0x03, 0x83, FMT_U8, 0, 2},
    {"reverb_intensity", 0x00, 0x03, 0x84, FMT_U8, 0, 100},
    {"reverb_monitor", 0x00, 0x03, 0x85, FMT_U8, 0, 1},
    {"mic_level", 0x00, 0x01, 0x86, FMT_U8, 0, 100},
    {"playback_level", 0x03, 0x01, 0x86, FMT_U8, 0, 100},
};
#define NUM_FEATURES ((int)(sizeof(FEATURES) / sizeof(FEATURES[0])))

typedef struct {
  const char *name;
  double val;
} PresetItem;

static const PresetItem PRESET_NEUTRAL[] = {
    {"auto_level", 0}, {"mute", 0}, {"hpf", 0}, {"limiter", 0},
    {"compressor", 0}, {"denoiser", 0}, {"popper_stopper", 0}, {"tone_pct", 0},
    {"reverb_output", 0}, {"reverb_monitor", 0},
};

static const PresetItem PRESET_FACTORY[] = {
    {"mute", 0}, {"hpf", 0}, {"limiter", 0}, {"compressor", 0},
    {"denoiser", 0}, {"popper_stopper", 0}, {"tone_pct", 0}, {"reverb_output", 0},
    {"reverb_type", 0}, {"reverb_intensity", 0}, {"reverb_monitor", 0},
    {"mic_level", 100}, {"playback_level", 100}, {"auto_level", 1},
};

static const char *USAGE =
    "Usage: omarchy audio mv7plus [--json] <command> [args...]\n\n"
    "  status [--json]                         Show current MV7+ settings\n"
    "  mode [auto|manual]                      Show or set Auto Level / Manual mode\n"
    "  gain [0..36]                            Show or set manual gain in dB (0.5 dB steps)\n"
    "  tone [-100..100|dark|natural|bright]    Show or set tone (-100 to +100)\n"
    "  mute [on|off|toggle]                    Show, set, or toggle hardware mute\n"
    "  hpf [off|75|150]                        Show or set high-pass filter (off, 75 Hz, 150 Hz)\n"
    "  denoiser [on|off|toggle]                Show, set, or toggle Real-time Denoiser\n"
    "  popper [on|off|toggle]                  Show, set, or toggle Popper Stopper\n"
    "  limiter [on|off|toggle]                 Show, set, or toggle Limiter (manual mode)\n"
    "  compressor [off|light|medium|heavy]     Show or set Compressor (manual mode)\n"
    "  reverb [on|off|toggle]                  Show, set, or toggle Reverb output\n"
    "  reverb type [plate|hall|studio]         Show or set Reverb type\n"
    "  reverb intensity [0..100]               Show or set Reverb intensity (%)\n"
    "  reverb monitor [on|off|toggle]          Show, set, or toggle Direct Monitor reverb\n"
    "  monitor mic [0..100]                    Show or set headphone monitor Mic level (%)\n"
    "  monitor playback [0..100]               Show or set headphone monitor Playback level (%)\n"
    "  preset <neutral|factory>                Apply Neutral (DSP off) or Factory Defaults\n";

typedef struct {
  bool valid;
  int int_val;
  double dbl_val;
} FeatValue;

static int find_feature_idx(const char *name) {
  for (int i = 0; i < NUM_FEATURES; i++) {
    if (strcmp(FEATURES[i].name, name) == 0) return i;
  }
  return -1;
}

static bool find_mv7plus(char *out_dev, size_t out_sz) {
  DIR *d = opendir("/sys/class/hidraw");
  if (!d) return false;
  struct dirent *ent;
  char best[128] = "";
  while ((ent = readdir(d)) != NULL) {
    if (strncmp(ent->d_name, "hidraw", 6) != 0) continue;
    char uev[256], txt[2048];
    snprintf(uev, sizeof(uev), "/sys/class/hidraw/%.64s/device/uevent", ent->d_name);
    if (!read_small_file(uev, txt, sizeof(txt))) continue;
    for (char *p = txt; *p; p++) *p = (char)toupper((unsigned char)*p);
    if (strstr(txt, "000014ED:00001019") != NULL) {
      if (!best[0] || strcmp(ent->d_name, best) < 0) {
        snprintf(best, sizeof(best), "%.64s", ent->d_name);
      }
    }
  }
  closedir(d);
  if (!best[0]) return false;
  snprintf(out_dev, out_sz, "/dev/%s", best);
  return true;
}

static uint16_t crc16_ansi(const uint8_t *data, size_t len) {
  uint16_t crc = 0x0000;
  for (size_t i = 0; i < len; i++) {
    uint8_t b = data[i];
    for (int j = 0; j < 8; j++) {
      crc = ((crc ^ b) & 1) ? ((uint16_t)((crc >> 1) ^ 0xA001u)) : ((uint16_t)(crc >> 1));
      b >>= 1;
    }
  }
  return crc;
}

static void build_packet(uint8_t seq, uint8_t hdr, const uint8_t cmd[3],
                         const uint8_t *payload, size_t plen, uint8_t out[64]) {
  memset(out, 0, 64);
  uint8_t data_len = (uint8_t)(3 + plen + 2);
  uint8_t inner_len = (uint8_t)(8 + 3 + plen);
  uint8_t total_len = (uint8_t)(inner_len + 2);

  out[0] = 0x01;
  out[1] = total_len;
  out[2] = 0x11;
  out[3] = 0x22;
  out[4] = seq;
  out[5] = hdr;
  out[6] = 0x08;
  out[7] = data_len;
  out[8] = 0x70;
  out[9] = data_len;
  out[10] = cmd[0];
  out[11] = cmd[1];
  out[12] = cmd[2];
  if (plen > 0) memcpy(out + 13, payload, plen);

  uint16_t crc = crc16_ansi(out + 2, inner_len);
  out[2 + inner_len] = (uint8_t)((crc >> 8) & 0xFF);
  out[2 + inner_len + 1] = (uint8_t)(crc & 0xFF);
}

static bool parse_response(const uint8_t *buf, ssize_t len, uint8_t *out_pfx,
                           uint8_t *out_f0, uint8_t *out_f1,
                           const uint8_t **out_raw, size_t *out_raw_len) {
  if (len < 18 || buf[2] != 0x11 || buf[3] != 0x22) return false;
  uint8_t total_len = buf[1];
  if (total_len < 16 || (ssize_t)(total_len + 2) > len) return false;
  uint16_t crc_got = (uint16_t)(((uint16_t)buf[total_len] << 8) | buf[total_len + 1]);
  if (crc_got != crc16_ansi(buf + 2, (size_t)(total_len - 2))) return false;
  if (buf[10] != 0x03 || buf[11] != 0x02 || buf[12] != 0x02) return false;
  *out_pfx = buf[13];
  *out_f0 = buf[14];
  *out_f1 = buf[15];
  *out_raw = buf + 16;
  *out_raw_len = (size_t)(total_len - 16);
  return true;
}

static void hid_drain(int fd, int timeout_ms) {
  uint8_t buf[64];
  while (true) {
    struct pollfd pf = {.fd = fd, .events = POLLIN};
    if (poll(&pf, 1, timeout_ms) <= 0) break;
    ssize_t n = read(fd, buf, sizeof(buf));
    if (n <= 0) break;
  }
}

static bool hid_get_feat(int fd, uint8_t *seq, const FeatureDef *f, FeatValue *out) {
  memset(out, 0, sizeof(*out));
  hid_drain(fd, 5);

  const uint8_t cmd[3] = {0x01, 0x02, 0x02};
  const uint8_t payload[3] = {f->prefix, f->feat_hi, f->feat_lo};
  uint8_t pkt[64];
  build_packet((*seq)++, 0x03, cmd, payload, 3, pkt);
  if (write(fd, pkt, 64) != 64) return false;

  long long deadline = monotonic_ms_now() + 350;
  while (monotonic_ms_now() < deadline) {
    struct pollfd pf = {.fd = fd, .events = POLLIN};
    int pr = poll(&pf, 1, 40);
    if (pr <= 0) continue;
    uint8_t buf[64];
    ssize_t n = read(fd, buf, sizeof(buf));
    if (n <= 0) continue;
    uint8_t pfx = 0, f0 = 0, f1 = 0;
    const uint8_t *raw = NULL;
    size_t rlen = 0;
    if (parse_response(buf, n, &pfx, &f0, &f1, &raw, &rlen) &&
        pfx == f->prefix && f0 == f->feat_hi && f1 == f->feat_lo) {
      if (f->fmt == FMT_U8 && rlen >= 1) {
        out->valid = true;
        out->int_val = raw[0];
        return true;
      } else if (f->fmt == FMT_U16X100 && rlen >= 2) {
        uint16_t v = (uint16_t)(((uint16_t)raw[0] << 8) | raw[1]);
        out->valid = true;
        out->dbl_val = floor(((double)v / 100.0) * 10.0 + 0.5) / 10.0;
        return true;
      } else if (f->fmt == FMT_I16 && rlen >= 2) {
        int16_t v = (int16_t)(((uint16_t)raw[0] << 8) | raw[1]);
        out->valid = true;
        out->int_val = v;
        return true;
      }
    }
  }
  return false;
}

static bool hid_set_feat(int fd, uint8_t *seq, const FeatureDef *f, double value) {
  hid_drain(fd, 5);
  uint8_t payload[5];
  payload[0] = f->prefix;
  payload[1] = f->feat_hi;
  payload[2] = f->feat_lo;
  size_t plen = 4;

  if (f->fmt == FMT_U8) {
    int iv = (int)llround(value);
    if (iv < (int)f->min_val) iv = (int)f->min_val;
    if (iv > (int)f->max_val) iv = (int)f->max_val;
    payload[3] = (uint8_t)iv;
    plen = 4;
  } else if (f->fmt == FMT_U16X100) {
    double fv = value;
    if (fv < f->min_val) fv = f->min_val;
    if (fv > f->max_val) fv = f->max_val;
    fv = floor(fv * 2.0 + 0.5) / 2.0;
    uint16_t u = (uint16_t)llround(fv * 100.0);
    payload[3] = (uint8_t)((u >> 8) & 0xFF);
    payload[4] = (uint8_t)(u & 0xFF);
    plen = 5;
  } else {
    int iv = (int)llround(value);
    if (iv < (int)f->min_val) iv = (int)f->min_val;
    if (iv > (int)f->max_val) iv = (int)f->max_val;
    int16_t s = (int16_t)iv;
    uint16_t u = (uint16_t)s;
    payload[3] = (uint8_t)((u >> 8) & 0xFF);
    payload[4] = (uint8_t)(u & 0xFF);
    plen = 5;
  }

  const uint8_t cmd_set[3] = {0x02, 0x02, 0x02};
  const uint8_t cmd_cfm[3] = {0x01, 0x00, 0x00};
  uint8_t pkt[64];
  build_packet((*seq)++, 0x00, cmd_set, payload, plen, pkt);
  if (write(fd, pkt, 64) != 64) return false;
  build_packet((*seq)++, 0x03, cmd_cfm, NULL, 0, pkt);
  if (write(fd, pkt, 64) != 64) return false;

  for (int i = 0; i < 2; i++) {
    struct pollfd pf = {.fd = fd, .events = POLLIN};
    if (poll(&pf, 1, 40) > 0) {
      uint8_t sink[64];
      ssize_t rn = read(fd, sink, sizeof(sink));
      (void)rn;
    }
  }
  return true;
}

static int acquire_hid_lock(const char *path) {
  int fd = open(path, O_CREAT | O_WRONLY | O_NOFOLLOW, 0600);
  if (fd < 0) return -1;
  long long deadline = monotonic_ms_now() + 3000;
  while (true) {
    if (flock(fd, LOCK_EX | LOCK_NB) == 0) return fd;
    if ((errno != EACCES && errno != EAGAIN) || monotonic_ms_now() >= deadline) {
      close(fd);
      return -1;
    }
    usleep(50000);
  }
}

/* ---------- Formatting helpers ---------- */

static const char *fmt_bool_str(const FeatValue *v, char *buf, size_t sz) {
  if (!v->valid) return "unknown";
  if (v->int_val == 1) return "on";
  if (v->int_val == 0) return "off";
  snprintf(buf, sz, "%d", v->int_val);
  return buf;
}

static const char *fmt_mode_str(const FeatValue *v, char *buf, size_t sz) {
  if (!v->valid) return "unknown";
  if (v->int_val == 1) return "auto";
  if (v->int_val == 0) return "manual";
  snprintf(buf, sz, "%d", v->int_val);
  return buf;
}

static const char *fmt_gain_str(const FeatValue *v, char *buf, size_t sz) {
  if (!v->valid) return "unknown";
  snprintf(buf, sz, "%.1f dB", v->dbl_val);
  return buf;
}

static const char *fmt_hpf_str(const FeatValue *v, char *buf, size_t sz) {
  if (!v->valid) return "unknown";
  if (v->int_val == 0) return "off";
  if (v->int_val == 1) return "75 Hz";
  if (v->int_val == 2) return "150 Hz";
  snprintf(buf, sz, "%d", v->int_val);
  return buf;
}

static const char *fmt_comp_str(const FeatValue *v, char *buf, size_t sz) {
  if (!v->valid) return "unknown";
  if (v->int_val == 0) return "off";
  if (v->int_val == 1) return "light";
  if (v->int_val == 2) return "medium";
  if (v->int_val == 3) return "heavy";
  snprintf(buf, sz, "%d", v->int_val);
  return buf;
}

static const char *fmt_reverb_type_str(const FeatValue *v, char *buf, size_t sz) {
  if (!v->valid) return "unknown";
  if (v->int_val == 0) return "plate";
  if (v->int_val == 1) return "hall";
  if (v->int_val == 2) return "studio";
  snprintf(buf, sz, "%d", v->int_val);
  return buf;
}

static const char *fmt_tone_str(const FeatValue *v, char *buf, size_t sz) {
  if (!v->valid) return "unknown";
  if (v->int_val == 0) return "natural (0%)";
  if (v->int_val < 0) snprintf(buf, sz, "dark (%d%%)", v->int_val);
  else snprintf(buf, sz, "bright (+%d%%)", v->int_val);
  return buf;
}

static const char *fmt_pct_str(const FeatValue *v, char *buf, size_t sz) {
  if (!v->valid) return "unknown";
  snprintf(buf, sz, "%d%%", v->int_val);
  return buf;
}

static const char *fmt_feature(const char *name, const FeatValue *v, char *buf, size_t sz) {
  if (strcmp(name, "auto_level") == 0) return fmt_mode_str(v, buf, sz);
  if (strcmp(name, "gain_db") == 0) return fmt_gain_str(v, buf, sz);
  if (strcmp(name, "hpf") == 0) return fmt_hpf_str(v, buf, sz);
  if (strcmp(name, "compressor") == 0) return fmt_comp_str(v, buf, sz);
  if (strcmp(name, "tone_pct") == 0) return fmt_tone_str(v, buf, sz);
  if (strcmp(name, "reverb_type") == 0) return fmt_reverb_type_str(v, buf, sz);
  if (strcmp(name, "reverb_intensity") == 0 || strcmp(name, "mic_level") == 0 ||
      strcmp(name, "playback_level") == 0) {
    return fmt_pct_str(v, buf, sz);
  }
  return fmt_bool_str(v, buf, sz);
}

static void print_status(const char *dev, const FeatValue vals[NUM_FEATURES]) {
  char b[12][32];
  printf("Device:          Shure MV7+ (%s)\n", dev);
  printf("Mute:            %s\n", fmt_bool_str(&vals[find_feature_idx("mute")], b[0], 32));
  printf("Mode:            %s\n", fmt_mode_str(&vals[find_feature_idx("auto_level")], b[1], 32));
  printf("Manual Gain:     %s\n", fmt_gain_str(&vals[find_feature_idx("gain_db")], b[2], 32));
  printf("Tone:            %s\n", fmt_tone_str(&vals[find_feature_idx("tone_pct")], b[3], 32));
  printf("High-Pass:       %s\n", fmt_hpf_str(&vals[find_feature_idx("hpf")], b[4], 32));
  printf("Denoiser:        %s\n", fmt_bool_str(&vals[find_feature_idx("denoiser")], b[5], 32));
  printf("Popper Stopper:  %s\n", fmt_bool_str(&vals[find_feature_idx("popper_stopper")], b[6], 32));
  printf("Limiter:         %s\n", fmt_bool_str(&vals[find_feature_idx("limiter")], b[7], 32));
  printf("Compressor:      %s\n", fmt_comp_str(&vals[find_feature_idx("compressor")], b[8], 32));
  printf("Reverb:          %s (%s, %s, monitor %s)\n",
         fmt_bool_str(&vals[find_feature_idx("reverb_output")], b[9], 32),
         fmt_reverb_type_str(&vals[find_feature_idx("reverb_type")], b[10], 32),
         fmt_pct_str(&vals[find_feature_idx("reverb_intensity")], b[11], 32),
         fmt_bool_str(&vals[find_feature_idx("reverb_monitor")], b[0], 32));
  printf("Monitor Mix:     mic %s, playback %s\n",
         fmt_pct_str(&vals[find_feature_idx("mic_level")], b[1], 32),
         fmt_pct_str(&vals[find_feature_idx("playback_level")], b[2], 32));
}

static void print_json_state(const char *dev, const bool include[NUM_FEATURES],
                             const FeatValue vals[NUM_FEATURES]) {
  printf("{\"connected\":true,\"device\":");
  print_json_escaped(stdout, dev);
  printf(",\"state\":{");
  bool first = true;
  for (int i = 0; i < NUM_FEATURES; i++) {
    if (!include[i]) continue;
    if (!first) putchar(',');
    first = false;
    print_json_escaped(stdout, FEATURES[i].name);
    putchar(':');
    if (!vals[i].valid) printf("null");
    else if (FEATURES[i].fmt == FMT_U16X100) printf("%.1f", vals[i].dbl_val);
    else printf("%d", vals[i].int_val);
  }
  printf("}}\n");
}

static int emit_error(bool json_mode, const char *json_payload, const char *human_msg) {
  if (json_mode) printf("%s\n", json_payload);
  else fprintf(stderr, "omarchy-audio-mv7plus: %s\n", human_msg);
  return 1;
}

static bool parse_signed_int(const char *s, int lo, int hi, const char *label, int *out) {
  const char *p = s;
  if (*p == '-') p++;
  if (!is_numeric(p)) {
    fprintf(stderr, "omarchy-audio-mv7plus: %s must be an integer between %d and %d (got: %s)\n",
            label, lo, hi, s);
    return false;
  }
  int v = atoi(s);
  if (v < lo || v > hi) {
    fprintf(stderr, "omarchy-audio-mv7plus: %s must be between %d and %d (got: %s)\n",
            label, lo, hi, s);
    return false;
  }
  *out = v;
  return true;
}

static bool parse_percent_arg(const char *raw, const char *label, int *out) {
  char buf[64];
  snprintf(buf, sizeof(buf), "%s", raw);
  size_t l = strlen(buf);
  if (l > 0 && buf[l - 1] == '%') buf[l - 1] = '\0';
  return parse_signed_int(buf, 0, 100, label, out);
}

typedef enum {
  ACT_HELP,
  ACT_STATUS,
  ACT_READ_ONE,
  ACT_SET,
  ACT_TOGGLE,
  ACT_MONITOR_SUMMARY,
  ACT_PRESET,
} ActKind;

typedef struct {
  ActKind kind;
  const char *key;
  double val;
  const char *preset_name;
} Action;

static int parse_bool_act(const char *key, char **args, int n, const char *ctx,
                          Action *act) {
  if (n > 1) {
    fprintf(stderr, "omarchy-audio-mv7plus: too many arguments for %s\n", ctx);
    return 2;
  }
  if (n == 0) {
    act->kind = ACT_READ_ONE;
    act->key = key;
    return 0;
  }
  if (strcasecmp(args[0], "on") == 0 || strcmp(args[0], "1") == 0 ||
      strcasecmp(args[0], "true") == 0) {
    act->kind = ACT_SET;
    act->key = key;
    act->val = 1.0;
    return 0;
  }
  if (strcasecmp(args[0], "off") == 0 || strcmp(args[0], "0") == 0 ||
      strcasecmp(args[0], "false") == 0) {
    act->kind = ACT_SET;
    act->key = key;
    act->val = 0.0;
    return 0;
  }
  if (strcasecmp(args[0], "toggle") == 0) {
    act->kind = ACT_TOGGLE;
    act->key = key;
    return 0;
  }
  fprintf(stderr, "omarchy-audio-mv7plus: expected on, off, or toggle (got: %s)\n", args[0]);
  return 2;
}

int main(int argc, char **argv) {
  bool json_mode = false;
  char *pos[32];
  int npos = 0;
  bool after_sep = false;

  for (int i = 1; i < argc && npos < 32; i++) {
    if (!after_sep && strcmp(argv[i], "--") == 0) {
      after_sep = true;
      pos[npos++] = argv[i];
      continue;
    }
    if (!after_sep && strcmp(argv[i], "--json") == 0) {
      json_mode = true;
      continue;
    }
    pos[npos++] = argv[i];
  }

  int p0 = 0;
  if (npos > 0 && strcmp(pos[0], "--") == 0) p0 = 1;

  Action act;
  memset(&act, 0, sizeof(act));

  if (p0 >= npos) {
    act.kind = ACT_STATUS;
  } else {
    const char *cmd = pos[p0];
    char **rest = pos + p0 + 1;
    int nr = npos - p0 - 1;

    if (strcmp(cmd, "-h") == 0 || strcmp(cmd, "--help") == 0 || strcmp(cmd, "help") == 0) {
      act.kind = ACT_HELP;
    } else if (strcmp(cmd, "status") == 0) {
      if (nr > 0 && strcmp(rest[0], "--") == 0) { rest++; nr--; }
      if (nr > 0) {
        fprintf(stderr, "omarchy-audio-mv7plus: too many arguments for status\n");
        return 2;
      }
      act.kind = ACT_STATUS;
    } else if (strcmp(cmd, "mode") == 0) {
      if (nr > 1) { fprintf(stderr, "omarchy-audio-mv7plus: too many arguments for mode\n"); return 2; }
      if (nr == 0) { act.kind = ACT_READ_ONE; act.key = "auto_level"; }
      else if (strcasecmp(rest[0], "auto") == 0 || strcmp(rest[0], "1") == 0) {
        act.kind = ACT_SET; act.key = "auto_level"; act.val = 1;
      } else if (strcasecmp(rest[0], "manual") == 0 || strcmp(rest[0], "0") == 0) {
        act.kind = ACT_SET; act.key = "auto_level"; act.val = 0;
      } else {
        fprintf(stderr, "omarchy-audio-mv7plus: mode must be auto or manual (got: %s)\n", rest[0]);
        return 2;
      }
    } else if (strcmp(cmd, "gain") == 0) {
      if (nr > 1) { fprintf(stderr, "omarchy-audio-mv7plus: too many arguments for gain\n"); return 2; }
      if (nr == 0) { act.kind = ACT_READ_ONE; act.key = "gain_db"; }
      else {
        char cleaned[64];
        snprintf(cleaned, sizeof(cleaned), "%s", rest[0]);
        size_t l = strlen(cleaned);
        if (l >= 2 && strcasecmp(cleaned + l - 2, "db") == 0) cleaned[l - 2] = '\0';
        if (!valid_float_str(cleaned)) {
          fprintf(stderr, "omarchy-audio-mv7plus: gain must be a number between 0 and 36 dB (got: %s)\n", rest[0]);
          return 2;
        }
        double v = strtod(cleaned, NULL);
        if (v < 0.0 || v > 36.0) {
          fprintf(stderr, "omarchy-audio-mv7plus: gain must be between 0 and 36 dB (got: %s)\n", rest[0]);
          return 2;
        }
        act.kind = ACT_SET; act.key = "gain_db"; act.val = v;
      }
    } else if (strcmp(cmd, "tone") == 0) {
      if (nr > 0 && strcmp(rest[0], "--") == 0) { rest++; nr--; }
      if (nr > 1) { fprintf(stderr, "omarchy-audio-mv7plus: too many arguments for tone\n"); return 2; }
      if (nr == 0) { act.kind = ACT_READ_ONE; act.key = "tone_pct"; }
      else if (strcasecmp(rest[0], "dark") == 0) { act.kind = ACT_SET; act.key = "tone_pct"; act.val = -100; }
      else if (strcasecmp(rest[0], "natural") == 0 || strcasecmp(rest[0], "neutral") == 0) {
        act.kind = ACT_SET; act.key = "tone_pct"; act.val = 0;
      } else if (strcasecmp(rest[0], "bright") == 0) { act.kind = ACT_SET; act.key = "tone_pct"; act.val = 100; }
      else {
        char cleaned[64];
        const char *r = rest[0];
        if (r[0] == '+' && isdigit((unsigned char)r[1])) r++;
        snprintf(cleaned, sizeof(cleaned), "%s", r);
        size_t l = strlen(cleaned);
        if (l > 0 && cleaned[l - 1] == '%') cleaned[l - 1] = '\0';
        int iv = 0;
        if (!parse_signed_int(cleaned, -100, 100, "tone", &iv)) return 2;
        act.kind = ACT_SET; act.key = "tone_pct"; act.val = iv;
      }
    } else if (strcmp(cmd, "mute") == 0) {
      if (parse_bool_act("mute", rest, nr, "mute", &act) != 0) return 2;
    } else if (strcmp(cmd, "hpf") == 0) {
      if (nr > 1) { fprintf(stderr, "omarchy-audio-mv7plus: too many arguments for hpf\n"); return 2; }
      if (nr == 0) { act.kind = ACT_READ_ONE; act.key = "hpf"; }
      else if (strcasecmp(rest[0], "off") == 0 || strcmp(rest[0], "0") == 0) { act.kind = ACT_SET; act.key = "hpf"; act.val = 0; }
      else if (strcasecmp(rest[0], "75") == 0 || strcasecmp(rest[0], "75hz") == 0 || strcmp(rest[0], "1") == 0) {
        act.kind = ACT_SET; act.key = "hpf"; act.val = 1;
      } else if (strcasecmp(rest[0], "150") == 0 || strcasecmp(rest[0], "150hz") == 0 || strcmp(rest[0], "2") == 0) {
        act.kind = ACT_SET; act.key = "hpf"; act.val = 2;
      } else {
        fprintf(stderr, "omarchy-audio-mv7plus: hpf must be off, 75, or 150 (got: %s)\n", rest[0]);
        return 2;
      }
    } else if (strcmp(cmd, "denoiser") == 0) {
      if (parse_bool_act("denoiser", rest, nr, "denoiser", &act) != 0) return 2;
    } else if (strcmp(cmd, "popper") == 0 || strcmp(cmd, "popper-stopper") == 0) {
      if (parse_bool_act("popper_stopper", rest, nr, "popper", &act) != 0) return 2;
    } else if (strcmp(cmd, "limiter") == 0) {
      if (parse_bool_act("limiter", rest, nr, "limiter", &act) != 0) return 2;
    } else if (strcmp(cmd, "compressor") == 0) {
      if (nr > 1) { fprintf(stderr, "omarchy-audio-mv7plus: too many arguments for compressor\n"); return 2; }
      if (nr == 0) { act.kind = ACT_READ_ONE; act.key = "compressor"; }
      else if (strcasecmp(rest[0], "off") == 0 || strcmp(rest[0], "0") == 0) { act.kind = ACT_SET; act.key = "compressor"; act.val = 0; }
      else if (strcasecmp(rest[0], "light") == 0 || strcmp(rest[0], "1") == 0) { act.kind = ACT_SET; act.key = "compressor"; act.val = 1; }
      else if (strcasecmp(rest[0], "medium") == 0 || strcmp(rest[0], "2") == 0) { act.kind = ACT_SET; act.key = "compressor"; act.val = 2; }
      else if (strcasecmp(rest[0], "heavy") == 0 || strcmp(rest[0], "3") == 0) { act.kind = ACT_SET; act.key = "compressor"; act.val = 3; }
      else {
        fprintf(stderr, "omarchy-audio-mv7plus: compressor must be off, light, medium, or heavy (got: %s)\n", rest[0]);
        return 2;
      }
    } else if (strcmp(cmd, "reverb") == 0) {
      if (nr == 0) { act.kind = ACT_READ_ONE; act.key = "reverb_output"; }
      else if (strcasecmp(rest[0], "on") == 0 || strcasecmp(rest[0], "off") == 0 ||
               strcasecmp(rest[0], "toggle") == 0 || strcmp(rest[0], "0") == 0 ||
               strcmp(rest[0], "1") == 0 || strcasecmp(rest[0], "true") == 0 ||
               strcasecmp(rest[0], "false") == 0) {
        if (parse_bool_act("reverb_output", rest, nr, "reverb", &act) != 0) return 2;
      } else if (strcasecmp(rest[0], "type") == 0) {
        if (nr - 1 > 1) { fprintf(stderr, "omarchy-audio-mv7plus: too many arguments for reverb type\n"); return 2; }
        if (nr == 1) { act.kind = ACT_READ_ONE; act.key = "reverb_type"; }
        else if (strcasecmp(rest[1], "plate") == 0 || strcmp(rest[1], "0") == 0) { act.kind = ACT_SET; act.key = "reverb_type"; act.val = 0; }
        else if (strcasecmp(rest[1], "hall") == 0 || strcmp(rest[1], "1") == 0) { act.kind = ACT_SET; act.key = "reverb_type"; act.val = 1; }
        else if (strcasecmp(rest[1], "studio") == 0 || strcmp(rest[1], "2") == 0) { act.kind = ACT_SET; act.key = "reverb_type"; act.val = 2; }
        else {
          fprintf(stderr, "omarchy-audio-mv7plus: reverb type must be plate, hall, or studio (got: %s)\n", rest[1]);
          return 2;
        }
      } else if (strcasecmp(rest[0], "intensity") == 0) {
        if (nr - 1 > 1) { fprintf(stderr, "omarchy-audio-mv7plus: too many arguments for reverb intensity\n"); return 2; }
        if (nr == 1) { act.kind = ACT_READ_ONE; act.key = "reverb_intensity"; }
        else {
          int iv = 0;
          if (!parse_percent_arg(rest[1], "reverb intensity", &iv)) return 2;
          act.kind = ACT_SET; act.key = "reverb_intensity"; act.val = iv;
        }
      } else if (strcasecmp(rest[0], "monitor") == 0) {
        if (parse_bool_act("reverb_monitor", rest + 1, nr - 1, "reverb monitor", &act) != 0) return 2;
      } else {
        fprintf(stderr, "omarchy-audio-mv7plus: unknown reverb option: %s (expected on, off, toggle, type, intensity, or monitor)\n", rest[0]);
        return 2;
      }
    } else if (strcmp(cmd, "monitor") == 0) {
      if (nr == 0) { act.kind = ACT_MONITOR_SUMMARY; }
      else if (strcasecmp(rest[0], "mic") == 0) {
        if (nr - 1 > 1) { fprintf(stderr, "omarchy-audio-mv7plus: too many arguments for monitor mic\n"); return 2; }
        if (nr == 1) { act.kind = ACT_READ_ONE; act.key = "mic_level"; }
        else {
          int iv = 0;
          if (!parse_percent_arg(rest[1], "monitor mic level", &iv)) return 2;
          act.kind = ACT_SET; act.key = "mic_level"; act.val = iv;
        }
      } else if (strcasecmp(rest[0], "playback") == 0) {
        if (nr - 1 > 1) { fprintf(stderr, "omarchy-audio-mv7plus: too many arguments for monitor playback\n"); return 2; }
        if (nr == 1) { act.kind = ACT_READ_ONE; act.key = "playback_level"; }
        else {
          int iv = 0;
          if (!parse_percent_arg(rest[1], "monitor playback level", &iv)) return 2;
          act.kind = ACT_SET; act.key = "playback_level"; act.val = iv;
        }
      } else {
        fprintf(stderr, "omarchy-audio-mv7plus: monitor target must be mic or playback (got: %s)\n", rest[0]);
        return 2;
      }
    } else if (strcmp(cmd, "preset") == 0) {
      if (nr > 1) { fprintf(stderr, "omarchy-audio-mv7plus: too many arguments for preset\n"); return 2; }
      if (nr == 0 || (strcasecmp(rest[0], "neutral") != 0 && strcasecmp(rest[0], "factory") != 0)) {
        fprintf(stderr, "omarchy-audio-mv7plus: preset must be neutral or factory (got: %s)\n",
                nr ? rest[0] : "none");
        return 2;
      }
      act.kind = ACT_PRESET;
      act.preset_name = (strcasecmp(rest[0], "neutral") == 0) ? "neutral" : "factory";
    } else {
      fprintf(stderr, "omarchy-audio-mv7plus: unknown command: %s (try: omarchy audio mv7plus --help)\n", cmd);
      return 2;
    }
  }

  if (act.kind == ACT_HELP) {
    fputs(USAGE, stdout);
    return 0;
  }

  char dev[128];
  if (!find_mv7plus(dev, sizeof(dev))) {
    return emit_error(json_mode, "{\"connected\":false}", "No Shure MV7+ microphone connected.");
  }

  const char *rdir = getenv("XDG_RUNTIME_DIR");
  char lpath[320];
  if (rdir && dir_exists(rdir)) snprintf(lpath, sizeof(lpath), "%.250s/omarchy-mv7plus-hid.lock", rdir);
  else snprintf(lpath, sizeof(lpath), "/tmp/omarchy-mv7plus-hid-%u.lock", (unsigned)getuid());

  int lock_fd = acquire_hid_lock(lpath);
  if (lock_fd < 0) {
    return emit_error(json_mode, "{\"connected\":true,\"error\":\"HID device lock busy\"}",
                      "HID device lock busy");
  }

  int fd = open(dev, O_RDWR | O_NONBLOCK);
  if (fd < 0) {
    int err = errno;
    flock(lock_fd, LOCK_UN);
    close(lock_fd);
    if (err == EACCES || err == EPERM) {
      return emit_error(json_mode, "{\"connected\":true,\"error\":\"permission\"}",
                        "Cannot open MV7+ HID device. Check /etc/udev/rules.d/62-shure-mv7plus.rules.");
    }
    return emit_error(json_mode, "{\"connected\":false,\"error\":\"open failed\"}", strerror(err));
  }

  uint8_t seq = 1;
  FeatValue vals[NUM_FEATURES];
  bool include[NUM_FEATURES];
  memset(vals, 0, sizeof(vals));
  memset(include, 0, sizeof(include));
  bool ok = true;

  if (act.kind == ACT_STATUS) {
    int missing = 0;
    for (int i = 0; i < NUM_FEATURES; i++) {
      include[i] = true;
      if (!hid_get_feat(fd, &seq, &FEATURES[i], &vals[i])) missing++;
    }
    if (missing == NUM_FEATURES || (!json_mode && missing > 0)) ok = false;
  } else if (act.kind == ACT_READ_ONE) {
    int fi = find_feature_idx(act.key);
    include[fi] = true;
    ok = hid_get_feat(fd, &seq, &FEATURES[fi], &vals[fi]);
  } else if (act.kind == ACT_SET) {
    int fi = find_feature_idx(act.key);
    include[fi] = true;
    ok = hid_set_feat(fd, &seq, &FEATURES[fi], act.val);
    usleep(30000);
    if (ok) ok = hid_get_feat(fd, &seq, &FEATURES[fi], &vals[fi]);
  } else if (act.kind == ACT_TOGGLE) {
    int fi = find_feature_idx(act.key);
    include[fi] = true;
    FeatValue cur;
    ok = hid_get_feat(fd, &seq, &FEATURES[fi], &cur) &&
         (cur.int_val == 0 || cur.int_val == 1);
    if (ok) {
      ok = hid_set_feat(fd, &seq, &FEATURES[fi], (cur.int_val == 1) ? 0.0 : 1.0);
      usleep(30000);
      if (ok) ok = hid_get_feat(fd, &seq, &FEATURES[fi], &vals[fi]);
    }
  } else if (act.kind == ACT_MONITOR_SUMMARY) {
    int m1 = find_feature_idx("mic_level");
    int m2 = find_feature_idx("playback_level");
    include[m1] = include[m2] = true;
    ok = hid_get_feat(fd, &seq, &FEATURES[m1], &vals[m1]) &&
         hid_get_feat(fd, &seq, &FEATURES[m2], &vals[m2]);
  } else if (act.kind == ACT_PRESET) {
    const PresetItem *items = (strcmp(act.preset_name, "neutral") == 0) ? PRESET_NEUTRAL : PRESET_FACTORY;
    int nitems = (strcmp(act.preset_name, "neutral") == 0)
                     ? (int)(sizeof(PRESET_NEUTRAL) / sizeof(PRESET_NEUTRAL[0]))
                     : (int)(sizeof(PRESET_FACTORY) / sizeof(PRESET_FACTORY[0]));
    for (int i = 0; i < nitems; i++) {
      int fi = find_feature_idx(items[i].name);
      hid_set_feat(fd, &seq, &FEATURES[fi], items[i].val);
    }
    usleep(80000);
    int missing = 0;
    for (int i = 0; i < NUM_FEATURES; i++) {
      include[i] = true;
      if (!hid_get_feat(fd, &seq, &FEATURES[i], &vals[i])) missing++;
    }
    if (missing > 0) ok = false;
  }

  close(fd);
  flock(lock_fd, LOCK_UN);
  close(lock_fd);

  if (!ok) {
    return emit_error(json_mode, "{\"connected\":true,\"error\":\"MV7+ did not reply\"}",
                      "MV7+ did not reply");
  }

  if (json_mode) {
    print_json_state(dev, include, vals);
  } else if (act.kind == ACT_STATUS || act.kind == ACT_PRESET) {
    print_status(dev, vals);
  } else if (act.kind == ACT_MONITOR_SUMMARY) {
    char b1[32], b2[32];
    printf("mic %s, playback %s\n",
           fmt_pct_str(&vals[find_feature_idx("mic_level")], b1, 32),
           fmt_pct_str(&vals[find_feature_idx("playback_level")], b2, 32));
  } else {
    char buf[64];
    int fi = find_feature_idx(act.key);
    printf("%s\n", fmt_feature(act.key, &vals[fi], buf, sizeof(buf)));
  }

  return 0;
}
