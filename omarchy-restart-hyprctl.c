#include "common.h"

int main(void) {
  const char *sig = getenv("HYPRLAND_INSTANCE_SIGNATURE");
  const char *rdir = getenv("XDG_RUNTIME_DIR");
  char rdir_buf[128];
  if (!rdir || !rdir[0]) {
    snprintf(rdir_buf, sizeof(rdir_buf), "/run/user/%u", (unsigned)getuid());
    rdir = rdir_buf;
  }

  const char *skip = getenv("OMARCHY_RELOAD_SKIP_REPLACED");
  char resolved_sig[128] = "";
  if (sig && sig[0]) snprintf(resolved_sig, sizeof(resolved_sig), "%.127s", sig);

  if (skip && strcmp(skip, "1") == 0) {
    const char *proc_root = getenv("OMARCHY_RESTART_HYPRCTL_PROC_ROOT");
    if (!proc_root || !proc_root[0]) proc_root = "/proc";

    char pid_str[64] = "";
    if (resolved_sig[0]) {
      char lockf[512];
      snprintf(lockf, sizeof(lockf), "%s/hypr/%.127s/hyprland.lock", rdir, resolved_sig);
      if (read_small_file(lockf, pid_str, sizeof(pid_str))) {
        char *nl = strchr(pid_str, '\n');
        if (nl) *nl = '\0';
      }
    } else {
      char hdir[256];
      snprintf(hdir, sizeof(hdir), "%s/hypr", rdir);
      DIR *d = opendir(hdir);
      if (!d) return 0;
      struct dirent *ent;
      while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        char lockf[512];
        snprintf(lockf, sizeof(lockf), "%s/%.127s/hyprland.lock", hdir, ent->d_name);
        if (read_small_file(lockf, pid_str, sizeof(pid_str)) && is_numeric(pid_str)) {
          snprintf(resolved_sig, sizeof(resolved_sig), "%.127s", ent->d_name);
          break;
        }
      }
      closedir(d);
      if (!resolved_sig[0]) return 0;
    }

    if (is_pid_deleted_exe(proc_root, pid_str)) return 0;
  }

  char *resp = hypr_ipc_query(rdir, resolved_sig[0] ? resolved_sig : NULL, "reload");
  free(resp);
  return 0;
}
