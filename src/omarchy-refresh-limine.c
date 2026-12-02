#include "common.h"

int main(void) {
  char *bav[] = {"omarchy-boot-backend", NULL};
  char backend[64] = "";
  run_cmd_capture(bav, backend, sizeof(backend));

  if (strcmp(backend, "systemd-boot") == 0) {
    printf(
        "This machine boots with systemd-boot, so there is no Limine config to "
        "reset\n");
    return 0;
  }

  char mid[128] = "";
  if (read_small_file("/etc/machine-id", mid, sizeof(mid)) && mid[0]) {
    char legacy_uki[PATH_MAX];
    snprintf(legacy_uki, sizeof(legacy_uki), "/boot/EFI/Linux/%s_linux.efi",
             mid);
    char *t1[] = {"sudo", "test", "-f", "/boot/EFI/Linux/omarchy_linux.efi",
                  NULL};
    char *t2[] = {"sudo", "test", "-f", legacy_uki, NULL};
    if (run_cmd_status(t1) == 0 && run_cmd_status(t2) == 0) {
      printf("Cleanup extra UKI\n");
      char *rm[] = {"sudo", "rm", "-f", legacy_uki, NULL};
      run_cmd_status(rm);
    }
  }

  printf("Resetting limine config\n");
  fflush(stdout);

  char om_path[PATH_MAX], src_lim[PATH_MAX];
  omarchy_dir(om_path, sizeof(om_path));
  snprintf(src_lim, sizeof(src_lim), "%s/default/limine/limine.conf", om_path);

  char *mv[] = {"sudo", "mv", "/boot/limine.conf", "/boot/limine.conf.bak",
                NULL};
  run_cmd_status(mv);

  char *cp[] = {"sudo", "cp", src_lim, "/boot/limine.conf", NULL};
  run_cmd_status(cp);

  char *upd[] = {"sudo", "limine-update", NULL};
  run_cmd_status(upd);

  char *syn[] = {"sudo", "limine-snapper-sync", NULL};
  run_cmd_status(syn);
  return 0;
}
