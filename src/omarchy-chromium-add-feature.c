#include "common.h"
#include "json.h"

static bool valid_alnum(const char *s) {
  if (!s || !s[0]) return false;
  for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
    if (!isalnum(*p)) return false;
  }
  return true;
}

static bool line_has_feature(const char *line_nc, const char *feat) {
  size_t flen = strlen(feat);
  const char *p = line_nc;
  while ((p = strstr(p, "--enable-features=")) != NULL) {
    if (p != line_nc && !isspace((unsigned char)p[-1])) {
      p += 18;
      continue;
    }
    const char *v = p + 18;
    const char *end = v;
    while (*end && !isspace((unsigned char)*end)) end++;
    /* Match comma-separated token ending at , : < or whitespace/end. */
    const char *tok = v;
    while (tok < end) {
      if ((tok == v || tok[-1] == ',') && (size_t)(end - tok) >= flen &&
          strncmp(tok, feat, flen) == 0) {
        char after = tok[flen];
        if (after == ',' || after == ':' || after == '<' || after == '\0' ||
            isspace((unsigned char)after)) {
          return true;
        }
      }
      tok++;
    }
    p = end;
  }
  return false;
}

static int add_feature_file(const char *conf, const char *feature) {
  if (!file_exists(conf)) return 0;

  char *resolved = realpath(conf, NULL);
  const char *target = resolved ? resolved : conf;

  size_t len = 0;
  char *txt = read_file_alloc(target, &len);
  if (!txt) {
    free(resolved);
    return 1;
  }

  /* Check if feature is already present outside comments and whether --enable-features= exists. */
  bool has_feat = false;
  bool has_ef = false;
  char *scan = strdup(txt);
  if (scan) {
    char *line = scan;
    while (line && *line) {
      char *nl = strchr(line, '\n');
      if (nl) *nl = '\0';
      /* Strip comments starting at start-of-line or preceded by whitespace. */
      for (char *c = line; *c; c++) {
        if (*c == '#' && (c == line || isspace((unsigned char)c[-1]))) {
          *c = '\0';
          break;
        }
      }
      if (line_has_feature(line, feature)) {
        has_feat = true;
        break;
      }
      const char *ef = line;
      while ((ef = strstr(ef, "--enable-features=")) != NULL) {
        if (ef == line || isspace((unsigned char)ef[-1])) {
          has_ef = true;
          break;
        }
        ef += 18;
      }
      line = nl ? nl + 1 : NULL;
    }
    free(scan);
  }

  if (has_feat) {
    free(txt);
    free(resolved);
    return 0;
  }

  JSB out = {0};
  if (has_ef) {
    /* Insert ,<feature> (or <feature> if empty) on non-comment --enable-features= lines matching upstream sed. */
    char *line = txt;
    while (line) {
      char *nl = strchr(line, '\n');
      size_t llen = nl ? (size_t)(nl - line) : strlen(line);
      char *lbuf = malloc(llen + 1);
      if (!lbuf) {
        free(out.buf);
        free(txt);
        free(resolved);
        return 1;
      }
      memcpy(lbuf, line, llen);
      lbuf[llen] = '\0';

      char *ef = NULL;
      char *p = lbuf;
      while ((p = strstr(p, "--enable-features=")) != NULL) {
        bool before_hash = true;
        for (char *c = lbuf; c < p; c++) {
          if (*c == '#') {
            before_hash = false;
            break;
          }
        }
        if (!before_hash) break;
        if (p == lbuf || isspace((unsigned char)p[-1])) {
          ef = p;
          break;
        }
        p += 18;
      }
      if (ef) {
        const char *val_start = ef + 18;
        const char *val_end = val_start;
        while (*val_end && !isspace((unsigned char)*val_end) && *val_end != '#')
          val_end++;
        jsb_append_n(&out, lbuf, (size_t)(val_end - lbuf));
        if (val_end != val_start) jsb_append_c(&out, ',');
        jsb_append(&out, feature);
        jsb_append(&out, val_end);
      } else {
        jsb_append_n(&out, lbuf, llen);
      }
      if (nl) jsb_append_c(&out, '\n');
      free(lbuf);
      line = nl ? nl + 1 : NULL;
      if (line && *line == '\0') break;
    }
  } else {
    jsb_append_n(&out, txt, len);
    if (len > 0 && txt[len - 1] != '\n') jsb_append_c(&out, '\n');
    jsb_append(&out, "--enable-features=");
    jsb_append(&out, feature);
    jsb_append_c(&out, '\n');
  }

  free(txt);
  struct stat st;
  mode_t mode = (stat(target, &st) == 0) ? (st.st_mode & 0777) : 0644;
  bool ok = write_file_atomic(target, out.buf ? out.buf : "", out.len, mode);
  free(out.buf);
  free(resolved);
  return ok ? 0 : 1;
}

int main(int argc, char **argv) {
  const char *feature = (argc >= 2) ? argv[1] : "";
  if (!valid_alnum(feature)) {
    fprintf(stderr, "Usage: omarchy-chromium-add-feature <feature>\n");
    return 1;
  }

  const char *home = get_home();
  char c1[PATH_MAX], c2[PATH_MAX];
  snprintf(c1, sizeof(c1), "%s/.config/chromium-flags.conf", home);
  snprintf(c2, sizeof(c2), "%s/.config/chrome-flags.conf", home);

  int status = 0;
  if (add_feature_file(c1, feature) != 0) status = 1;
  if (add_feature_file(c2, feature) != 0) status = 1;
  return status;
}
