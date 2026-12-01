#include "common.h"

int main(void) {
  char *get_vol[] = {"wpctl", "get-volume", "@DEFAULT_AUDIO_SOURCE@", NULL};
  char out[256] = "";
  if (run_cmd_capture(get_vol, out, sizeof(out)) != 0 ||
      strncmp(out, "Volume:", 7) != 0) {
    fprintf(stderr, "No microphone found.\n");
    char msg[256] = "";
    char *i18n[] = {"omarchy-i18n", "audio.noMicrophone", NULL};
    run_cmd_capture(i18n, msg, sizeof(msg));
    char *osd[] = {"omarchy-osd", "-i", "microphone-off", "-m", msg, NULL};
    run_cmd_capture(osd, NULL, 0);
    return 1;
  }

  char *tog[] = {"wpctl", "set-mute", "@DEFAULT_AUDIO_SOURCE@", "toggle", NULL};
  run_cmd_capture(tog, NULL, 0);

  out[0] = '\0';
  run_cmd_capture(get_vol, out, sizeof(out));
  bool muted = (strstr(out, "MUTED") != NULL);

  char *led[] = {"omarchy-brightness-keyboard-mute", muted ? "on" : "off", NULL};
  run_cmd_capture(led, NULL, 0);

  char msg[256] = "";
  char *i18n[] = {"omarchy-i18n", muted ? "audio.micMuted" : "audio.micOn", NULL};
  run_cmd_capture(i18n, msg, sizeof(msg));
  char *osd[] = {"omarchy-osd", "-i", muted ? "microphone-muted" : "microphone",
                 "-m", msg, NULL};
  run_cmd_capture(osd, NULL, 0);
  return 0;
}
