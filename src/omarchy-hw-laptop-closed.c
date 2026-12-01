#include "common.h"

int main(void) {
  const char *acpi = getenv("OMARCHY_ACPI_LID_PATH");
  if (!acpi || !acpi[0]) acpi = "/proc/acpi/button/lid";
  bool any_acpi = false;
  DIR *d = opendir(acpi);
  if (d) {
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
      if (ent->d_name[0] == '.') continue;
      char p[512];
      snprintf(p, sizeof(p), "%s/%s/state", acpi, ent->d_name);
      if (!path_exists(p)) continue;
      any_acpi = true;
      char buf[256];
      if (read_small_file(p, buf, sizeof(buf)) && strstr(buf, "closed") != NULL) {
        closedir(d);
        return 0;
      }
    }
    closedir(d);
  }

  if (any_acpi) return 1;

  if (has_sw_lid_switch()) {
    char out[64];
    char *argv[] = {"busctl", "--timeout=2", "get-property",
                    "org.freedesktop.login1", "/org/freedesktop/login1",
                    "org.freedesktop.login1.Manager", "LidClosed", NULL};
    if (run_cmd_capture(argv, out, sizeof(out)) == 0 && strcmp(out, "b true") == 0) {
      return 0;
    }
  }
  return 1;
}
