#include "common.h"

#define MAX_RULES 32

static char skips[MAX_RULES][64];
static int skip_count = 0;
static char prefers[MAX_RULES][64];
static int prefer_count = 0;

static bool usable(const char *name) {
  if (!name || !name[0] || strcmp(name, "appletb_backlight") == 0) return false;
  for (int i = 0; i < skip_count; i++) {
    if (fnmatch(skips[i], name, 0) == 0) return false;
  }
  return true;
}

static bool match_pattern_in_dir(const char *dir, const char *pattern,
                                 char *out, size_t out_sz) {
  DIR *d = opendir(dir);
  if (!d) return false;
  struct dirent *ent;
  char best[128] = "";
  while ((ent = readdir(d)) != NULL) {
    if (ent->d_name[0] == '.') continue;
    if (fnmatch(pattern, ent->d_name, 0) == 0 && usable(ent->d_name)) {
      char full[512];
      snprintf(full, sizeof(full), "%s/%s", dir, ent->d_name);
      if (!path_exists(full)) continue;
      if (!best[0] || strcmp(ent->d_name, best) < 0) {
        snprintf(best, sizeof(best), "%.127s", ent->d_name);
      }
    }
  }
  closedir(d);
  if (best[0]) {
    snprintf(out, out_sz, "%s", best);
    return true;
  }
  return false;
}

int main(void) {
  const char *bl_path = getenv("OMARCHY_BACKLIGHT_PATH");
  if (!bl_path || !bl_path[0]) bl_path = "/sys/class/backlight";

  FILE *fp = fopen("/usr/share/omarchy-platform/displays.conf", "r");
  if (fp) {
    char line[256];
    while (fgets(line, sizeof(line), fp)) {
      char dir[64], arg[64], extra[64];
      int n = sscanf(line, " %63s %63s %63s", dir, arg, extra);
      if (n != 2 || strchr(arg, '/') || strcmp(arg, ".") == 0 || strcmp(arg, "..") == 0) {
        continue;
      }
      if (strcmp(dir, "backlight-skip") == 0 && skip_count < MAX_RULES) {
        snprintf(skips[skip_count++], sizeof(skips[0]), "%s", arg);
      } else if (strcmp(dir, "backlight-prefer") == 0 && prefer_count < MAX_RULES) {
        snprintf(prefers[prefer_count++], sizeof(prefers[0]), "%s", arg);
      }
    }
    fclose(fp);
  }

  char device[128] = "";
  match_pattern_in_dir(bl_path, "*", device, sizeof(device));

  char preferred[128] = "";
  if (match_pattern_in_dir(bl_path, "gmux_backlight", preferred, sizeof(preferred))) {
    snprintf(device, sizeof(device), "%s", preferred);
  } else {
    bool found = false;
    for (int i = 0; i < prefer_count; i++) {
      if (match_pattern_in_dir(bl_path, prefers[i], preferred, sizeof(preferred))) {
        snprintf(device, sizeof(device), "%s", preferred);
        found = true;
        break;
      }
    }
    if (!found) {
      const char *fallbacks[] = {"amdgpu_bl*", "intel_backlight", "acpi_video*"};
      for (size_t i = 0; i < sizeof(fallbacks) / sizeof(fallbacks[0]); i++) {
        if (match_pattern_in_dir(bl_path, fallbacks[i], preferred, sizeof(preferred))) {
          snprintf(device, sizeof(device), "%s", preferred);
          break;
        }
      }
    }
  }

  if (!device[0]) return 1;
  printf("%s\n", device);
  return 0;
}
