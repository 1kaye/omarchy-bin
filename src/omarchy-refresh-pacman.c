#include "common.h"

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

static const char *pacman_default_channel(const char *platform) {
  if (strcmp(platform, "aarch64-apple") == 0) return "edge";
  if (strcmp(platform, "x86") == 0 || strcmp(platform, "aarch64") == 0 ||
      strcmp(platform, "aarch64-qualcomm") == 0 ||
      strcmp(platform, "aarch64-n1x") == 0 ||
      strcmp(platform, "aarch64-gb10") == 0) {
    return "stable";
  }
  fprintf(stderr, "Error: Unknown platform '%s'.\n", platform);
  return NULL;
}

int main(int argc, char **argv) {
  char channel[64] = "";
  if (argc >= 2 && argv[1][0]) snprintf(channel, sizeof(channel), "%s", argv[1]);

  if (channel[0] && strcmp(channel, "stable") != 0 &&
      strcmp(channel, "rc") != 0 && strcmp(channel, "edge") != 0) {
    fprintf(stderr, "Invalid channel: %s\n", channel);
    return 2;
  }

  char *pav[] = {"omarchy-hw-platform", NULL};
  char platform[64] = "";
  if (run_cmd_capture(pav, platform, sizeof(platform)) != 0 || !platform[0]) {
    fprintf(stderr,
            "Cannot tell this machine's platform. No repository configuration "
            "changed.\n");
    return 1;
  }

  char om_path[PATH_MAX], templates[PATH_MAX];
  omarchy_dir(om_path, sizeof(om_path));
  if (!pacman_templates_dir(om_path, platform, templates, sizeof(templates))) {
    return 1;
  }

  if (!channel[0]) {
    char *cav[] = {"omarchy-channel-current", NULL};
    if (run_cmd_capture(cav, channel, sizeof(channel)) != 0 || !channel[0]) {
      return 1;
    }
    if (strcmp(channel, "dev") == 0) {
      snprintf(channel, sizeof(channel), "edge");
    } else if (strcmp(channel, "unknown") == 0) {
      const char *dc = pacman_default_channel(platform);
      if (!dc) return 1;
      snprintf(channel, sizeof(channel), "%s", dc);
    } else if (strcmp(channel, "stable") != 0 && strcmp(channel, "rc") != 0 &&
               strcmp(channel, "edge") != 0) {
      fprintf(stderr,
              "Cannot tell this machine's channel. No repository configuration "
              "changed.\n");
      return 1;
    }
  }

  char tconf[PATH_MAX], tmir[PATH_MAX];
  snprintf(tconf, sizeof(tconf), "%s/pacman-%s.conf", templates, channel);
  snprintf(tmir, sizeof(tmir), "%s/mirrorlist-%s", templates, channel);
  if (!file_exists(tconf) || !file_exists(tmir)) {
    fprintf(stderr,
            "Omarchy has no %s channel for %s. No repository configuration "
            "changed.\n",
            channel, platform);
    return 1;
  }

  const char *td = getenv("TMPDIR");
  char rendered[PATH_MAX];
  snprintf(rendered, sizeof(rendered), "%s/omarchy-refresh-pacman.XXXXXX",
           (td && td[0]) ? td : "/tmp");
  if (!mkdtemp(rendered)) return 1;

  char apply_path[PATH_MAX];
  snprintf(apply_path, sizeof(apply_path), "%s/.local/bin/omarchy-apply-pacman",
           get_home());
  if (access(apply_path, X_OK) != 0) {
    snprintf(apply_path, sizeof(apply_path), "%s/bin/omarchy-apply-pacman",
             om_path);
  }
  char *aav[] = {apply_path, "--render", channel, rendered, NULL};
  if (run_cmd_status(aav) != 0) {
    char *rm[] = {"rm", "-rf", rendered, NULL};
    run_cmd_alloc(rm, 2000, false, NULL);
    return 1;
  }

  printf("Setting channel to %s...\n", channel);
  fflush(stdout);

  char rconf[PATH_MAX], rmir[PATH_MAX];
  snprintf(rconf, sizeof(rconf), "%s/pacman.conf", rendered);
  snprintf(rmir, sizeof(rmir), "%s/mirrorlist", rendered);

  char *s1[] = {"sudo", "cp", "-f", "/etc/pacman.conf", "/etc/pacman.conf.bak",
                NULL};
  char *s2[] = {"sudo", "cp", "-f", "/etc/pacman.d/mirrorlist",
                "/etc/pacman.d/mirrorlist.bak", NULL};
  char *s3[] = {"sudo", "cp", "-f", rconf, "/etc/pacman.conf", NULL};
  char *s4[] = {"sudo", "cp", "-f", rmir, "/etc/pacman.d/mirrorlist", NULL};
  bool ok = (run_cmd_status(s1) == 0 && run_cmd_status(s2) == 0 &&
             run_cmd_status(s3) == 0 && run_cmd_status(s4) == 0);
  char *rm[] = {"rm", "-rf", rendered, NULL};
  run_cmd_alloc(rm, 2000, false, NULL);
  if (!ok) return 1;

  char *hav[] = {"omarchy-hook", "pre-refresh-pacman", NULL};
  if (run_cmd_status(hav) != 0) return 1;

  if (strcmp(channel, "stable") == 0 || strcmp(channel, "rc") == 0) {
    char *uav[] = {"omarchy-update-pacman", "-Syyuu", "--noconfirm",
                   "--ignore", "omarchy-dev,omarchy-settings-dev", NULL};
    return run_cmd_status(uav);
  } else {
    char *uav[] = {"omarchy-update-pacman", "-Syyuu", "--noconfirm", NULL};
    return run_cmd_status(uav);
  }
}
