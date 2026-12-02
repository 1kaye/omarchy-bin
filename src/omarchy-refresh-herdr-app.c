#include "common.h"

int main(void) {
  const char *hh = getenv("HERDR_APP_HOME");
  char app_home[PATH_MAX];
  if (hh && hh[0]) {
    snprintf(app_home, sizeof(app_home), "%s", hh);
  } else {
    char cfg[PATH_MAX];
    xdg_config_home(cfg, sizeof(cfg));
    snprintf(app_home, sizeof(app_home), "%s/herdr-app", cfg);
  }

  char om_path[PATH_MAX], def_keys[PATH_MAX], usr_keys[PATH_MAX];
  omarchy_dir(om_path, sizeof(om_path));
  snprintf(def_keys, sizeof(def_keys), "%s/default/herdr-app/keys.json", om_path);
  snprintf(usr_keys, sizeof(usr_keys), "%s/keys.json", app_home);

  mkdir_p(app_home);

  struct stat lst;
  if (lstat(usr_keys, &lst) == 0 && S_ISLNK(lst.st_mode)) {
    printf("Preserving symlink-managed Herdr keys: %s\n", usr_keys);
    return 0;
  }
  if (file_exists(usr_keys) && files_identical(def_keys, usr_keys)) {
    return 0;
  }
  if (file_exists(usr_keys)) {
    char bak[PATH_MAX];
    snprintf(bak, sizeof(bak), "%s.bak.%lld", usr_keys, (long long)time(NULL));
    char *cp1[] = {"cp", "-f", usr_keys, bak, NULL};
    if (run_cmd_status(cp1) != 0) return 1;
    printf("Replaced %s with the Omarchy default. Saved backup as %s.\n",
           usr_keys, bak);
  }
  char *cp2[] = {"cp", "-f", def_keys, usr_keys, NULL};
  return run_cmd_status(cp2);
}
