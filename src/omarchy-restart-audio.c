#include "common.h"
#include <limits.h>

static bool append_unique_str(char list[][256], int *count, int max_n, const char *val) {
  if (!val || !val[0]) return false;
  for (int i = 0; i < *count; i++) {
    if (strcmp(list[i], val) == 0) return false;
  }
  if (*count >= max_n) return false;
  snprintf(list[*count], 256, "%s", val);
  (*count)++;
  return true;
}

static bool usb_device_for_card(const char *card_num, char *out, size_t out_sz) {
  char link_path[128], resolved[PATH_MAX];
  snprintf(link_path, sizeof(link_path), "/sys/class/sound/card%s", card_num);
  if (!realpath(link_path, resolved)) return false;

  while (strcmp(resolved, "/") != 0) {
    char p1[PATH_MAX + 16], p2[PATH_MAX + 16], p3[PATH_MAX + 16], p4[PATH_MAX + 16];
    snprintf(p1, sizeof(p1), "%s/idVendor", resolved);
    snprintf(p2, sizeof(p2), "%s/idProduct", resolved);
    snprintf(p3, sizeof(p3), "%s/busnum", resolved);
    snprintf(p4, sizeof(p4), "%s/devnum", resolved);
    if (file_exists(p1) && file_exists(p2) && file_exists(p3) && file_exists(p4)) {
      const char *slash = strrchr(resolved, '/');
      snprintf(out, out_sz, "%s", slash ? slash + 1 : resolved);
      return true;
    }
    char *slash = strrchr(resolved, '/');
    if (!slash || slash == resolved) break;
    *slash = '\0';
  }
  return false;
}

static bool audio_process_blocked_on_usb(void) {
  DIR *d = opendir("/proc");
  if (!d) return false;
  struct dirent *ent;
  bool blocked = false;
  while ((ent = readdir(d)) != NULL) {
    if (!is_numeric(ent->d_name)) continue;
    char cpath[128], wpath[128], comm[64], wchan[128];
    snprintf(cpath, sizeof(cpath), "/proc/%s/comm", ent->d_name);
    snprintf(wpath, sizeof(wpath), "/proc/%s/wchan", ent->d_name);
    if (!read_small_file(cpath, comm, sizeof(comm))) continue;
    if (strcmp(comm, "wireplumber") != 0 && strcmp(comm, "pipewire") != 0) continue;
    if (!read_small_file(wpath, wchan, sizeof(wchan))) continue;
    if (strstr(wchan, "usb") != NULL) {
      blocked = true;
      break;
    }
  }
  closedir(d);
  return blocked;
}

static void collect_usb_audio_devices(char devs[][256], int *count, int max_n) {
  DIR *d = opendir("/sys/class/sound");
  if (!d) return;
  struct dirent *ent;
  while ((ent = readdir(d)) != NULL) {
    if (strncmp(ent->d_name, "card", 4) != 0 || !is_numeric(ent->d_name + 4)) continue;
    char dev[256];
    if (usb_device_for_card(ent->d_name + 4, dev, sizeof(dev))) {
      append_unique_str(devs, count, max_n, dev);
    }
  }
  closedir(d);
}

static void backup_and_filter_file(const char *path,
                                   bool (*drop_line)(const char *line)) {
  if (!file_exists(path)) return;
  char bak[640];
  snprintf(bak, sizeof(bak), "%s.bak.%lld", path, (long long)time(NULL));
  copy_file(path, bak);

  FILE *in = fopen(path, "r");
  if (!in) return;
  size_t cap = 4096, len = 0;
  char *buf = malloc(cap);
  if (!buf) {
    fclose(in);
    return;
  }
  buf[0] = '\0';
  char line[1024];
  while (fgets(line, sizeof(line), in)) {
    if (drop_line(line)) continue;
    size_t ll = strlen(line);
    if (len + ll + 16 >= cap) {
      cap = (len + ll + 16) * 2;
      char *nb = realloc(buf, cap);
      if (!nb) break;
      buf = nb;
    }
    memcpy(buf + len, line, ll);
    len += ll;
    buf[len] = '\0';
  }
  fclose(in);

  FILE *out = fopen(path, "w");
  if (out) {
    fputs(buf, out);
    fclose(out);
  }
  free(buf);
}

static bool drop_default_node(const char *line) {
  const char *p1 = "default.configured.audio.sink=alsa_output.usb-";
  if (strncmp(line, p1, strlen(p1)) == 0) return true;
  const char *p2 = "default.configured.audio.sink.";
  if (strncmp(line, p2, strlen(p2)) == 0) {
    const char *q = line + strlen(p2);
    if (isdigit((unsigned char)*q)) {
      while (isdigit((unsigned char)*q)) q++;
      if (strncmp(q, "=alsa_output.usb-", 17) == 0) return true;
    }
  }
  return false;
}

static bool drop_default_route(const char *line) {
  return strncmp(line, "alsa_card.usb-", 14) == 0;
}

static void clear_usb_audio_defaults(void) {
  const char *sh = getenv("XDG_STATE_HOME");
  char state_dir[512], fn1[600], fn2[600];
  if (sh && sh[0]) snprintf(state_dir, sizeof(state_dir), "%.450s/wireplumber", sh);
  else snprintf(state_dir, sizeof(state_dir), "%.450s/.local/state/wireplumber", get_home());
  if (!dir_exists(state_dir)) return;

  snprintf(fn1, sizeof(fn1), "%s/default-nodes", state_dir);
  snprintf(fn2, sizeof(fn2), "%s/default-routes", state_dir);
  backup_and_filter_file(fn1, drop_default_node);
  backup_and_filter_file(fn2, drop_default_route);
}

static void collect_stuck_usb_audio_devices(char devs[][256], int *count, int max_n) {
  DIR *cd = opendir("/proc/asound");
  if (!cd) return;
  struct dirent *cent;
  while ((cent = readdir(cd)) != NULL) {
    if (strncmp(cent->d_name, "card", 4) != 0 || !is_numeric(cent->d_name + 4)) continue;
    char cdir[320];
    snprintf(cdir, sizeof(cdir), "/proc/asound/%s", cent->d_name);
    DIR *pd = opendir(cdir);
    if (!pd) continue;
    struct dirent *pent;
    while ((pent = readdir(pd)) != NULL) {
      if (strncmp(pent->d_name, "pcm", 3) != 0) continue;
      size_t pl = strlen(pent->d_name);
      if (pl < 4 || pent->d_name[pl - 1] != 'p') continue;
      char pdir[400];
      snprintf(pdir, sizeof(pdir), "%s/%s", cdir, pent->d_name);
      DIR *sd = opendir(pdir);
      if (!sd) continue;
      struct dirent *sent;
      while ((sent = readdir(sd)) != NULL) {
        if (strncmp(sent->d_name, "sub", 3) != 0) continue;
        char stpath[512];
        snprintf(stpath, sizeof(stpath), "%s/%s/status", pdir, sent->d_name);
        FILE *fp = fopen(stpath, "r");
        if (!fp) continue;
        char line[256], st_val[64] = "", pid_val[32] = "";
        while (fgets(line, sizeof(line), fp)) {
          if (strncmp(line, "state:", 6) == 0) sscanf(line + 6, " %63s", st_val);
          else if (strncmp(line, "owner_pid", 9) == 0) {
            const char *col = strchr(line, ':');
            if (col) sscanf(col + 1, " %31s", pid_val);
          }
        }
        fclose(fp);
        if (strcmp(st_val, "SETUP") != 0 || !is_numeric(pid_val)) continue;
        char comm_p[64], comm[64];
        snprintf(comm_p, sizeof(comm_p), "/proc/%s/comm", pid_val);
        if (!read_small_file(comm_p, comm, sizeof(comm))) continue;
        if (strcmp(comm, "wireplumber") != 0 && strcmp(comm, "pipewire") != 0) continue;
        char dev[256];
        if (usb_device_for_card(cent->d_name + 4, dev, sizeof(dev))) {
          append_unique_str(devs, count, max_n, dev);
        }
      }
      closedir(sd);
    }
    closedir(pd);
  }
  closedir(cd);
}

static bool reset_usb_audio_device(const char *device) {
  char sysfs[512], bpath[600], dpath[600], ppath[600];
  snprintf(sysfs, sizeof(sysfs), "/sys/bus/usb/devices/%s", device);
  if (!dir_exists(sysfs)) return false;

  if (!cmd_in_path("usbreset")) {
    printf("usbreset is not installed; replug or power-cycle %s to recover it.\n", device);
    return false;
  }

  snprintf(bpath, sizeof(bpath), "%s/busnum", sysfs);
  snprintf(dpath, sizeof(dpath), "%s/devnum", sysfs);
  snprintf(ppath, sizeof(ppath), "%s/product", sysfs);
  char bstr[16], dstr[16], prod[256];
  if (!read_small_file(bpath, bstr, sizeof(bstr)) ||
      !read_small_file(dpath, dstr, sizeof(dstr))) {
    return false;
  }
  if (!read_small_file(ppath, prod, sizeof(prod)) || !prod[0]) {
    snprintf(prod, sizeof(prod), "%s", device);
  }

  char bus_dev[32];
  snprintf(bus_dev, sizeof(bus_dev), "%03d/%03d", atoi(bstr), atoi(dstr));
  printf("\nResetting stuck USB audio device: %s (%s)...\n", prod, bus_dev);

  char *rst[] = {"sudo", "usbreset", bus_dev, NULL};
  if (run_cmd_alloc(rst, 25000, false, NULL) == 0) return true;

  printf("Could not reset %s automatically. Replug or power-cycle it, then run omarchy-restart-audio again.\n",
         prod);
  return false;
}

static bool recover_stuck_usb_audio(void) {
  char devs[32][256];
  int count = 0;
  collect_stuck_usb_audio_devices(devs, &count, 32);

  if (count == 0 && audio_process_blocked_on_usb()) {
    printf("Audio service is blocked in USB I/O; resetting USB audio devices...\n");
    clear_usb_audio_defaults();
    collect_usb_audio_devices(devs, &count, 32);
  }

  if (count == 0) return false;
  int reset_count = 0;
  for (int i = 0; i < count; i++) {
    if (reset_usb_audio_device(devs[i])) reset_count++;
  }
  return reset_count > 0;
}

static bool restart_audio_services(void) {
  printf("Restarting audio services...\n\n");
  fflush(stdout);

  char *rst[] = {"systemctl", "--user", "restart",
                 "wireplumber.service", "pipewire.service", "pipewire-pulse.service",
                 NULL};
  if (run_cmd_alloc(rst, 25000, false, NULL) == 0) return true;

  printf("\nAudio services did not restart cleanly. Forcing stuck services down...\n\n");
  fflush(stdout);
  char *c1[] = {"systemctl", "--user", "cancel", NULL};
  char *c2[] = {"systemctl", "--user", "kill", "--kill-whom=all", "--signal=KILL",
                "wireplumber.service", "pipewire.service", "pipewire-pulse.service", NULL};
  char *c3[] = {"systemctl", "--user", "reset-failed",
                "wireplumber.service", "pipewire.service", "pipewire-pulse.service", NULL};
  run_cmd_capture(c1, NULL, 0);
  run_cmd_capture(c2, NULL, 0);
  run_cmd_capture(c3, NULL, 0);

  char *st[] = {"systemctl", "--user", "start",
                "pipewire.service", "pipewire-pulse.service", "wireplumber.service", NULL};
  return run_cmd_alloc(st, 25000, false, NULL) == 0;
}

static bool wpctl_healthy(void) {
  char *argv[] = {"wpctl", "status", NULL};
  return run_cmd_alloc(argv, 5000, false, NULL) == 0;
}

int main(void) {
  restart_audio_services();

  if (!wpctl_healthy()) {
    printf("\nPipeWire is still not responding. Checking for stuck USB audio devices...\n");
    if (recover_stuck_usb_audio()) {
      printf("\nRestarting audio services after USB audio reset...\n\n");
      restart_audio_services();
    } else {
      printf("No stuck USB audio device was detected automatically.\n");
    }
  }

  sleep(2);

  printf("\nAudio status:\n\n");
  char *wp[] = {"wpctl", "status", NULL};
  char *st_out = NULL;
  int rc = run_cmd_alloc(wp, 5000, false, &st_out);
  if (st_out && st_out[0]) printf("%s\n", st_out);
  free(st_out);
  if (rc != 0) {
    printf("Audio services are still not responding. Try replugging or power-cycling the selected USB audio device.\n");
    return 1;
  }
  return 0;
}
