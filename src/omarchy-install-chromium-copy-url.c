#include "common.h"
#include "json.h"

int main(void) {
  char om_path[PATH_MAX];
  omarchy_dir(om_path, sizeof(om_path));

  const char *host_name = "com.omarchy.copy_url";
  char host_path[PATH_MAX], tmpl_path[PATH_MAX];
  snprintf(host_path, sizeof(host_path),
           "%s/bin/omarchy-chromium-copy-url-host", om_path);
  snprintf(tmpl_path, sizeof(tmpl_path),
           "%s/default/chromium/native-messaging-hosts/%s.json", om_path,
           host_name);

  char *tmpl = read_file_alloc(tmpl_path, NULL);
  if (!tmpl) return 1;

  JSB out = {0};
  const char *p = tmpl;
  const char *ph;
  while ((ph = strstr(p, "__HOST_PATH__")) != NULL) {
    jsb_append_n(&out, p, (size_t)(ph - p));
    jsb_append(&out, host_path);
    p = ph + 13;
  }
  jsb_append(&out, p);
  if (out.len == 0 || out.buf[out.len - 1] != '\n') jsb_append_c(&out, '\n');
  free(tmpl);

  static const char *const dirs[] = {".config/chromium",
                                     ".config/google-chrome",
                                     ".config/google-chrome-beta",
                                     ".config/google-chrome-unstable",
                                     ".config/BraveSoftware/Brave-Browser",
                                     ".config/BraveSoftware/Brave-Browser-Beta",
                                     ".config/BraveSoftware/Brave-Browser-Nightly",
                                     ".config/BraveSoftware/Brave-Origin",
                                     ".config/BraveSoftware/Brave-Origin-Beta",
                                     ".config/BraveSoftware/Brave-Origin-Nightly",
                                     ".config/microsoft-edge",
                                     ".config/microsoft-edge-dev",
                                     NULL};

  const char *home = get_home();
  for (int i = 0; dirs[i]; i++) {
    char nm_dir[PATH_MAX], dst[PATH_MAX];
    snprintf(nm_dir, sizeof(nm_dir), "%s/%s/NativeMessagingHosts", home,
             dirs[i]);
    mkdir_p(nm_dir);
    snprintf(dst, sizeof(dst), "%s/%s.json", nm_dir, host_name);
    if (!write_file_atomic(dst, out.buf, out.len, 0644)) {
      free(out.buf);
      return 1;
    }
  }
  free(out.buf);
  return 0;
}
