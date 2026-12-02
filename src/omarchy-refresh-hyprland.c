#include "common.h"

int main(void) {
  static const char *const files[] = {
      "hypr/.luarc.json",  "hypr/autostart.lua", "hypr/bindings.lua",
      "hypr/input.lua",    "hypr/looknfeel.lua", "hypr/hyprland.lua",
      "hypr/monitors.lua", NULL};
  for (int i = 0; files[i]; i++) {
    char *av[] = {"omarchy-refresh-config", (char *)files[i], NULL};
    run_cmd_status(av);
  }

  char om_path[PATH_MAX], src[PATH_MAX], dst_dir[PATH_MAX];
  omarchy_dir(om_path, sizeof(om_path));
  snprintf(src, sizeof(src), "%s/default/hypr/toggles/flags.lua", om_path);
  snprintf(dst_dir, sizeof(dst_dir), "%s/.local/state/omarchy/toggles/hypr",
           get_home());
  mkdir_p(dst_dir);

  char *cp[] = {"cp", src, dst_dir, NULL};
  return run_cmd_status(cp);
}
