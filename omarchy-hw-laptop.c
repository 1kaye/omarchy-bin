#include "common.h"

int main(void) {
  const char *acpi = getenv("OMARCHY_ACPI_LID_PATH");
  if (!acpi || !acpi[0]) acpi = "/proc/acpi/button/lid";
  DIR *d = opendir(acpi);
  if (d) {
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
      if (ent->d_name[0] == '.') continue;
      char p[512];
      snprintf(p, sizeof(p), "%s/%s/state", acpi, ent->d_name);
      if (path_exists(p)) {
        closedir(d);
        return 0;
      }
    }
    closedir(d);
  }

  if (has_sw_lid_switch()) return 0;

  const char *dmi = getenv("OMARCHY_DMI_CHASSIS_TYPE_PATH");
  if (!dmi || !dmi[0]) dmi = "/sys/class/dmi/id/chassis_type";
  char buf[64];
  if (read_small_file(dmi, buf, sizeof(buf))) {
    int ct = atoi(buf);
    if (ct == 8 || ct == 9 || ct == 10 || ct == 14 || ct == 30 || ct == 31 || ct == 32) {
      return 0;
    }
  }
  return 1;
}
