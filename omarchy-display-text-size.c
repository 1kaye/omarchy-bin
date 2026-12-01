#include "common.h"

#define MIN_PX 9
#define MAX_PX 20
#define TERM_DEFAULT_PT 9
#define SHELL_DEFAULT_PX 12

static void usage(FILE *fp) {
  fprintf(fp,
          "Usage: omarchy-display-text-size [size|reset]\n"
          "  (no args)   print the current text size, GTK factor, and terminal size\n"
          "  <size>      set text size in px (%d–%d); shell + GTK + terminals together\n"
          "  reset       return all three to their defaults (12px / 1.0 / 9pt)\n",
          MIN_PX, MAX_PX);
}

static bool is_font_header(const char *line) {
  while (*line && isspace((unsigned char)*line)) line++;
  if (strncmp(line, "[font]", 6) != 0) return false;
  return line[6] == '\0' || isspace((unsigned char)line[6]) || line[6] == '#';
}

static bool is_any_header(const char *line) {
  while (*line && isspace((unsigned char)*line)) line++;
  return *line == '[';
}

static bool is_base_size_line(const char *line) {
  while (*line && isspace((unsigned char)*line)) line++;
  if (strncmp(line, "base-size", 9) != 0) return false;
  line += 9;
  while (*line && isspace((unsigned char)*line)) line++;
  return *line == '=';
}

static void current_base_size(const char *path, char *out, size_t out_sz) {
  out[0] = '\0';
  FILE *fp = fopen(path, "r");
  if (!fp) return;
  char line[512];
  bool in_font = false;
  while (fgets(line, sizeof(line), fp)) {
    if (is_any_header(line)) {
      in_font = is_font_header(line);
      continue;
    }
    if (in_font && is_base_size_line(line)) {
      char *eq = strchr(line, '=');
      if (eq) {
        char *v = eq + 1;
        while (*v && isspace((unsigned char)*v)) v++;
        char *hash = strchr(v, '#');
        if (hash) *hash = '\0';
        size_t l = strlen(v);
        while (l > 0 && isspace((unsigned char)v[l - 1])) v[--l] = '\0';
        snprintf(out, out_sz, "%s", v);
      }
      break;
    }
  }
  fclose(fp);
}

static void write_string_to_file(const char *path, const char *data) {
  FILE *fp = fopen(path, "w");
  if (!fp) return;
  fputs(data, fp);
  fclose(fp);
}

static void set_base_size(const char *path, int size) {
  char dir[640];
  snprintf(dir, sizeof(dir), "%s/.config/omarchy", get_home());
  mkdir_p(dir);

  if (!file_exists(path)) {
    FILE *fp = fopen(path, "w");
    if (fp) {
      fprintf(fp, "[font]\nbase-size = %d\n", size);
      fclose(fp);
    }
    return;
  }

  FILE *in = fopen(path, "r");
  if (!in) return;
  size_t cap = 8192, len = 0;
  char *buf = malloc(cap);
  if (!buf) {
    fclose(in);
    return;
  }
  buf[0] = '\0';

  char line[512];
  bool in_font = false, done = false;
  int nr = 0;
  while (fgets(line, sizeof(line), in)) {
    nr++;
    char extra[64] = "";
    if (is_any_header(line)) {
      if (in_font && !done) {
        snprintf(extra, sizeof(extra), "base-size = %d\n", size);
        done = true;
      }
      in_font = is_font_header(line);
    } else if (in_font && is_base_size_line(line)) {
      if (!done) {
        snprintf(line, sizeof(line), "base-size = %d\n", size);
        done = true;
      } else {
        continue;
      }
    }

    size_t add = strlen(extra) + strlen(line);
    if (len + add + 128 >= cap) {
      cap = (len + add + 128) * 2;
      char *nb = realloc(buf, cap);
      if (!nb) break;
      buf = nb;
    }
    if (extra[0]) {
      memcpy(buf + len, extra, strlen(extra));
      len += strlen(extra);
    }
    memcpy(buf + len, line, strlen(line));
    len += strlen(line);
    buf[len] = '\0';
  }
  fclose(in);

  if (in_font && !done) {
    len += (size_t)snprintf(buf + len, cap - len, "base-size = %d\n", size);
    done = true;
  }
  if (!done) {
    if (nr > 0) len += (size_t)snprintf(buf + len, cap - len, "\n");
    len += (size_t)snprintf(buf + len, cap - len, "[font]\nbase-size = %d\n", size);
  }

  write_string_to_file(path, buf);
  free(buf);
}

static void reset_base_size(const char *path) {
  if (!file_exists(path)) return;
  FILE *in = fopen(path, "r");
  if (!in) return;
  size_t cap = 8192, len = 0;
  char *buf = malloc(cap);
  if (!buf) {
    fclose(in);
    return;
  }
  buf[0] = '\0';
  char line[512];
  bool in_font = false;
  while (fgets(line, sizeof(line), in)) {
    if (is_any_header(line)) in_font = is_font_header(line);
    if (in_font && is_base_size_line(line)) continue;
    size_t ll = strlen(line);
    if (len + ll + 16 >= cap) {
      cap = (len + ll + 16) * 2;
      char *nb = realloc(buf, cap);
      if (!nb) break;
      buf = nb;
    }
    memcpy(buf + len, line, ll);
    len += ll;
    buf[len] = '\0';
  }
  fclose(in);
  write_string_to_file(path, buf);
  free(buf);
}

static double gtk_font_pt(void) {
  char out[256] = "";
  char *argv[] = {"gsettings", "get", "org.gnome.desktop.interface", "font-name", NULL};
  if (run_cmd_capture(argv, out, sizeof(out)) == 0 && out[0]) {
    size_t l = strlen(out);
    if (l > 0 && out[l - 1] == '\'') out[--l] = '\0';
    char *sp = strrchr(out, ' ');
    const char *pt = sp ? sp + 1 : out;
    if (valid_float_str(pt)) return strtod(pt, NULL);
  }
  return 11.0;
}

static bool edit_lines_in_place(const char *path,
                                bool (*transform)(const char *in, char *out, size_t out_sz, int pt),
                                int pt, bool *matched_any) {
  if (matched_any) *matched_any = false;
  FILE *in = fopen(path, "r");
  if (!in) return false;
  size_t cap = 8192, len = 0;
  char *buf = malloc(cap);
  if (!buf) {
    fclose(in);
    return false;
  }
  buf[0] = '\0';
  char line[1024], rep[1024];
  while (fgets(line, sizeof(line), in)) {
    const char *src = line;
    if (transform(line, rep, sizeof(rep), pt)) {
      src = rep;
      if (matched_any) *matched_any = true;
    }
    size_t sl = strlen(src);
    if (len + sl + 64 >= cap) {
      cap = (len + sl + 64) * 2;
      char *nb = realloc(buf, cap);
      if (!nb) break;
      buf = nb;
    }
    memcpy(buf + len, src, sl);
    len += sl;
    buf[len] = '\0';
  }
  fclose(in);
  write_string_to_file(path, buf);
  free(buf);
  return true;
}

static bool xform_alacritty(const char *in, char *out, size_t sz, int pt) {
  if (strncmp(in, "size", 4) != 0) return false;
  const char *p = in + 4;
  while (*p == ' ' || *p == '\t') p++;
  if (*p != '=') return false;
  snprintf(out, sz, "size = %d\n", pt);
  return true;
}

static bool xform_kitty(const char *in, char *out, size_t sz, int pt) {
  const char *p = in;
  while (*p == ' ' || *p == '\t') p++;
  if (strncmp(p, "font_size", 9) != 0 || (p[9] != ' ' && p[9] != '\t')) return false;
  snprintf(out, sz, "font_size %d.0\n", pt);
  return true;
}

static bool xform_ghostty(const char *in, char *out, size_t sz, int pt) {
  if (strncmp(in, "font-size = ", 12) != 0) return false;
  snprintf(out, sz, "font-size = %d\n", pt);
  return true;
}

static bool xform_foot(const char *in, char *out, size_t sz, int pt) {
  const char *pos = strstr(in, ":size=");
  if (!pos) return false;
  const char *num = pos + 6;
  const char *end = num;
  while (isdigit((unsigned char)*end) || *end == '.') end++;
  if (end == num) return false;
  snprintf(out, sz, "%.*s:size=%d%s", (int)(pos - in), in, pt, end);
  return true;
}

static void set_terminal_size(int pt) {
  const char *home = get_home();
  char p[640];

  snprintf(p, sizeof(p), "%s/.config/alacritty/alacritty.toml", home);
  if (file_exists(p)) edit_lines_in_place(p, xform_alacritty, pt, NULL);

  snprintf(p, sizeof(p), "%s/.config/kitty/kitty.conf", home);
  if (file_exists(p) || cmd_in_path("kitty")) {
    char kd[640];
    snprintf(kd, sizeof(kd), "%s/.config/kitty", home);
    mkdir_p(kd);
    bool matched = false;
    if (file_exists(p)) edit_lines_in_place(p, xform_kitty, pt, &matched);
    if (!matched) {
      FILE *fp = fopen(p, "a");
      if (fp) {
        fprintf(fp, "\nfont_size %d.0\n", pt);
        fclose(fp);
      }
    }
    char *pk[] = {"pkill", "-USR1", "kitty", NULL};
    run_cmd_capture(pk, NULL, 0);
  }

  snprintf(p, sizeof(p), "%s/.config/ghostty/config", home);
  if (file_exists(p)) {
    edit_lines_in_place(p, xform_ghostty, pt, NULL);
    char *pk[] = {"pkill", "-SIGUSR2", "ghostty", NULL};
    run_cmd_capture(pk, NULL, 0);
  }

  snprintf(p, sizeof(p), "%s/.config/foot/foot.ini", home);
  if (file_exists(p)) {
    edit_lines_in_place(p, xform_foot, pt, NULL);
    char *pg[] = {"pgrep", "-x", "foot", NULL};
    if (run_cmd_capture(pg, NULL, 0) == 0) {
      const char *rdir = getenv("XDG_RUNTIME_DIR");
      char idf[320], prev_id[32] = "", msg[256] = "", new_id[32] = "";
      snprintf(idf, sizeof(idf), "%.240s/omarchy-display-text-size.foot-notif-id",
               (rdir && rdir[0]) ? rdir : "/tmp");
      read_small_file(idf, prev_id, sizeof(prev_id));

      char *i18n[] = {"omarchy-i18n", "display.restartFootForFontSize", NULL};
      run_cmd_capture(i18n, msg, sizeof(msg));

      char *nav[8];
      int k = 0;
      nav[k++] = "omarchy-notification-send";
      nav[k++] = msg;
      if (is_numeric(prev_id)) {
        nav[k++] = "-r";
        nav[k++] = prev_id;
      }
      nav[k++] = "-p";
      nav[k] = NULL;
      if (run_cmd_capture(nav, new_id, sizeof(new_id)) == 0 && is_numeric(new_id)) {
        FILE *fp = fopen(idf, "w");
        if (fp) {
          fprintf(fp, "%s\n", new_id);
          fclose(fp);
        }
      }
    }
  }
}

static void term_current_pt(char *out, size_t out_sz) {
  out[0] = '\0';
  const char *home = get_home();
  char p[640], line[512];

  snprintf(p, sizeof(p), "%s/.config/ghostty/config", home);
  if (file_exists(p)) {
    FILE *fp = fopen(p, "r");
    if (fp) {
      while (fgets(line, sizeof(line), fp)) {
        if (strncmp(line, "font-size = ", 12) == 0) {
          char *s = line + 12;
          size_t i = 0;
          while ((isdigit((unsigned char)s[i]) || s[i] == '.') && i + 1 < out_sz) {
            out[i] = s[i];
            i++;
          }
          out[i] = '\0';
          break;
        }
      }
      fclose(fp);
    }
    return;
  }

  snprintf(p, sizeof(p), "%s/.config/alacritty/alacritty.toml", home);
  if (file_exists(p)) {
    FILE *fp = fopen(p, "r");
    if (fp) {
      while (fgets(line, sizeof(line), fp)) {
        if (strncmp(line, "size", 4) == 0) {
          char *s = line + 4;
          while (*s == ' ' || *s == '\t') s++;
          if (*s == '=') {
            s++;
            while (*s == ' ' || *s == '\t') s++;
            size_t i = 0;
            while ((isdigit((unsigned char)s[i]) || s[i] == '.') && i + 1 < out_sz) {
              out[i] = s[i];
              i++;
            }
            out[i] = '\0';
            break;
          }
        }
      }
      fclose(fp);
    }
    return;
  }

  snprintf(p, sizeof(p), "%s/.config/kitty/kitty.conf", home);
  if (file_exists(p)) {
    FILE *fp = fopen(p, "r");
    if (fp) {
      while (fgets(line, sizeof(line), fp)) {
        char *s = line;
        while (*s == ' ' || *s == '\t') s++;
        if (strncmp(s, "font_size", 9) == 0 && (s[9] == ' ' || s[9] == '\t')) {
          s += 9;
          while (*s == ' ' || *s == '\t') s++;
          size_t i = 0;
          while ((isdigit((unsigned char)s[i]) || s[i] == '.') && i + 1 < out_sz) {
            out[i] = s[i];
            i++;
          }
          out[i] = '\0';
        }
      }
      fclose(fp);
    }
    if (!out[0]) snprintf(out, out_sz, "%d", TERM_DEFAULT_PT);
    return;
  }

  snprintf(p, sizeof(p), "%s/.config/foot/foot.ini", home);
  if (file_exists(p)) {
    FILE *fp = fopen(p, "r");
    if (fp) {
      while (fgets(line, sizeof(line), fp)) {
        char *pos = strstr(line, ":size=");
        if (pos) {
          char *s = pos + 6;
          size_t i = 0;
          while ((isdigit((unsigned char)s[i]) || s[i] == '.') && i + 1 < out_sz) {
            out[i] = s[i];
            i++;
          }
          out[i] = '\0';
          break;
        }
      }
      fclose(fp);
    }
    return;
  }

  if (cmd_in_path("kitty")) snprintf(out, out_sz, "%d", TERM_DEFAULT_PT);
}

int main(int argc, char **argv) {
  char shell_cfg[640];
  snprintf(shell_cfg, sizeof(shell_cfg), "%s/.config/omarchy/shell.toml", get_home());

  const char *arg = (argc >= 2) ? argv[1] : "";
  if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
    usage(stdout);
    return 0;
  }

  if (!arg[0]) {
    char cur[64], factor[64] = "", term[64];
    current_base_size(shell_cfg, cur, sizeof(cur));
    char *gs[] = {"gsettings", "get", "org.gnome.desktop.interface", "text-scaling-factor", NULL};
    run_cmd_capture(gs, factor, sizeof(factor));
    term_current_pt(term, sizeof(term));
    printf("text size: %s px\ngtk text-scaling-factor: %s\nterminal font: %s pt\n",
           cur[0] ? cur : "12 (default)", factor, term[0] ? term : "n/a");
    return 0;
  }

  if (strcmp(arg, "reset") == 0 || strcmp(arg, "default") == 0) {
    reset_base_size(shell_cfg);
    char *gs[] = {"gsettings", "reset", "org.gnome.desktop.interface", "text-scaling-factor", NULL};
    run_cmd_capture(gs, NULL, 0);
    set_terminal_size(TERM_DEFAULT_PT);
    return 0;
  }

  if (!is_numeric(arg)) {
    fprintf(stderr, "Size must be an integer between %d and %d (px).\n", MIN_PX, MAX_PX);
    usage(stderr);
    return 1;
  }
  int size = atoi(arg);
  if (size < MIN_PX || size > MAX_PX) {
    fprintf(stderr, "Size must be an integer between %d and %d (px).\n", MIN_PX, MAX_PX);
    usage(stderr);
    return 1;
  }

  set_base_size(shell_cfg, size);

  double fpt = gtk_font_pt();
  double factor_val = floor(fpt * (double)size / (double)SHELL_DEFAULT_PX + 0.5) / fpt;
  char factor[32];
  snprintf(factor, sizeof(factor), "%.4f", factor_val);
  char *gs[] = {"gsettings", "set", "org.gnome.desktop.interface", "text-scaling-factor",
                factor, NULL};
  run_cmd_capture(gs, NULL, 0);

  int tpt = (int)((double)size * (double)TERM_DEFAULT_PT / (double)SHELL_DEFAULT_PX + 0.5);
  set_terminal_size(tpt);
  return 0;
}
