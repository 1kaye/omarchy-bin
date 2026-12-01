#include "common.h"
#include <regex.h>

typedef struct {
  char dir[512];
  char description[256];
  char sink_pattern[256];
  char match_command[128];
  char match_dmi[16][128];
  int dmi_count;
  char match_sku[16][128];
  int sku_count;
} TuningDef;

static char tunings_dir[512];
static char config_home[512];
static char host_config[640];
static char host_source[640];
static char fragment[640];
static char fragment_dir[640];
static char unit_path[640];
static char unit_source[640];
static char stale_daemon[640];
static char stale_wireplumber[640];
static char stale_shared[640];

static const char *unit_name = "omarchy-speaker-tuning.service";
static const char *sink_name = "omarchy_speaker_tuning";

static void strip_quotes_into(const char *src, char *dst, size_t sz) {
  while (*src && isspace((unsigned char)*src)) src++;
  size_t len = strlen(src);
  while (len > 0 && isspace((unsigned char)src[len - 1])) len--;
  if (len >= 2 && ((src[0] == '"' && src[len - 1] == '"') ||
                   (src[0] == '\'' && src[len - 1] == '\''))) {
    src++;
    len -= 2;
  }
  if (len >= sz) len = sz - 1;
  memcpy(dst, src, len);
  dst[len] = '\0';
}

static void parse_array_or_scalar(const char *rhs, char arr[][128], int *count, int max_n) {
  *count = 0;
  while (*rhs && isspace((unsigned char)*rhs)) rhs++;
  if (*rhs != '(') {
    char single[128];
    strip_quotes_into(rhs, single, sizeof(single));
    if (single[0] && *count < max_n) {
      snprintf(arr[(*count)++], 128, "%s", single);
    }
    return;
  }
  rhs++;
  while (*rhs && *rhs != ')' && *count < max_n) {
    while (*rhs && (isspace((unsigned char)*rhs) || *rhs == '\n')) rhs++;
    if (*rhs == ')' || !*rhs) break;
    const char *start = rhs;
    size_t len = 0;
    if (*rhs == '"' || *rhs == '\'') {
      char q = *rhs++;
      start = rhs;
      while (*rhs && *rhs != q) rhs++;
      len = (size_t)(rhs - start);
      if (*rhs == q) rhs++;
    } else {
      while (*rhs && !isspace((unsigned char)*rhs) && *rhs != ')') rhs++;
      len = (size_t)(rhs - start);
    }
    if (len > 0) {
      if (len >= 128) len = 127;
      memcpy(arr[*count], start, len);
      arr[*count][len] = '\0';
      (*count)++;
    }
  }
}

static bool load_tuning_conf(const char *dir, TuningDef *td) {
  memset(td, 0, sizeof(*td));
  snprintf(td->dir, sizeof(td->dir), "%s", dir);

  char conf[600];
  snprintf(conf, sizeof(conf), "%s/tuning.conf", dir);
  FILE *fp = fopen(conf, "r");
  if (!fp) return false;

  char line[1024];
  while (fgets(line, sizeof(line), fp)) {
    size_t l = strlen(line);
    while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = '\0';
    const char *s = line;
    while (*s && isspace((unsigned char)*s)) s++;
    if (!*s || *s == '#') continue;

    if (strncmp(s, "description=", 12) == 0) {
      strip_quotes_into(s + 12, td->description, sizeof(td->description));
    } else if (strncmp(s, "sink_pattern=", 13) == 0) {
      strip_quotes_into(s + 13, td->sink_pattern, sizeof(td->sink_pattern));
    } else if (strncmp(s, "match_command=", 14) == 0) {
      strip_quotes_into(s + 14, td->match_command, sizeof(td->match_command));
    } else if (strncmp(s, "match_dmi=", 10) == 0) {
      parse_array_or_scalar(s + 10, td->match_dmi, &td->dmi_count, 16);
    } else if (strncmp(s, "match_sku=", 10) == 0) {
      parse_array_or_scalar(s + 10, td->match_sku, &td->sku_count, 16);
    }
  }
  fclose(fp);
  return true;
}

static bool audio_server_running(void) {
  char *a[] = {"pactl", "info", NULL};
  return run_cmd_capture(a, NULL, 0) == 0;
}

static bool sink_matching(const char *pattern, char *out, size_t out_sz) {
  out[0] = '\0';
  regex_t re;
  if (regcomp(&re, pattern, REG_EXTENDED | REG_NOSUB) != 0) return false;

  char *a[] = {"pactl", "list", "sinks", "short", NULL};
  char *s = NULL;
  bool found = false;
  if (run_cmd_alloc(a, 0, true, &s) == 0 && s) {
    char *sp = NULL;
    for (char *line = strtok_r(s, "\n", &sp); line; line = strtok_r(NULL, "\n", &sp)) {
      char c1[32], c2[256];
      if (sscanf(line, "%31s %255s", c1, c2) == 2 &&
          regexec(&re, c2, 0, NULL, 0) == 0) {
        snprintf(out, out_sz, "%s", c2);
        found = true;
        break;
      }
    }
  }
  free(s);
  regfree(&re);
  return found;
}

static bool wait_for_sink(const char *pattern, int tries, double delay_s,
                          char *out, size_t out_sz) {
  for (int t = 0; t < tries; t++) {
    if (sink_matching(pattern, out, out_sz)) return true;
    if (t + 1 < tries) usleep((useconds_t)(delay_s * 1000000.0));
  }
  return false;
}

static bool sku_matches(const TuningDef *td) {
  char sku[128] = "";
  if (!read_small_file("/sys/class/dmi/id/product_sku", sku, sizeof(sku)) || !sku[0]) {
    return false;
  }
  for (int i = 0; i < td->sku_count; i++) {
    if (strcasecmp(sku, td->match_sku[i]) == 0) return true;
  }
  return false;
}

static bool dmi_matches(const TuningDef *td) {
  for (int i = 0; i < td->dmi_count; i++) {
    char *a[] = {"omarchy-hw-match", (char *)td->match_dmi[i], NULL};
    if (run_cmd_capture(a, NULL, 0) == 0) return true;
  }
  return false;
}

static bool tuning_match(TuningDef *out_td) {
  DIR *d = opendir(tunings_dir);
  if (!d) return false;
  struct dirent *ent;
  char names[64][128];
  int n = 0;
  while ((ent = readdir(d)) != NULL && n < 64) {
    if (ent->d_name[0] == '.') continue;
    snprintf(names[n++], sizeof(names[0]), "%.127s", ent->d_name);
  }
  closedir(d);

  /* Sort directory entries for deterministic matching like bash globbing */
  for (int i = 0; i < n; i++) {
    for (int j = i + 1; j < n; j++) {
      if (strcmp(names[i], names[j]) > 0) {
        char tmp[128];
        memcpy(tmp, names[i], sizeof(tmp));
        memcpy(names[i], names[j], sizeof(tmp));
        memcpy(names[j], tmp, sizeof(tmp));
      }
    }
  }

  for (int i = 0; i < n; i++) {
    char dir[512], conf[600];
    snprintf(dir, sizeof(dir), "%.380s/%s", tunings_dir, names[i]);
    snprintf(conf, sizeof(conf), "%s/tuning.conf", dir);
    if (!file_exists(conf)) continue;

    TuningDef td;
    if (!load_tuning_conf(dir, &td)) continue;
    if (!td.sink_pattern[0]) continue;

    bool ok = false;
    if (td.match_command[0]) {
      char *cmd[] = {"bash", "-c", "source \"$1\" && \"$2\"", "_", conf,
                     td.match_command, NULL};
      ok = (run_cmd_capture(cmd, NULL, 0) == 0);
    } else if (td.sku_count > 0) {
      ok = sku_matches(&td);
    } else if (td.dmi_count > 0) {
      ok = dmi_matches(&td);
    }

    if (ok) {
      *out_td = td;
      return true;
    }
  }
  return false;
}

static bool tuned_hardware_sink(char *out, size_t out_sz) {
  TuningDef td;
  if (!tuning_match(&td) || !td.sink_pattern[0]) return false;
  return sink_matching(td.sink_pattern, out, out_sz);
}

static bool tuning_present(void) {
  char *a[] = {"pactl", "list", "sinks", "short", NULL};
  char *s = NULL;
  bool found = false;
  if (run_cmd_alloc(a, 0, true, &s) == 0 && s) {
    char *sp = NULL;
    for (char *line = strtok_r(s, "\n", &sp); line; line = strtok_r(NULL, "\n", &sp)) {
      char c1[32], c2[256];
      if (sscanf(line, "%31s %255s", c1, c2) == 2 && strcmp(c2, sink_name) == 0) {
        found = true;
        break;
      }
    }
  }
  free(s);
  return found;
}

static void move_apps_to(const char *target) {
  char *a[] = {"pactl", "list", "sink-inputs", NULL};
  char *s = NULL;
  if (run_cmd_alloc(a, 0, true, &s) == 0 && s) {
    char id[64] = "";
    char *sp = NULL;
    for (char *line = strtok_r(s, "\n", &sp); line; line = strtok_r(NULL, "\n", &sp)) {
      if (strncmp(line, "Sink Input #", 12) == 0) {
        snprintf(id, sizeof(id), "%.63s", line + 12);
      } else if (id[0]) {
        const char *pos = strstr(line, "application.name = \"");
        if (pos) {
          pos += 20;
          size_t len = strlen(pos);
          if (len > 0 && pos[len - 1] == '"') len--;
          if (!(len == 11 && strncmp(pos, "EasyEffects", 11) == 0)) {
            char *mv[] = {"pactl", "move-sink-input", id, (char *)target, NULL};
            run_cmd_capture(mv, NULL, 0);
          }
          id[0] = '\0';
        }
      }
    }
  }
  free(s);
}

static void tuning_downstream_sink(char *out, size_t out_sz) {
  out[0] = '\0';
  char *a[] = {"omarchy-audio-output-sink", (char *)sink_name, NULL};
  run_cmd_capture(a, out, out_sz);
}

static bool easyeffects_running(void) {
  char *a[] = {"pactl", "list", "sinks", "short", NULL};
  char *s = NULL;
  bool found = false;
  if (run_cmd_alloc(a, 0, true, &s) == 0 && s) {
    char *sp = NULL;
    for (char *line = strtok_r(s, "\n", &sp); line; line = strtok_r(NULL, "\n", &sp)) {
      char c1[32], c2[256];
      if (sscanf(line, "%31s %255s", c1, c2) == 2 &&
          strcmp(c2, "easyeffects_sink") == 0) {
        found = true;
        break;
      }
    }
  }
  free(s);
  if (found) return true;

  char uid_s[32];
  snprintf(uid_s, sizeof(uid_s), "%u", (unsigned)getuid());
  char *pg[] = {"pgrep", "-u", uid_s, "-x", "easyeffects", NULL};
  if (run_cmd_capture(pg, NULL, 0) == 0) return true;

  char *sc[] = {"systemctl", "--user", "is-active", "--quiet", "easyeffects.service", NULL};
  return run_cmd_capture(sc, NULL, 0) == 0;
}

static void drop_stale_daemon_config(void) {
  if (!path_exists(stale_daemon) && !path_exists(stale_wireplumber)) return;
  unlink(stale_daemon);
  unlink(stale_wireplumber);
  char *ra[] = {"omarchy-restart-audio", NULL};
  run_cmd_capture(ra, NULL, 0);
  for (int i = 0; i < 40; i++) {
    if (audio_server_running()) break;
    usleep(250000);
  }
}

static bool systemctl_is_active(const char *u) {
  char *a[] = {"systemctl", "--user", "is-active", "--quiet", (char *)u, NULL};
  return run_cmd_capture(a, NULL, 0) == 0;
}

static bool systemctl_is_enabled(const char *u) {
  char *a[] = {"systemctl", "--user", "is-enabled", "--quiet", (char *)u, NULL};
  return run_cmd_capture(a, NULL, 0) == 0;
}

static void cleanup_installed_tuning(void) {
  char *dis[] = {"systemctl", "--user", "disable", "--now", (char *)unit_name, NULL};
  char *dr[] = {"systemctl", "--user", "daemon-reload", NULL};
  run_cmd_capture(dis, NULL, 0);
  unlink(fragment);
  unlink(host_config);
  unlink(unit_path);
  run_cmd_capture(dr, NULL, 0);
}

static char *render_filter_chain(const char *src_path, const char *speaker_sink,
                                 const char *out_tmp_template, char *out_path,
                                 size_t out_sz) {
  FILE *in = fopen(src_path, "r");
  if (!in) return NULL;
  snprintf(out_path, out_sz, "%s", out_tmp_template);
  int fd = mkstemp(out_path);
  if (fd < 0) {
    fclose(in);
    return NULL;
  }
  FILE *out = fdopen(fd, "w");
  if (!out) {
    close(fd);
    unlink(out_path);
    fclose(in);
    return NULL;
  }

  const char *needle = "@SPEAKER_SINK@";
  size_t nlen = strlen(needle);
  char line[2048];
  while (fgets(line, sizeof(line), in)) {
    const char *p = line;
    const char *hit;
    while ((hit = strstr(p, needle)) != NULL) {
      fwrite(p, 1, (size_t)(hit - p), out);
      fputs(speaker_sink, out);
      p = hit + nlen;
    }
    fputs(p, out);
  }
  fclose(in);
  fclose(out);
  chmod(out_path, 0644);
  return out_path;
}

int main(int argc, char **argv) {
  const char *opath = getenv("OMARCHY_PATH");
  if (!opath || !opath[0]) opath = "/usr/share/omarchy";
  const char *ch = getenv("XDG_CONFIG_HOME");
  if (ch && ch[0]) snprintf(config_home, sizeof(config_home), "%s", ch);
  else snprintf(config_home, sizeof(config_home), "%s/.config", get_home());

  snprintf(tunings_dir, sizeof(tunings_dir), "%.450s/default/audio/tunings", opath);
  snprintf(host_config, sizeof(host_config), "%.500s/pipewire/omarchy-speaker-tuning.conf",
           config_home);
  snprintf(host_source, sizeof(host_source), "%.450s/default/audio/filter-chain-host.conf",
           opath);
  snprintf(fragment_dir, sizeof(fragment_dir), "%.500s/pipewire/omarchy-speaker-tuning.conf.d",
           config_home);
  snprintf(fragment, sizeof(fragment), "%s/90-tuning.conf", fragment_dir);
  snprintf(unit_path, sizeof(unit_path), "%.500s/systemd/user/%s", config_home, unit_name);
  snprintf(unit_source, sizeof(unit_source), "%.450s/default/systemd/user/%s", opath, unit_name);

  snprintf(stale_daemon, sizeof(stale_daemon),
           "%.500s/pipewire/pipewire.conf.d/90-omarchy-speaker-tuning.conf", config_home);
  snprintf(stale_wireplumber, sizeof(stale_wireplumber),
           "%.500s/wireplumber/wireplumber.conf.d/90-omarchy-speaker-tuning.conf",
           config_home);
  snprintf(stale_shared, sizeof(stale_shared),
           "%.500s/pipewire/filter-chain.conf.d/90-omarchy-speaker-tuning.conf",
           config_home);

  int wait_tries = 20;
  double wait_delay = 0.5;
  const char *wt = getenv("OMARCHY_AUDIO_TUNING_WAIT_TRIES");
  if (wt && is_numeric(wt)) wait_tries = atoi(wt);
  const char *wd = getenv("OMARCHY_AUDIO_TUNING_WAIT_DELAY");
  if (wd && valid_float_str(wd)) wait_delay = strtod(wd, NULL);

  const char *action = (argc >= 2 && argv[1][0]) ? argv[1] : "status";
  bool force = (argc >= 3 && strcmp(argv[2], "--force") == 0);

  if (strcmp(action, "match") == 0) {
    TuningDef td;
    if (!tuning_match(&td)) return 1;
    printf("%s\n", td.dir);
    return 0;
  }

  if (strcmp(action, "fronted-sink") == 0) {
    if (!tuning_present()) return 1;
    char hs[256];
    if (!tuned_hardware_sink(hs, sizeof(hs))) return 1;
    printf("%s\n", hs);
    return 0;
  }

  if (strcmp(action, "status") == 0) {
    if (file_exists(fragment)) printf("Installed:    yes (%s)\n", fragment);
    else printf("Installed:    no\n");

    char hs[64] = "", he[64] = "";
    char *a1[] = {"systemctl", "--user", "is-active", (char *)unit_name, NULL};
    char *a2[] = {"systemctl", "--user", "is-enabled", (char *)unit_name, NULL};
    run_cmd_capture(a1, hs, sizeof(hs));
    run_cmd_capture(a2, he, sizeof(he));
    printf("Host service: %s (%s)\n", hs[0] ? hs : "inactive", he[0] ? he : "disabled");
    printf("Tuning sink:  %s\n", tuning_present() ? "present" : "absent");

    char ds[256] = "";
    char *gd[] = {"pactl", "get-default-sink", NULL};
    run_cmd_capture(gd, ds, sizeof(ds));
    printf("Default sink: %s\n", ds);

    TuningDef td;
    if (tuning_match(&td)) {
      const char *slash = strrchr(td.dir, '/');
      printf("Matches:      %s (%s)\n", td.description[0] ? td.description : "?",
             slash ? slash + 1 : td.dir);
    } else {
      printf("Matches:      nothing ships for this laptop\n");
    }
    return 0;
  }

  if (strcmp(action, "off") == 0) {
    if (!file_exists(fragment) && !file_exists(unit_path) &&
        !file_exists(stale_daemon) && !file_exists(stale_wireplumber) &&
        !file_exists(stale_shared)) {
      printf("No speaker tuning installed.\n");
      return 0;
    }

    char speakers[256] = "";
    tuned_hardware_sink(speakers, sizeof(speakers));

    cleanup_installed_tuning();
    unlink(stale_shared);
    rmdir(fragment_dir);
    drop_stale_daemon_config();

    for (int i = 0; i < 20; i++) {
      if (!tuning_present()) break;
      usleep(250000);
    }

    if (speakers[0]) {
      char *ss[] = {"pactl", "set-default-sink", speakers, NULL};
      run_cmd_capture(ss, NULL, 0);
      move_apps_to(speakers);
    }
    printf("Speaker tuning removed.\n");
    return 0;
  }

  if (strcmp(action, "on") == 0) {
    if (!dir_exists(tunings_dir)) {
      fprintf(stderr, "No tunings shipped at %s\n", tunings_dir);
      return 1;
    }

    TuningDef td;
    if (!tuning_match(&td)) {
      printf("No speaker tuning matches this laptop.\n");
      return 0;
    }

    char speaker_sink[256] = "";
    wait_for_sink(td.sink_pattern, wait_tries, wait_delay, speaker_sink, sizeof(speaker_sink));

    bool restarted_wp = false;
    if (!speaker_sink[0] && audio_server_running() &&
        systemctl_is_active("wireplumber.service")) {
      restarted_wp = true;
      char *tr[] = {"systemctl", "--user", "try-restart", "wireplumber.service", NULL};
      run_cmd_capture(tr, NULL, 0);
      wait_for_sink(td.sink_pattern, wait_tries, wait_delay, speaker_sink, sizeof(speaker_sink));
    }

    if (!speaker_sink[0]) {
      if (audio_server_running()) {
        fprintf(stderr, "A tuning applies to this laptop but no sink matching %s\n",
                td.sink_pattern);
        if (restarted_wp) {
          fprintf(stderr, "is present, even after restarting WirePlumber. Recover audio and re-run:\n");
        } else {
          fprintf(stderr, "is present. Recover audio and re-run:\n");
        }
        fprintf(stderr, "  omarchy restart audio && omarchy audio tuning on\n");
      } else {
        fprintf(stderr, "A tuning applies to this laptop but no audio server is running yet.\n"
                        "Re-run after login:\n  omarchy audio tuning on\n");
      }
      return 1;
    }

    if (easyeffects_running()) {
      fprintf(stderr,
              "EasyEffects is running. It moves any stream that follows the default sink to its\n"
              "own sink, so a tuning installed now would be bypassed.\n\n"
              "Stop it first:  systemctl --user disable --now easyeffects.service\n");
      return 1;
    }

    if (!path_exists("/usr/lib/lv2/lsp-plugins.lv2/limiter_stereo.ttl")) {
      fprintf(stderr, "lsp-plugins-lv2 is required for the tuning limiter.\n");
      return 1;
    }

    char fc_src[600], tmp_rendered[128];
    snprintf(fc_src, sizeof(fc_src), "%s/filter-chain.conf", td.dir);
    if (!render_filter_chain(fc_src, speaker_sink, "/tmp/omarchy-tuning.XXXXXX",
                             tmp_rendered, sizeof(tmp_rendered))) {
      return 1;
    }

    char cur_ds[256];
    tuning_downstream_sink(cur_ds, sizeof(cur_ds));
    if (!force && files_identical(tmp_rendered, fragment) &&
        files_identical(host_source, host_config) &&
        files_identical(unit_source, unit_path) &&
        systemctl_is_active(unit_name) && systemctl_is_enabled(unit_name) &&
        strcmp(cur_ds, speaker_sink) == 0) {
      unlink(tmp_rendered);
      printf("Speaker tuning already current: %s\n", td.description);
      return 0;
    }

    drop_stale_daemon_config();
    unlink(stale_shared);

    char pipewire_dir[560], systemd_dir[560];
    snprintf(pipewire_dir, sizeof(pipewire_dir), "%.500s/pipewire", config_home);
    snprintf(systemd_dir, sizeof(systemd_dir), "%.500s/systemd/user", config_home);
    mkdir_p(pipewire_dir);
    mkdir_p(fragment_dir);
    mkdir_p(systemd_dir);

    copy_file(host_source, host_config);
    copy_file(tmp_rendered, fragment);
    unlink(tmp_rendered);
    copy_file(unit_source, unit_path);

    char *dr[] = {"systemctl", "--user", "daemon-reload", NULL};
    char *en[] = {"systemctl", "--user", "enable", (char *)unit_name, NULL};
    char *rs[] = {"systemctl", "--user", "restart", (char *)unit_name, NULL};
    run_cmd_capture(dr, NULL, 0);
    run_cmd_capture(en, NULL, 0);
    run_cmd_capture(rs, NULL, 0);
    printf("Installed speaker tuning: %s\n", td.description);

    for (int i = 0; i < 40; i++) {
      if (tuning_present()) break;
      usleep(250000);
    }
    if (!tuning_present()) {
      cleanup_installed_tuning();
      fprintf(stderr, "Tuning sink never appeared, so it was removed. Audio is untouched.\n"
                      "Check: systemctl --user status %s\n", unit_name);
      return 1;
    }

    char downstream[256] = "";
    for (int i = 0; i < 20; i++) {
      tuning_downstream_sink(downstream, sizeof(downstream));
      if (strcmp(downstream, speaker_sink) == 0) break;
      usleep(250000);
    }
    if (strcmp(downstream, speaker_sink) != 0) {
      cleanup_installed_tuning();
      fprintf(stderr,
              "The tuning output linked to %s instead of\n"
              "%s, so it was removed rather than left tuning the wrong\n"
              "device. Audio is untouched.\n",
              downstream[0] ? downstream : "nothing", speaker_sink);
      return 1;
    }

    char *ss[] = {"pactl", "set-default-sink", (char *)sink_name, NULL};
    run_cmd_capture(ss, NULL, 0);
    move_apps_to(sink_name);

    printf("Speakers now play through the tuning.\n");
    return 0;
  }

  fprintf(stderr, "Usage: omarchy-audio-tuning <on|off|status|match|fronted-sink> [--force]\n");
  return 2;
}
