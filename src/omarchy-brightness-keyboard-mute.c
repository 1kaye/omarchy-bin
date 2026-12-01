#include "common.h"

int main(int argc, char **argv) {
  const char *led = "/sys/class/leds/platform::micmute/brightness";
  if (!path_exists(led)) return 0;

  if (argc < 2 || !argv[1][0]) {
    fprintf(stderr, "Usage: omarchy-brightness-keyboard-mute <on|off>\n");
    return 1;
  }

  const char *val = NULL;
  if (strcmp(argv[1], "on") == 0) val = "1";
  else if (strcmp(argv[1], "off") == 0) val = "0";
  else {
    fprintf(stderr, "Usage: omarchy-brightness-keyboard-mute <on|off>\n");
    return 1;
  }

  char *bc[] = {"brightnessctl", "--device=platform::micmute", "set", (char *)val, NULL};
  run_cmd_capture(bc, NULL, 0);
  return 0;
}
