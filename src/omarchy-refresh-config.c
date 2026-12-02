#include "common.h"

static bool invalid_rel_path(const char *p) {
  if (p[0] == '/') return true;
  if (strcmp(p, "..") == 0) return true;
  if (strncmp(p, "../", 3) == 0) return true;
  if (strstr(p, "/../") != NULL) return true;
  if (ends_with(p, "/..")) return true;
  return false;
}

int main(int argc, char **argv) {
  const char *config_file = (argc >= 2) ? argv[1] : "";
  char om_path[PATH_MAX];
  omarchy_dir(om_path, sizeof(om_path));

  if (!config_file[0]) {
    printf("  Usage: %s [config_file]\n\n"
           "  Must provide a file path relative to .config to be refreshed.\n"
           "  To copy %s/config/hypr/hyprland.lua to ~/.config/hypr/hyprland.lua:\n\n"
           "    %s hypr/hyprland.lua\n",
           argv[0], om_path, argv[0]);
    return 1;
  }

  if (invalid_rel_path(config_file)) {
    fprintf(stderr, "Invalid config path: %s\n", config_file);
    return 1;
  }

  char user_cfg[PATH_MAX], def_cfg[PATH_MAX], bak_cfg[PATH_MAX];
  snprintf(user_cfg, sizeof(user_cfg), "%s/.config/%s", get_home(), config_file);
  snprintf(def_cfg, sizeof(def_cfg), "%s/config/%s", om_path, config_file);
  snprintf(bak_cfg, sizeof(bak_cfg), "%s.bak.%lld", user_cfg,
           (long long)time(NULL));

  if (!path_exists(def_cfg)) {
    fprintf(stderr, "Not a shipped user config: %s\n", config_file);
    return 1;
  }

  char *ucdup = strdup(user_cfg);
  if (ucdup) {
    mkdir_p(dirname(ucdup));
    free(ucdup);
  }

  if (file_exists(user_cfg)) {
    char *cp1[] = {"cp", "-f", user_cfg, bak_cfg, NULL};
    if (run_cmd_status(cp1) != 0) return 1;
    char *cp2[] = {"cp", "-f", def_cfg, user_cfg, NULL};
    if (run_cmd_status(cp2) != 0) return 1;

    if (files_identical(user_cfg, bak_cfg)) {
      unlink(bak_cfg);
    } else {
      printf("\033[31mReplaced %s with new Omarchy default.\n"
             "Saved backup as %s.\n\n\033[32mChanges:\033[0m\n",
             user_cfg, bak_cfg);
      fflush(stdout);
      char *dav[] = {"diff", user_cfg, bak_cfg, NULL};
      run_cmd_status(dav);
    }
  } else {
    char *cp[] = {"cp", "-f", def_cfg, user_cfg, NULL};
    if (run_cmd_status(cp) != 0) return 1;
  }
  return 0;
}
