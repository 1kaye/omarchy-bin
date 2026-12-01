#include "common.h"

int main(int argc, char **argv) {
  if (argc < 2 || !argv[1][0]) {
    fprintf(stderr, "Usage: omarchy-drive-unlock <device>\n");
    return 1;
  }
  const char *device = argv[1];

  char uuid[128] = "";
  char *u_argv[] = {"lsblk", "-dno", "UUID", (char *)device, NULL};
  if (run_cmd_capture(u_argv, uuid, sizeof(uuid)) == 0 && uuid[0]) {
    bool ok = true;
    for (char *q = uuid; *q; q++) {
      *q = (char)tolower((unsigned char)*q);
      if (!isxdigit((unsigned char)*q) && *q != '-') {
        ok = false;
        break;
      }
    }
    if (ok) {
      char keyfile[640];
      snprintf(keyfile, sizeof(keyfile), "%s/.config/omarchy/drive-keys/%s",
               get_home(), uuid);
      if (file_exists(keyfile)) {
        char *unlock_argv[] = {"udisksctl", "unlock", "--no-user-interaction",
                               "--block-device", (char *)device, "--key-file",
                               keyfile, NULL};
        if (run_cmd_capture(unlock_argv, NULL, 0) == 0) return 0;
      }
    }
  }

  char disk[128] = "", name[256] = "", size[64] = "";
  char *pk_argv[] = {"lsblk", "-dno", "PKNAME", (char *)device, NULL};
  run_cmd_capture(pk_argv, disk, sizeof(disk));

  char *lb_argv[] = {"lsblk", "-dno", "LABEL", (char *)device, NULL};
  run_cmd_capture(lb_argv, name, sizeof(name));

  if (!name[0]) {
    char dpath[256];
    const char *base = (strncmp(device, "/dev/", 5) == 0) ? device + 5 : device;
    snprintf(dpath, sizeof(dpath), "/dev/%s", disk[0] ? disk : base);
    char *md_argv[] = {"lsblk", "-dno", "MODEL", dpath, NULL};
    run_cmd_capture(md_argv, name, sizeof(name));
    size_t l = strlen(name);
    while (l > 0 && name[l - 1] == ' ') name[--l] = '\0';
  }

  char *sz_argv[] = {"lsblk", "-dno", "SIZE", (char *)device, NULL};
  run_cmd_capture(sz_argv, size, sizeof(size));
  char sz_clean[64];
  size_t j = 0;
  for (char *q = size; *q && j + 1 < sizeof(sz_clean); q++) {
    if (*q != ' ') sz_clean[j++] = *q;
  }
  sz_clean[j] = '\0';

  char label[384];
  if (name[0]) {
    snprintf(label, sizeof(label), "%s \xc2\xb7 %s", name, sz_clean);
  } else {
    snprintf(label, sizeof(label), "%s", sz_clean);
  }

  char *sh_argv[] = {"omarchy-shell", "-q", "omarchy.polkit", "unlockDrive",
                     (char *)device, label, NULL};
  return run_cmd_capture(sh_argv, NULL, 0);
}
