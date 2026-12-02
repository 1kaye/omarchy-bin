#include "common.h"
#include <sys/utsname.h>

static void contradiction(const char *msg) {
  fprintf(stderr, "Error: contradictory platform identity: %s\n", msg);
  exit(1);
}

static bool same_inode_paths(const char *a, const char *b) {
  struct stat sa, sb;
  return stat(a, &sa) == 0 && stat(b, &sb) == 0 && sa.st_dev == sb.st_dev &&
         sa.st_ino == sb.st_ino;
}

static bool is_booted(const char *image_root, const char *proc) {
  char sysd_dir[PATH_MAX];
  snprintf(sysd_dir, sizeof(sysd_dir), "%s/run/systemd/system",
           image_root ? image_root : "");
  if (!dir_exists(sysd_dir)) return false;

  if (proc && proc[0]) {
    char p1root[PATH_MAX], iroot[PATH_MAX];
    snprintf(p1root, sizeof(p1root), "%s/1/root", proc);
    snprintf(iroot, sizeof(iroot), "%s/", image_root ? image_root : "");
    if (path_exists(p1root) && !same_inode_paths(p1root, iroot)) return false;

    char p1comm[PATH_MAX], comm[128] = "";
    snprintf(p1comm, sizeof(p1comm), "%s/1/comm", proc);
    if (access(p1comm, R_OK) == 0) {
      if (!read_small_file(p1comm, comm, sizeof(comm)) ||
          strcmp(comm, "systemd") != 0) {
        return false;
      }
    }
  }
  return true;
}

static bool is_trusted(const char *path, uid_t expected_owner) {
  struct stat st;
  if (lstat(path, &st) != 0 || S_ISLNK(st.st_mode)) return false;
  return st.st_uid == expected_owner && (st.st_mode & 022) == 0;
}

static bool known_platform(const char *p) {
  return strcmp(p, "x86") == 0 || strcmp(p, "aarch64") == 0 ||
         strcmp(p, "aarch64-apple") == 0 ||
         strcmp(p, "aarch64-qualcomm") == 0 || strcmp(p, "aarch64-n1x") == 0 ||
         strcmp(p, "aarch64-gb10") == 0;
}

static void read_image_platform(const char *image_dir, const char *manifest,
                                uid_t image_owner, char *out, size_t sz) {
  if (!dir_exists(image_dir) || !file_exists(manifest) ||
      !is_trusted(image_dir, image_owner) ||
      !is_trusted(manifest, image_owner)) {
    fprintf(stderr,
            "Error: the image manifest %s is not a root-owned regular file\n",
            manifest);
    exit(1);
  }

  char *txt = read_file_alloc(manifest, NULL);
  if (!txt) exit(1);

  char format[64] = "", platform[64] = "";
  char *line = txt;
  while (line && *line) {
    char *nl = strchr(line, '\n');
    if (nl) *nl = '\0';
    if (line[0] && line[0] != '#') {
      char *eq = strchr(line, '=');
      if (!eq) {
        fprintf(stderr, "Error: the image manifest %s is malformed: %s\n",
                manifest, line);
        free(txt);
        exit(1);
      }
      *eq = '\0';
      if (strcmp(line, "format") == 0) {
        snprintf(format, sizeof(format), "%s", eq + 1);
      } else if (strcmp(line, "platform") == 0) {
        snprintf(platform, sizeof(platform), "%s", eq + 1);
      }
    }
    line = nl ? nl + 1 : NULL;
  }
  free(txt);

  if (strcmp(format, "1") != 0) {
    fprintf(stderr, "Error: the image manifest %s is not format=1\n", manifest);
    exit(1);
  }
  if (strcmp(platform, "apple-silicon") == 0) {
    snprintf(platform, sizeof(platform), "aarch64-apple");
  } else if (strcmp(platform, "generic-aarch64") == 0) {
    snprintf(platform, sizeof(platform), "aarch64");
  } else if (strcmp(platform, "generic") == 0) {
    snprintf(platform, sizeof(platform), "x86");
  } else if (strcmp(platform, "qualcomm") == 0) {
    snprintf(platform, sizeof(platform), "aarch64-qualcomm");
  }

  if (!known_platform(platform)) {
    fprintf(stderr,
            "Error: the image manifest %s names no known platform: %s\n",
            manifest, platform[0] ? platform : "none");
    exit(1);
  }
  snprintf(out, sz, "%s", platform);
}

int main(void) {
  uid_t euid = geteuid();
  if (euid == 0) setenv("PATH", "/usr/bin", 1);

  const char *p_env = (euid == 0) ? NULL : getenv("OMARCHY_PROC_ROOT");
  const char *s_env = (euid == 0) ? NULL : getenv("OMARCHY_SYS_ROOT");
  const char *i_env = (euid == 0) ? NULL : getenv("OMARCHY_IMAGE_ROOT");
  bool has_fixtures =
      (p_env && p_env[0]) || (s_env && s_env[0]) || (i_env && i_env[0]);

  const char *proc = "/proc";
  const char *sys = "/sys";
  const char *image_root = "";
  char image_dir[PATH_MAX] = "/var/lib/omarchy/image";
  uid_t image_owner = 0;

  char src0[PATH_MAX] = "/proc/device-tree/compatible";
  char src1[PATH_MAX] = "/sys/firmware/devicetree/base/compatible";
  const char *sources[2] = {NULL, NULL};
  int nsources = 0;

  if (!has_fixtures) {
    sources[nsources++] = src0;
    sources[nsources++] = src1;
  } else {
    proc = p_env ? p_env : "";
    sys = s_env ? s_env : "";
    image_root = i_env ? i_env : "";
    if (image_root[0]) {
      snprintf(image_dir, sizeof(image_dir), "%s/var/lib/omarchy/image",
               image_root);
    } else {
      image_dir[0] = '\0';
    }
    image_owner = euid;
    if (proc[0]) {
      snprintf(src0, sizeof(src0), "%s/device-tree/compatible", proc);
      sources[nsources++] = src0;
    }
    if (sys[0]) {
      snprintf(src1, sizeof(src1), "%s/firmware/devicetree/base/compatible",
               sys);
      sources[nsources++] = src1;
    }
  }

  struct utsname uts;
  if (uname(&uts) != 0 || !uts.machine[0]) {
    fprintf(stderr, "Error: cannot read the CPU architecture\n");
    return 1;
  }
  const char *machine = uts.machine;

  if (image_dir[0]) {
    char manifest[PATH_MAX];
    snprintf(manifest, sizeof(manifest), "%s/target", image_dir);
    struct stat lst;
    if (lstat(manifest, &lst) == 0 && !is_booted(image_root, proc)) {
      char plat[64];
      read_image_platform(image_dir, manifest, image_owner, plat, sizeof(plat));
      if (strcmp(plat, "x86") == 0) {
        if (strcmp(machine, "aarch64") == 0) {
          char msg[PATH_MAX + 128];
          snprintf(msg, sizeof(msg),
                   "%s names %s hardware but the CPU is %s", manifest, plat,
                   machine);
          contradiction(msg);
        }
      } else if (strcmp(machine, "aarch64") != 0) {
        char msg[PATH_MAX + 128];
        snprintf(msg, sizeof(msg), "%s names %s hardware but the CPU is %s",
                 manifest, plat, machine);
        contradiction(msg);
      }
      printf("%s\n", plat);
      return 0;
    }
  }

  char vendor[16] = "";
  const char *vendor_source = "";
  for (int i = 0; i < nsources; i++) {
    const char *src = sources[i];
    if (access(src, R_OK) != 0) continue;
    size_t slen = 0;
    char *raw = read_file_alloc(src, &slen);
    if (!raw) continue;

    bool apple = false, qcom = false;
    for (size_t off = 0; off < slen;) {
      const char *tok = raw + off;
      if (strncmp(tok, "apple,", 6) == 0) apple = true;
      if (strncmp(tok, "qcom,", 5) == 0) qcom = true;
      off += strlen(tok) + 1;
    }
    free(raw);

    if (apple && qcom) {
      char msg[PATH_MAX + 64];
      snprintf(msg, sizeof(msg),
               "%s names both Apple and Qualcomm hardware", src);
      contradiction(msg);
    }
    const char *found = apple ? "apple" : (qcom ? "qcom" : "none");
    if (vendor[0] && strcmp(vendor, found) != 0) {
      char msg[PATH_MAX * 2 + 64];
      snprintf(msg, sizeof(msg), "%s says %s but %s says %s", vendor_source,
               vendor, src, found);
      contradiction(msg);
    }
    snprintf(vendor, sizeof(vendor), "%s", found);
    vendor_source = src;
  }

  char n1x_source[PATH_MAX] = "", gb10_source[PATH_MAX] = "";
  if (sys[0]) {
    char acpi_dir[PATH_MAX];
    snprintf(acpi_dir, sizeof(acpi_dir), "%s/bus/acpi/devices", sys);
    DIR *ad = opendir(acpi_dir);
    if (ad) {
      struct dirent *ent;
      while ((ent = readdir(ad)) != NULL) {
        if (strncmp(ent->d_name, "NVDA0200:", 9) == 0) {
          char dp[PATH_MAX];
          snprintf(dp, sizeof(dp), "%s/%s", acpi_dir, ent->d_name);
          if (dir_exists(dp)) {
            snprintf(n1x_source, sizeof(n1x_source), "%s", dp);
            break;
          }
        }
      }
      closedir(ad);
    }

    char pci_dir[PATH_MAX];
    snprintf(pci_dir, sizeof(pci_dir), "%s/bus/pci/devices", sys);
    DIR *pd = opendir(pci_dir);
    if (pd) {
      struct dirent *ent;
      while ((ent = readdir(pd)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        char dp[PATH_MAX], vp[PATH_MAX], devp[PATH_MAX], pv[32], pdev[32];
        snprintf(dp, sizeof(dp), "%s/%s", pci_dir, ent->d_name);
        snprintf(vp, sizeof(vp), "%s/vendor", dp);
        snprintf(devp, sizeof(devp), "%s/device", dp);
        if (!read_small_file(vp, pv, sizeof(pv)) ||
            strcmp(pv, "0x10de") != 0) {
          continue;
        }
        if (!read_small_file(devp, pdev, sizeof(pdev))) continue;
        if (!n1x_source[0] && strcmp(pdev, "0x2e06") == 0) {
          snprintf(n1x_source, sizeof(n1x_source), "%s", dp);
        } else if (!gb10_source[0] && strcmp(pdev, "0x2e12") == 0) {
          snprintf(gb10_source, sizeof(gb10_source), "%s", dp);
        }
        if (n1x_source[0] && gb10_source[0]) break;
      }
      closedir(pd);
    }
  }

  if (n1x_source[0] && gb10_source[0]) {
    char msg[PATH_MAX * 2 + 64];
    snprintf(msg, sizeof(msg), "%s is an NVIDIA N1x but %s is an NVIDIA GB10",
             n1x_source, gb10_source);
    contradiction(msg);
  }

  if (n1x_source[0]) {
    if (strcmp(vendor, "apple") == 0 || strcmp(vendor, "qcom") == 0) {
      char msg[PATH_MAX * 2 + 64];
      snprintf(msg, sizeof(msg), "%s names %s hardware but %s is an NVIDIA N1x",
               vendor_source, vendor, n1x_source);
      contradiction(msg);
    }
    if (strcmp(machine, "aarch64") != 0) {
      char msg[PATH_MAX + 64];
      snprintf(msg, sizeof(msg), "%s is an NVIDIA N1x but the CPU is %s",
               n1x_source, machine);
      contradiction(msg);
    }
    printf("aarch64-n1x\n");
    return 0;
  }

  if (gb10_source[0]) {
    if (strcmp(vendor, "apple") == 0 || strcmp(vendor, "qcom") == 0) {
      char msg[PATH_MAX * 2 + 64];
      snprintf(msg, sizeof(msg),
               "%s names %s hardware but %s is an NVIDIA GB10", vendor_source,
               vendor, gb10_source);
      contradiction(msg);
    }
    if (strcmp(machine, "aarch64") != 0) {
      char msg[PATH_MAX + 64];
      snprintf(msg, sizeof(msg), "%s is an NVIDIA GB10 but the CPU is %s",
               gb10_source, machine);
      contradiction(msg);
    }
    printf("aarch64-gb10\n");
    return 0;
  }

  if (strcmp(vendor, "apple") == 0 || strcmp(vendor, "qcom") == 0) {
    if (strcmp(machine, "aarch64") != 0) {
      char msg[PATH_MAX + 64];
      snprintf(msg, sizeof(msg), "%s names %s hardware but the CPU is %s",
               vendor_source, vendor, machine);
      contradiction(msg);
    }
    if (strcmp(vendor, "apple") == 0) {
      printf("aarch64-apple\n");
    } else {
      char efi_dir[PATH_MAX];
      snprintf(efi_dir, sizeof(efi_dir), "%s/firmware/efi", sys);
      if (!sys[0] || dir_exists(efi_dir)) printf("aarch64-qualcomm\n");
      else printf("aarch64\n");
    }
    return 0;
  }

  printf("%s\n", strcmp(machine, "aarch64") == 0 ? "aarch64" : "x86");
  return 0;
}
