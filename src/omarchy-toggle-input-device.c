#include "common.h"

static void usage(void) {
  fprintf(stderr,
          "Usage: omarchy-toggle-input-device <touchpad|touchscreen> [on|off|toggle|cycle]\n");
}

static bool has_ctrl(const char *s) {
  for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
    if (*p < 0x20 || *p == 0x7f) return true;
  }
  return false;
}

static void require_device(const char *kind, const char *device) {
  if (!device[0]) {
    fprintf(stderr, "No %s device found\n", kind);
    exit(1);
  }
  if (has_ctrl(device)) {
    fprintf(stderr, "Invalid %s device name\n", kind);
    exit(1);
  }
}

static void apply_device(const char *device, bool enabled) {
  char quoted[512];
  size_t q = 0;
  for (const char *p = device; *p && q + 3 < sizeof(quoted); p++) {
    if (*p == '\\' || *p == '"') quoted[q++] = '\\';
    quoted[q++] = *p;
  }
  quoted[q] = '\0';

  char cmd[768];
  snprintf(cmd, sizeof(cmd), "hl.device({ name = \"%s\", enabled = %s })",
           quoted, enabled ? "true" : "false");
  char *av[] = {"hyprctl", "eval", cmd, NULL};
  run_cmd_alloc(av, 2000, false, NULL);
}

static void send_osd(const char *icon, const char *i18n_key) {
  char *iav[] = {"omarchy-i18n", (char *)i18n_key, NULL};
  char *msg = NULL;
  run_cmd_alloc(iav, 2000, false, &msg);
  char *oav[] = {"omarchy-osd", "-i", (char *)icon, "-m",
                 msg ? msg : (char *)i18n_key, NULL};
  run_cmd_alloc(oav, 2000, false, NULL);
  free(msg);
}

int main(int argc, char **argv) {
  const char *kind = (argc >= 2) ? argv[1] : "";
  const char *action = (argc >= 3) ? argv[2] : "toggle";

  const char *icon = NULL;
  if (strcmp(kind, "touchpad") == 0) icon = "touchpad";
  else if (strcmp(kind, "touchscreen") == 0) icon = "touch";
  else {
    usage();
    return 1;
  }

  char name_file[PATH_MAX];
  snprintf(name_file, sizeof(name_file),
           "%s/.local/state/omarchy/toggles/hypr/%s-disabled-name",
           get_home(), kind);

  char hw_bin[64];
  snprintf(hw_bin, sizeof(hw_bin), "omarchy-hw-%s", kind);
  char *hw_av[] = {hw_bin, NULL};
  char device[256] = "";
  run_cmd_capture(hw_av, device, sizeof(device));

  if (strcmp(action, "on") == 0) {
    unlink(name_file);
    require_device(kind, device);
    apply_device(device, true);
    send_osd(icon, strcmp(kind, "touchpad") == 0 ? "input.touchpadEnabled"
                                                 : "input.touchscreenEnabled");
  } else if (strcmp(action, "off") == 0) {
    require_device(kind, device);
    apply_device(device, false);
    char content[300];
    int clen = snprintf(content, sizeof(content), "%s\n", device);
    write_file_atomic(name_file, content, (size_t)clen, 0644);
    send_osd(icon, strcmp(kind, "touchpad") == 0 ? "input.touchpadDisabled"
                                                 : "input.touchscreenDisabled");
  } else if (strcmp(action, "cycle") == 0) {
    if (!file_exists(name_file)) {
      require_device(kind, device);
      apply_device(device, false);
      apply_device(device, true);
    }
  } else if (strcmp(action, "toggle") == 0) {
    if (file_exists(name_file)) {
      unlink(name_file);
      require_device(kind, device);
      apply_device(device, true);
      send_osd(icon, strcmp(kind, "touchpad") == 0
                         ? "input.touchpadEnabled"
                         : "input.touchscreenEnabled");
    } else {
      require_device(kind, device);
      apply_device(device, false);
      char content[300];
      int clen = snprintf(content, sizeof(content), "%s\n", device);
      write_file_atomic(name_file, content, (size_t)clen, 0644);
      send_osd(icon, strcmp(kind, "touchpad") == 0
                         ? "input.touchpadDisabled"
                         : "input.touchscreenDisabled");
    }
  } else {
    usage();
    return 1;
  }
  return 0;
}
