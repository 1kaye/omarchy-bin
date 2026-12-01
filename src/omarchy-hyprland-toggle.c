#include "common.h"

int main(int argc, char **argv) {
  if (argc < 2 || !argv[1][0]) {
    fprintf(stderr, "Usage: omarchy-hyprland-toggle <flag-name> [on|off|toggle]\n");
    return 1;
  }
  const char *flag = argv[1];
  const char *action = (argc >= 3 && argv[2][0]) ? argv[2] : "toggle";

  char flag_file[640], flag_dir[640], flag_src[640];
  snprintf(flag_dir, sizeof(flag_dir), "%s/.local/state/omarchy/toggles/hypr", get_home());
  toggle_flag_path(flag, flag_file, sizeof(flag_file));

  const char *opath = getenv("OMARCHY_PATH");
  if (!opath || !opath[0]) opath = "/usr/share/omarchy";
  snprintf(flag_src, sizeof(flag_src), "%s/default/hypr/toggles/%s.lua", opath, flag);

  if (strcmp(action, "on") == 0) {
    if (!file_exists(flag_src)) {
      fprintf(stderr, "Flag not found: %s\n", flag);
      return 1;
    }
    mkdir_p(flag_dir);
    if (!copy_file(flag_src, flag_file)) return 1;
  } else if (strcmp(action, "off") == 0) {
    unlink(flag_file);
  } else if (strcmp(action, "toggle") == 0) {
    if (file_exists(flag_file)) {
      unlink(flag_file);
      printf("off\n");
    } else {
      if (!file_exists(flag_src)) {
        fprintf(stderr, "Flag not found: %s\n", flag);
        return 1;
      }
      mkdir_p(flag_dir);
      if (!copy_file(flag_src, flag_file)) return 1;
      printf("on\n");
    }
  } else {
    fprintf(stderr, "Usage: omarchy-hyprland-toggle <flag-name> [on|off|toggle]\n");
    return 1;
  }

  char *r[] = {"omarchy-restart-hyprctl", NULL};
  run_cmd_capture(r, NULL, 0);
  return 0;
}
