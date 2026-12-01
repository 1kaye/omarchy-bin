#include "common.h"

int main(void) {
  const char *drm = getenv("OMARCHY_DRM_PATH");
  if (!drm || !drm[0]) drm = "/sys/class/drm";
  DIR *d = opendir(drm);
  if (!d) return 1;
  struct dirent *ent;
  while ((ent = readdir(d)) != NULL) {
    if (strncmp(ent->d_name, "card", 4) != 0) continue;
    const char *dash = strchr(ent->d_name, '-');
    if (!dash) continue;
    if (is_internal_prefix(dash + 1)) continue;
    char p[512], buf[64];
    snprintf(p, sizeof(p), "%s/%s/status", drm, ent->d_name);
    if (read_small_file(p, buf, sizeof(buf)) && strcmp(buf, "connected") == 0) {
      closedir(d);
      return 0;
    }
  }
  closedir(d);
  return 1;
}
