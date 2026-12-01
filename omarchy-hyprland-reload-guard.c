#include "common.h"

static bool dir_has_any_entry(const char *dir) {
  DIR *d = opendir(dir);
  if (!d) return false;
  struct dirent *ent;
  bool any = false;
  while ((ent = readdir(d)) != NULL) {
    if (strcmp(ent->d_name, ".") != 0 && strcmp(ent->d_name, "..") != 0) {
      any = true;
      break;
    }
  }
  closedir(d);
  return any;
}

static bool hypr_option_bool(const char *rdir, const char *sig, const char *opt,
                             char *out, size_t out_sz) {
  char cmd[256];
  snprintf(cmd, sizeof(cmd), "j/getoption %s", opt);
  char *resp = hypr_ipc_query(rdir, sig, cmd);
  if (!resp) return false;
  const char *p = strstr(resp, "\"bool\"");
  if (!p) p = strstr(resp, "\"int\"");
  bool ok = false;
  if (p) {
    p = strchr(p, ':');
    if (p) {
      p++;
      while (*p && isspace((unsigned char)*p)) p++;
      if (strncmp(p, "true", 4) == 0 || *p == '1') {
        snprintf(out, out_sz, "true");
        ok = true;
      } else if (strncmp(p, "false", 5) == 0 || *p == '0') {
        snprintf(out, out_sz, "false");
        ok = true;
      }
    }
  }
  free(resp);
  return ok;
}

static void hypr_eval_instance(const char *rdir, const char *sig, const char *expr) {
  char *argv[] = {"hyprctl", "--instance", (char *)sig, "eval", (char *)expr, NULL};
  pid_t pid = fork();
  if (pid == 0) {
    setenv("XDG_RUNTIME_DIR", rdir, 1);
    int devnull = open("/dev/null", O_RDWR);
    if (devnull >= 0) {
      dup2(devnull, STDIN_FILENO);
      dup2(devnull, STDOUT_FILENO);
      dup2(devnull, STDERR_FILENO);
      if (devnull > STDERR_FILENO) close(devnull);
    }
    const char *hb = getenv("HYPRCTL");
    execvp((hb && hb[0]) ? hb : "hyprctl", argv);
    _exit(127);
  }
  if (pid > 0) {
    while (waitpid(pid, NULL, 0) < 0 && errno == EINTR) {
    }
  }
}

int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr, "Usage: omarchy-hyprland-reload-guard pause|resume|paused\n");
    return 1;
  }
  const char *cmd = argv[1];
  const char *run_root = getenv("OMARCHY_HYPRLAND_RELOAD_GUARD_RUN_ROOT");
  if (!run_root || !run_root[0]) run_root = "/run/user";
  const char *state_dir = getenv("OMARCHY_HYPRLAND_RELOAD_GUARD_STATE_DIR");
  if (!state_dir || !state_dir[0]) state_dir = "/run/omarchy/hyprland-reload-guard";
  const char *proc_root = getenv("OMARCHY_HYPRLAND_RELOAD_GUARD_PROC_ROOT");
  if (!proc_root || !proc_root[0]) proc_root = "/proc";

  if (strcmp(cmd, "paused") == 0) {
    return dir_has_any_entry(state_dir) ? 0 : 1;
  } else if (strcmp(cmd, "pause") == 0) {
    DIR *ud = opendir(run_root);
    if (!ud) return 0;
    struct dirent *uent;
    while ((uent = readdir(ud)) != NULL) {
      if (!is_numeric(uent->d_name)) continue;
      char rdir[256], hdir[300];
      snprintf(rdir, sizeof(rdir), "%.200s/%.32s", run_root, uent->d_name);
      snprintf(hdir, sizeof(hdir), "%s/hypr", rdir);
      DIR *hd = opendir(hdir);
      if (!hd) continue;
      struct dirent *hent;
      while ((hent = readdir(hd)) != NULL) {
        if (hent->d_name[0] == '.') continue;
        char idir[512];
        snprintf(idir, sizeof(idir), "%s/%.127s", hdir, hent->d_name);
        if (!dir_exists(idir)) continue;

        mkdir_p(state_dir);
        char sf[640];
        snprintf(sf, sizeof(sf), "%.400s/%.127s", state_dir, hent->d_name);
        if (!file_exists(sf)) {
          char da[16], se[16];
          if (!hypr_option_bool(rdir, hent->d_name, "misc.disable_autoreload", da, sizeof(da)) ||
              !hypr_option_bool(rdir, hent->d_name, "debug.suppress_errors", se, sizeof(se))) {
            continue;
          }
          FILE *fp = fopen(sf, "w");
          if (fp) {
            fprintf(fp, "%s\t%s\t%s\n", rdir, da, se);
            fclose(fp);
          }
        }
        hypr_eval_instance(rdir, hent->d_name,
                           "hl.config({ misc = { disable_autoreload = true }, debug = { suppress_errors = true } })");
      }
      closedir(hd);
    }
    closedir(ud);
    return 0;
  } else if (strcmp(cmd, "resume") == 0) {
    DIR *sd = opendir(state_dir);
    if (!sd) return 0;
    struct dirent *sent;
    while ((sent = readdir(sd)) != NULL) {
      if (sent->d_name[0] == '.') continue;
      char sf[640];
      snprintf(sf, sizeof(sf), "%.400s/%.127s", state_dir, sent->d_name);
      if (!file_exists(sf)) continue;

      char line[512];
      if (read_small_file(sf, line, sizeof(line))) {
        char *t1 = strchr(line, '\t');
        char *t2 = t1 ? strchr(t1 + 1, '\t') : NULL;
        if (t1 && t2) {
          *t1 = '\0';
          *t2 = '\0';
          const char *rdir = line;
          const char *da = t1 + 1;
          const char *se = t2 + 1;
          char lockf[512], pid_str[64] = "";
          snprintf(lockf, sizeof(lockf), "%.250s/hypr/%.127s/hyprland.lock", rdir, sent->d_name);
          read_small_file(lockf, pid_str, sizeof(pid_str));
          if (dir_exists(rdir) && !is_pid_deleted_exe(proc_root, pid_str)) {
            char e1[160], e2[256];
            snprintf(e1, sizeof(e1), "hl.config({ debug = { suppress_errors = %.16s } })", se);
            snprintf(e2, sizeof(e2),
                     "hl.config({ misc = { disable_autoreload = %.16s }, debug = { suppress_errors = %.16s } })",
                     da, se);
            hypr_eval_instance(rdir, sent->d_name, e1);
            char *rr = hypr_ipc_query(rdir, sent->d_name, "reload");
            free(rr);
            hypr_eval_instance(rdir, sent->d_name, e2);
          }
        }
      }
      unlink(sf);
    }
    closedir(sd);
    rmdir(state_dir);
    return 0;
  }

  fprintf(stderr, "Usage: omarchy-hyprland-reload-guard pause|resume|paused\n");
  return 1;
}
