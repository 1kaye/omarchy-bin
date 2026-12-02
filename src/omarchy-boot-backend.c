#include "common.h"

static bool has_limine(void) {
  char *av[] = {"omarchy-cmd-present", "limine-entry-tool", NULL};
  return run_cmd_alloc(av, 1000, false, NULL) == 0;
}

int main(int argc, char **argv) {
  bool managed = (argc >= 2 && strcmp(argv[1], "--managed") == 0);

  const char *store = getenv("OMARCHY_BOOT_STORE");
  if (!store || !store[0]) store = "/var/lib/omarchy/boot";
  char state_path[PATH_MAX];
  snprintf(state_path, sizeof(state_path), "%s/state", store);

  char phase[128] = "";
  char *txt = read_file_alloc(state_path, NULL);
  if (txt) {
    char *line = txt;
    while (line && *line) {
      char *nl = strchr(line, '\n');
      if (nl) *nl = '\0';
      if (strncmp(line, "phase=", 6) == 0) {
        snprintf(phase, sizeof(phase), "%s", line + 6);
      }
      line = nl ? nl + 1 : NULL;
    }
    free(txt);
  }

  if (strcmp(phase, "active") == 0) {
    printf("systemd-boot\n");
  } else if (strcmp(phase, "promoted") == 0) {
    if (managed && has_limine()) printf("limine\n");
    printf("systemd-boot\n");
  } else if (strcmp(phase, "staged") == 0 || strcmp(phase, "trial") == 0 ||
             strcmp(phase, "trial-failed") == 0) {
    if (managed) {
      if (has_limine()) printf("limine\n");
      printf("systemd-boot\n");
    } else if (has_limine()) {
      printf("limine\n");
    } else {
      printf("none\n");
    }
  } else {
    const char *marker = getenv("OMARCHY_BOOT_SYSTEMD_MARKER");
    if (!marker || !marker[0]) {
      marker = "/usr/lib/snapper/plugins/20-omarchy-boot";
    }
    if (file_exists(marker)) {
      printf("systemd-boot\n");
    } else if (has_limine()) {
      printf("limine\n");
    } else {
      printf("none\n");
    }
  }
  return 0;
}
