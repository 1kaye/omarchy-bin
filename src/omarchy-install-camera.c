#include "common.h"

static bool has_ovti08f4_acpi(void) {
  DIR *d = opendir("/sys/bus/acpi/devices");
  if (!d) return false;
  bool found = false;
  struct dirent *ent;
  while ((ent = readdir(d)) != NULL) {
    if (ent->d_name[0] == '.') continue;
    char hid_p[PATH_MAX], buf[256] = "";
    snprintf(hid_p, sizeof(hid_p), "/sys/bus/acpi/devices/%s/hid", ent->d_name);
    if (read_small_file(hid_p, buf, sizeof(buf)) && strstr(buf, "OVTI08F4")) {
      found = true;
      break;
    }
  }
  closedir(d);
  return found;
}

int main(void) {
  char *qav[] = {"omarchy-hw-aarch64-qualcomm", NULL};
  if (run_cmd_alloc(qav, 2000, false, NULL) == 0 || has_ovti08f4_acpi()) {
    char *av[] = {"omarchy-chromium-add-feature", "WebRtcPipeWireCamera", NULL};
    return run_cmd_status(av);
  }
  return 0;
}
