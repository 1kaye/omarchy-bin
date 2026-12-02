#include "common.h"

static bool is_touchpad_i2c(const char *dev_path) {
  DIR *d = opendir(dev_path);
  if (!d) return false;
  bool found = false;
  struct dirent *ent;
  while ((ent = readdir(d)) != NULL) {
    if (ent->d_name[0] == '.') continue;
    char inp_dir[PATH_MAX];
    snprintf(inp_dir, sizeof(inp_dir), "%s/%s/input", dev_path, ent->d_name);
    DIR *id = opendir(inp_dir);
    if (!id) continue;
    struct dirent *ient;
    while ((ient = readdir(id)) != NULL) {
      if (strncmp(ient->d_name, "input", 5) != 0) continue;
      char full[PATH_MAX];
      snprintf(full, sizeof(full), "%s/%s", inp_dir, ient->d_name);
      char *av[] = {"udevadm", "info", "--query=property", full, NULL};
      char *out = NULL;
      if (run_cmd_alloc(av, 2000, false, &out) == 0 && out) {
        char *line = out;
        while (line && *line) {
          char *nl = strchr(line, '\n');
          if (nl) *nl = '\0';
          if (strcmp(line, "ID_INPUT_TOUCHPAD=1") == 0) {
            found = true;
            break;
          }
          if (!nl) break;
          line = nl + 1;
        }
      }
      free(out);
      if (found) break;
    }
    closedir(id);
    if (found) break;
  }
  closedir(d);
  return found;
}

static bool sudo_write_str(const char *target_path, const char *str) {
  int pfd[2];
  if (pipe(pfd) < 0) return false;
  pid_t pid = fork();
  if (pid < 0) {
    close(pfd[0]);
    close(pfd[1]);
    return false;
  }
  if (pid == 0) {
    close(pfd[1]);
    dup2(pfd[0], STDIN_FILENO);
    close(pfd[0]);
    int dn = open("/dev/null", O_WRONLY);
    if (dn >= 0) {
      dup2(dn, STDOUT_FILENO);
      close(dn);
    }
    char *av[] = {"sudo", "tee", (char *)target_path, NULL};
    execvp(av[0], av);
    _exit(127);
  }
  close(pfd[0]);
  size_t len = strlen(str);
  ssize_t w = write(pfd[1], str, len);
  ssize_t w2 = write(pfd[1], "\n", 1);
  (void)w;
  (void)w2;
  close(pfd[1]);
  int st = 0;
  waitpid(pid, &st, 0);
  return WIFEXITED(st) && WEXITSTATUS(st) == 0;
}

int main(void) {
  printf("Releasing the trackpad in Hyprland...\n");
  fflush(stdout);

  char *cyc[] = {"omarchy-toggle-input-device", "touchpad", "cycle", NULL};
  run_cmd_status(cyc);

  const char *drv_env = getenv("OMARCHY_I2C_HID_DRIVER_PATH");
  const char *driver =
      (drv_env && drv_env[0]) ? drv_env : "/sys/bus/i2c/drivers/i2c_hid_acpi";

  DIR *d = opendir(driver);
  if (d) {
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
      if (strncmp(ent->d_name, "i2c-", 4) != 0) continue;
      char dev_path[PATH_MAX];
      snprintf(dev_path, sizeof(dev_path), "%s/%s", driver, ent->d_name);
      if (!path_exists(dev_path)) continue;
      if (!is_touchpad_i2c(dev_path)) continue;

      printf("Resetting %s via i2c_hid_acpi unbind/rebind...\n", ent->d_name);
      fflush(stdout);
      char unbind_p[PATH_MAX], bind_p[PATH_MAX];
      snprintf(unbind_p, sizeof(unbind_p), "%s/unbind", driver);
      snprintf(bind_p, sizeof(bind_p), "%s/bind", driver);
      sudo_write_str(unbind_p, ent->d_name);
      sleep(1);
      sudo_write_str(bind_p, ent->d_name);
      printf("Done\n");
    }
    closedir(d);
  }

  char *mods = read_file_alloc("/proc/modules", NULL);
  if (mods && strstr(mods, "intel_quicki2c")) {
    printf("Reloading intel_quicki2c...\n");
    fflush(stdout);
    char *m1[] = {"sudo", "modprobe", "-r", "intel_quicki2c", NULL};
    if (run_cmd_status(m1) == 0) {
      char *m2[] = {"sudo", "modprobe", "intel_quicki2c", NULL};
      run_cmd_status(m2);
    }
  }
  free(mods);
  return 0;
}
