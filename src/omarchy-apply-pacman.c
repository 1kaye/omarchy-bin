#include "common.h"
#include "json.h"

static bool pacman_templates_dir(const char *om, const char *platform, char *out,
                                 size_t sz) {
  if (strcmp(platform, "x86") == 0) {
    snprintf(out, sz, "%s/default/pacman", om);
    return true;
  }
  if (strcmp(platform, "aarch64") == 0 ||
      strcmp(platform, "aarch64-apple") == 0) {
    snprintf(out, sz, "%s/default/pacman/%s", om, platform);
    return true;
  }
  if (strcmp(platform, "aarch64-qualcomm") == 0 ||
      strcmp(platform, "aarch64-n1x") == 0 ||
      strcmp(platform, "aarch64-gb10") == 0) {
    snprintf(out, sz, "%s/default/pacman/aarch64", om);
    return true;
  }
  fprintf(stderr, "Error: Unknown platform '%s'.\n", platform);
  return false;
}

static void rm_rf_tmp(const char *dir) {
  if (!dir || !dir[0]) return;
  char *av[] = {"rm", "-rf", (char *)dir, NULL};
  run_cmd_alloc(av, 2000, false, NULL);
}

static void usage(void) {
  fprintf(stderr,
          "Usage: omarchy-apply-pacman <stable|rc|edge> [target-root]\n"
          "       omarchy-apply-pacman --render <stable|rc|edge> <output-dir> "
          "[target-root]\n");
}

int main(int argc, char **argv) {
  const char *channel = NULL;
  const char *render_dir = NULL;
  const char *root = "/";

  if (argc >= 2 && strcmp(argv[1], "--render") == 0) {
    if (argc != 4 && argc != 5) {
      usage();
      return 1;
    }
    channel = argv[2];
    render_dir = argv[3];
    if (!dir_exists(render_dir)) {
      fprintf(stderr, "Render directory not found: %s\n", render_dir);
      return 1;
    }
    if (argc == 5) root = argv[4];
  } else {
    if (argc < 2 || argc > 3) {
      usage();
      return 1;
    }
    channel = argv[1];
    if (argc == 3) root = argv[2];
  }

  if (strcmp(channel, "stable") != 0 && strcmp(channel, "rc") != 0 &&
      strcmp(channel, "edge") != 0) {
    fprintf(stderr, "Invalid pacman channel: %s\n", channel);
    return 1;
  }

  char etc[PATH_MAX];
  snprintf(etc, sizeof(etc), "%s/etc", root);

  char region_file[PATH_MAX], region[64] = "global";
  snprintf(region_file, sizeof(region_file), "%s/omarchy/region", etc);
  if (path_exists(region_file)) read_small_file(region_file, region, sizeof(region));
  if (strcmp(region, "global") != 0 && strcmp(region, "cn") != 0) {
    fprintf(stderr, "Unsupported region: %s (expected global or cn)\n",
            region);
    return 1;
  }

  char *pav[] = {"omarchy-hw-platform", NULL};
  char platform[64] = "";
  if (run_cmd_capture(pav, platform, sizeof(platform)) != 0 || !platform[0]) {
    return 1;
  }

  char om_path[PATH_MAX], templates[PATH_MAX];
  omarchy_dir(om_path, sizeof(om_path));
  if (!pacman_templates_dir(om_path, platform, templates, sizeof(templates))) {
    return 1;
  }

  char tconf[PATH_MAX], tmir[PATH_MAX];
  snprintf(tconf, sizeof(tconf), "%s/pacman-%s.conf", templates, channel);
  snprintf(tmir, sizeof(tmir), "%s/mirrorlist-%s", templates, channel);
  if (!file_exists(tconf) || !file_exists(tmir)) {
    fprintf(stderr, "Omarchy has no %s channel for %s.\n", channel, platform);
    return 1;
  }

  char staging_buf[PATH_MAX] = "";
  bool own_staging = false;
  if (render_dir) {
    snprintf(staging_buf, sizeof(staging_buf), "%s", render_dir);
  } else {
    const char *td = getenv("TMPDIR");
    snprintf(staging_buf, sizeof(staging_buf), "%s/omarchy-pacman.XXXXXX",
             (td && td[0]) ? td : "/tmp");
    if (!mkdtemp(staging_buf)) return 1;
    own_staging = true;
  }

  char base_pac[PATH_MAX];
  snprintf(base_pac, sizeof(base_pac), "%s/default/pacman", om_path);
  size_t bplen = strlen(base_pac);
  const char *suffix =
      (strncmp(templates, base_pac, bplen) == 0) ? templates + bplen : "";

  char profile[PATH_MAX];
  snprintf(profile, sizeof(profile), "%s/default/regions/%s/pacman%s", om_path,
           region, suffix);

  char out_conf[PATH_MAX], out_mir[PATH_MAX];
  snprintf(out_conf, sizeof(out_conf), "%s/pacman.conf", staging_buf);
  snprintf(out_mir, sizeof(out_mir), "%s/mirrorlist", staging_buf);

  if (strcmp(region, "global") == 0 ||
      (suffix[0] != '\0' && !dir_exists(profile))) {
    if (!copy_file(tconf, out_conf) || !copy_file(tmir, out_mir)) {
      if (own_staging) rm_rf_tmp(staging_buf);
      return 1;
    }
  } else {
    char p_om[PATH_MAX], p_mir[PATH_MAX];
    snprintf(p_om, sizeof(p_om), "%s/omarchy-%s.prepend", profile, channel);
    snprintf(p_mir, sizeof(p_mir), "%s/mirrorlist-%s.prepend", profile,
             channel);
    if (access(p_om, R_OK) != 0) {
      fprintf(stderr, "Region %s lacks %s\n", region, p_om);
      if (own_staging) rm_rf_tmp(staging_buf);
      return 1;
    }
    if (access(p_mir, R_OK) != 0) {
      fprintf(stderr, "Region %s lacks %s\n", region, p_mir);
      if (own_staging) rm_rf_tmp(staging_buf);
      return 1;
    }

    char *tconf_txt = read_file_alloc(tconf, NULL);
    char *pom_txt = read_file_alloc(p_om, NULL);
    if (!tconf_txt || !pom_txt) {
      free(tconf_txt);
      free(pom_txt);
      if (own_staging) rm_rf_tmp(staging_buf);
      return 1;
    }

    JSB sb = {0};
    int found = 0;
    char *line = tconf_txt;
    while (line) {
      char *nl = strchr(line, '\n');
      size_t ll = nl ? (size_t)(nl - line) : strlen(line);
      if (nl || ll > 0) {
        jsb_append_n(&sb, line, ll);
        if (nl) jsb_append_c(&sb, '\n');
        if (ll == 9 && strncmp(line, "[omarchy]", 9) == 0) {
          jsb_append(&sb, pom_txt);
          size_t pl = strlen(pom_txt);
          if (pl > 0 && pom_txt[pl - 1] != '\n') jsb_append_c(&sb, '\n');
          found++;
        }
      }
      line = nl ? nl + 1 : NULL;
    }
    free(tconf_txt);
    free(pom_txt);
    if (found != 1) {
      fprintf(stderr, "pacman-%s.conf has no single [omarchy] section\n",
              channel);
      free(sb.buf);
      if (own_staging) rm_rf_tmp(staging_buf);
      return 1;
    }

    bool wok = false;
    FILE *fp = fopen(out_conf, "w");
    if (fp) {
      wok = (fwrite(sb.buf, 1, sb.len, fp) == sb.len);
      fclose(fp);
    }
    free(sb.buf);

    size_t m1l = 0, m2l = 0;
    char *m1 = read_file_alloc(p_mir, &m1l);
    char *m2 = read_file_alloc(tmir, &m2l);
    if (!wok || !m1 || !m2) {
      free(m1);
      free(m2);
      if (own_staging) rm_rf_tmp(staging_buf);
      return 1;
    }
    FILE *mfp = fopen(out_mir, "w");
    bool mok = false;
    if (mfp) {
      mok = (fwrite(m1, 1, m1l, mfp) == m1l && fwrite(m2, 1, m2l, mfp) == m2l);
      fclose(mfp);
    }
    free(m1);
    free(m2);
    if (!mok) {
      if (own_staging) rm_rf_tmp(staging_buf);
      return 1;
    }
  }

  if (!render_dir) {
    char pac_d[PATH_MAX], dst_conf[PATH_MAX], dst_mir[PATH_MAX],
        bak_conf[PATH_MAX], bak_mir[PATH_MAX];
    snprintf(pac_d, sizeof(pac_d), "%s/pacman.d", etc);
    mkdir_p(pac_d);
    snprintf(dst_conf, sizeof(dst_conf), "%s/pacman.conf", etc);
    snprintf(dst_mir, sizeof(dst_mir), "%s/pacman.d/mirrorlist", etc);
    snprintf(bak_conf, sizeof(bak_conf), "%s.bak", dst_conf);
    snprintf(bak_mir, sizeof(bak_mir), "%s.bak", dst_mir);

    if (path_exists(dst_conf)) {
      char *c1[] = {"cp", "-f", dst_conf, bak_conf, NULL};
      if (run_cmd_status(c1) != 0) {
        rm_rf_tmp(staging_buf);
        return 1;
      }
    }
    if (path_exists(dst_mir)) {
      char *c2[] = {"cp", "-f", dst_mir, bak_mir, NULL};
      if (run_cmd_status(c2) != 0) {
        rm_rf_tmp(staging_buf);
        return 1;
      }
    }
    char *u1[] = {"cp", "-f", out_conf, dst_conf, NULL};
    char *u2[] = {"cp", "-f", out_mir, dst_mir, NULL};
    int rc = (run_cmd_status(u1) == 0 && run_cmd_status(u2) == 0) ? 0 : 1;
    rm_rf_tmp(staging_buf);
    return rc;
  }
  return 0;
}
