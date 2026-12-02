#include "common.h"

int main(void) {
  const char *home = get_home();
  char om_path[PATH_MAX], app_dir[PATH_MAX], region[128] = "global";
  omarchy_dir(om_path, sizeof(om_path));
  snprintf(app_dir, sizeof(app_dir), "%s/.local/share/applications", home);
  mkdir_p(app_dir);

  char *reg_av[] = {"omarchy-region", NULL};
  if (run_cmd_capture(reg_av, region, sizeof(region)) != 0 || !region[0]) {
    snprintf(region, sizeof(region), "global");
  }

  char reg_list[PATH_MAX];
  snprintf(reg_list, sizeof(reg_list), "%s/default/regions/%s/applications",
           om_path, region);

  char *av[256];
  int ac = 0;
  av[ac++] = "cp";
  av[ac++] = "-t";
  av[ac++] = app_dir;
  av[ac++] = "--";

  char *txt = read_file_alloc(reg_list, NULL);
  char *allocated[240];
  int nalloc = 0;
  if (txt) {
    char *line = txt;
    while (line && *line && ac < 250) {
      char *nl = strchr(line, '\n');
      if (nl) *nl = '\0';
      char *hash = strchr(line, '#');
      if (hash) *hash = '\0';
      char *p = line;
      while (*p && isspace((unsigned char)*p)) p++;
      size_t l = strlen(p);
      while (l > 0 && isspace((unsigned char)p[l - 1])) p[--l] = '\0';
      if (l > 0) {
        char dpath[PATH_MAX];
        snprintf(dpath, sizeof(dpath), "%s/applications/%s.desktop", om_path, p);
        allocated[nalloc] = strdup(dpath);
        av[ac++] = allocated[nalloc++];
      }
      line = nl ? nl + 1 : NULL;
    }
    free(txt);
  }

  char *cp_av[] = {"omarchy-cmd-present", "alacritty", NULL};
  if (run_cmd_alloc(cp_av, 1000, false, NULL) == 0 && ac < 254) {
    char alap[PATH_MAX];
    snprintf(alap, sizeof(alap), "%s/default/alacritty/Alacritty.desktop",
             om_path);
    allocated[nalloc] = strdup(alap);
    av[ac++] = allocated[nalloc++];
  }

  if (nalloc > 0) {
    av[ac] = NULL;
    run_cmd_status(av);
  }
  for (int i = 0; i < nalloc; i++) free(allocated[i]);

  char *udb[] = {"update-desktop-database", app_dir, NULL};
  return run_cmd_status(udb);
}
