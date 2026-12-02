#include "common.h"

static bool contains_ci(const char *hay, const char *needle) {
  size_t nlen = strlen(needle);
  for (const char *p = hay; *p; p++) {
    if (strncasecmp(p, needle, nlen) == 0) return true;
  }
  return false;
}

int main(int argc, char **argv) {
  char def_browser[256] = "";
  char *db_av[] = {"omarchy-cmd-default-browser", NULL};
  run_cmd_capture(db_av, def_browser, sizeof(def_browser));

  char dh[PATH_MAX], data_env[4096];
  xdg_data_home(dh, sizeof(dh));
  const char *dd = getenv("XDG_DATA_DIRS");
  snprintf(data_env, sizeof(data_env), "%s:%s", dh,
           (dd && dd[0]) ? dd : "/usr/local/share:/usr/share");

  char browser_exec[512] = "", browser_class[256] = "";
  if (def_browser[0]) {
    char *p = data_env;
    while (p) {
      char *col = strchr(p, ':');
      if (col) *col = '\0';
      if (*p) {
        char entry[PATH_MAX];
        snprintf(entry, sizeof(entry), "%s/applications/%s", p, def_browser);
        if (file_exists(entry)) {
          char *txt = read_file_alloc(entry, NULL);
          if (txt) {
            char *line = txt;
            while (line && *line) {
              char *nl = strchr(line, '\n');
              if (nl) *nl = '\0';
              size_t ll = strlen(line);
              if (ll > 0 && line[ll - 1] == '\r') line[--ll] = '\0';
              if (!browser_exec[0] && strncmp(line, "Exec=", 5) == 0) {
                const char *v = line + 5;
                const char *sp = strchr(v, ' ');
                size_t cl = sp ? (size_t)(sp - v) : strlen(v);
                if (cl >= sizeof(browser_exec)) cl = sizeof(browser_exec) - 1;
                memcpy(browser_exec, v, cl);
                browser_exec[cl] = '\0';
              } else if (!browser_class[0] &&
                         strncmp(line, "StartupWMClass=", 15) == 0) {
                snprintf(browser_class, sizeof(browser_class), "%s", line + 15);
              }
              if (browser_exec[0] && browser_class[0]) break;
              line = nl ? nl + 1 : NULL;
            }
            free(txt);
          }
          break;
        }
      }
      p = col ? col + 1 : NULL;
    }
  }

  if (!browser_exec[0]) {
    fprintf(stderr,
            "omarchy-launch-browser: no default browser found; set one with "
            "'omarchy default browser <browser>'\n");
    char *i1[] = {"omarchy-i18n", "browser.notFound", NULL};
    char *i2[] = {"omarchy-i18n", "browser.notFoundHint", NULL};
    char *t1 = NULL, *t2 = NULL;
    run_cmd_alloc(i1, 2000, false, &t1);
    run_cmd_alloc(i2, 2000, false, &t2);
    char *nav[] = {"omarchy-notification-send",
                   "-u",
                   "critical",
                   "-g",
                   "\xf3\xb0\x96\x9f",
                   t1 ? t1 : "browser.notFound",
                   t2 ? t2 : "browser.notFoundHint",
                   NULL};
    run_cmd_alloc(nav, 3000, false, NULL);
    free(t1);
    free(t2);
    return 1;
  }

  bool has_private = false;
  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--private") == 0) {
      has_private = true;
      break;
    }
  }

  const char *private_flag = "--private";
  if (has_private) {
    if (contains_ci(browser_exec, "ladybird")) {
      private_flag = "--temporary-profile";
    } else {
      char *help_av[] = {browser_exec, "--help", NULL};
      char *hout = NULL;
      run_cmd_alloc(help_av, 3000, false, &hout);
      if (hout && strstr(hout, "MOZ_LOG")) private_flag = "--private-window";
      else if (strstr(browser_exec, "edge")) private_flag = "--inprivate";
      else private_flag = "--incognito";
      free(hout);
    }
  }

  int npos = argc - 1;
  char **handoff_av = calloc((size_t)npos + 3, sizeof(char *));
  handoff_av[0] = "omarchy-cmd-browser-handoff";
  handoff_av[1] = browser_exec;
  for (int i = 1; i < argc; i++) {
    handoff_av[1 + i] =
        (strcmp(argv[i], "--private") == 0) ? (char *)private_flag : argv[i];
  }
  handoff_av[2 + npos] = NULL;

  int hrc = run_cmd_alloc(handoff_av, 3000, false, NULL);
  free(handoff_av);

  if (hrc != 0) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    char unit[96];
    snprintf(unit, sizeof(unit), "--unit=omarchy-browser-%lld%09ld",
             (long long)ts.tv_sec, ts.tv_nsec);

    char **sav = calloc((size_t)npos + 10, sizeof(char *));
    int si = 0;
    sav[si++] = "systemd-run";
    sav[si++] = "--user";
    sav[si++] = "--quiet";
    sav[si++] = "--collect";
    sav[si++] = unit;
    sav[si++] = "--property=StandardOutput=null";
    sav[si++] = "--property=StandardError=null";
    sav[si++] = "uwsm-app";
    sav[si++] = "--";
    sav[si++] = browser_exec;
    for (int i = 1; i < argc; i++) {
      sav[si++] =
          (strcmp(argv[i], "--private") == 0) ? (char *)private_flag : argv[i];
    }
    sav[si] = NULL;
    run_cmd_status(sav);
    free(sav);
  }

  const char *url = NULL;
  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--private") != 0) {
      url = argv[i];
      break;
    }
  }

  const char *hsig = getenv("HYPRLAND_INSTANCE_SIGNATURE");
  if (url && url[0] && hsig && hsig[0]) {
    char *edup = strdup(browser_exec);
    const char *bname = edup ? basename(edup) : browser_exec;
    char clean_base[128];
    snprintf(clean_base, sizeof(clean_base), "%s", bname);
    size_t cbl = strlen(clean_base);
    if (cbl > 7 && strcmp(clean_base + cbl - 7, "-stable") == 0) {
      clean_base[cbl - 7] = '\0';
    }
    free(edup);

    char guessed[160];
    snprintf(guessed, sizeof(guessed), "^%s.*$", clean_base);

    if (browser_class[0]) {
      char exact[280];
      snprintf(exact, sizeof(exact), "^%s$", browser_class);
      char *f1[] = {"omarchy-hyprland-focus-app", exact, NULL};
      if (run_cmd_alloc(f1, 2000, false, NULL) != 0) {
        char *f2[] = {"omarchy-hyprland-focus-app", guessed, NULL};
        run_cmd_alloc(f2, 2000, false, NULL);
      }
    } else {
      char *f2[] = {"omarchy-hyprland-focus-app", guessed, NULL};
      run_cmd_alloc(f2, 2000, false, NULL);
    }
  }
  return 0;
}
