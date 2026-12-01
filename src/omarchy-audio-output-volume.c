#include "common.h"

static int get_volume_percent(const char *sink) {
  char *argv[] = {"pactl", "get-sink-volume", (char *)sink, NULL};
  char *out = NULL;
  int pct = -1;
  if (run_cmd_alloc(argv, 0, true, &out) == 0 && out) {
    char *nl = strchr(out, '\n');
    if (nl) *nl = '\0';
    char *pc = strchr(out, '%');
    if (pc && pc > out) {
      const char *start = pc - 1;
      while (start > out && isdigit((unsigned char)start[-1])) start--;
      if (isdigit((unsigned char)*start)) pct = atoi(start);
    }
  }
  free(out);
  return pct;
}

static bool get_volume_muted(const char *sink) {
  char *argv[] = {"pactl", "get-sink-mute", (char *)sink, NULL};
  char *out = NULL;
  bool muted = false;
  if (run_cmd_alloc(argv, 0, true, &out) == 0 && out) {
    if (strstr(out, "yes") != NULL) muted = true;
  }
  free(out);
  return muted;
}

int main(int argc, char **argv) {
  if (argc < 2 || !argv[1][0]) {
    printf("Usage: omarchy-audio-output-volume <raise|lower|mute-toggle|+N|-N>\n");
    return 1;
  }

  char sink[256] = "";
  char *gs[] = {"omarchy-audio-output-sink", NULL};
  run_cmd_capture(gs, sink, sizeof(sink));
  if (!sink[0]) {
    fprintf(stderr, "Could not resolve an audio sink to control.\n");
    return 1;
  }

  const char *action = argv[1];
  if (strcmp(action, "raise") == 0) action = "+5";
  else if (strcmp(action, "lower") == 0) action = "-5";

  const char *icon = "volume-high";
  int percent = 0;

  if (strcmp(action, "mute-toggle") == 0) {
    const char *rdir = getenv("XDG_RUNTIME_DIR");
    char deb_path[320];
    snprintf(deb_path, sizeof(deb_path), "%.240s/omarchy-audio-output-volume-mute-toggle.last",
             (rdir && rdir[0]) ? rdir : "/tmp");
    long long now_ms = monotonic_ms_now();
    char prev_s[64] = "";
    long long last_ms = 0;
    if (read_small_file(deb_path, prev_s, sizeof(prev_s)) && is_numeric(prev_s)) {
      last_ms = atoll(prev_s);
    }
    if (last_ms > 0 && now_ms >= last_ms && (now_ms - last_ms) < 250) {
      return 0;
    }
    FILE *fp = fopen(deb_path, "w");
    if (fp) {
      fprintf(fp, "%lld\n", now_ms);
      fclose(fp);
    }

    char *tog[] = {"pactl", "set-sink-mute", sink, "toggle", NULL};
    run_cmd_capture(tog, NULL, 0);

    int vp = get_volume_percent(sink);
    percent = (vp >= 0) ? vp : 0;
    if (get_volume_muted(sink) || percent == 0) icon = "volume-muted";
  } else if ((action[0] == '+' || action[0] == '-') && is_numeric(action + 1)) {
    int step = atoi(action + 1);
    int cur = get_volume_percent(sink);
    if (cur < 0) {
      fprintf(stderr, "Could not read volume for %s.\n", sink);
      return 1;
    }
    int next = (action[0] == '+') ? (cur + step) : (cur - step);
    if (next > 100) next = 100;
    if (next < 0) next = 0;

    char *unmute[] = {"pactl", "set-sink-mute", sink, "0", NULL};
    run_cmd_capture(unmute, NULL, 0);

    char vol_arg[16];
    snprintf(vol_arg, sizeof(vol_arg), "%d%%", next);
    char *sv[] = {"pactl", "set-sink-volume", sink, vol_arg, NULL};
    run_cmd_capture(sv, NULL, 0);

    percent = next;
    if (percent == 0) icon = "volume-muted";
  } else {
    printf("Unknown volume action: %s\n", action);
    return 1;
  }

  char pstr[16];
  snprintf(pstr, sizeof(pstr), "%d", percent);
  char *osd[] = {"omarchy-osd", "-i", (char *)icon, "-p", pstr, NULL};
  run_cmd_capture(osd, NULL, 0);
  return 0;
}
