#include "common.h"
#include "json.h"

static bool contains_ci(const char *hay, const char *needle) {
  size_t nlen = strlen(needle);
  for (const char *p = hay; *p; p++) {
    if (strncasecmp(p, needle, nlen) == 0) return true;
  }
  return false;
}

static bool is_udev_touchpad(const char *event_path, const char *udev_data_path) {
  char dev_file[PATH_MAX], dev_id[128];
  snprintf(dev_file, sizeof(dev_file), "%s/dev", event_path);
  if (read_small_file(dev_file, dev_id, sizeof(dev_id)) && dev_id[0]) {
    char udata[PATH_MAX];
    snprintf(udata, sizeof(udata), "%s/c%s", udev_data_path, dev_id);
    char *content = read_file_alloc(udata, NULL);
    if (content) {
      bool found = false;
      char *line = content;
      while (line && *line) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = '\0';
        if (strcmp(line, "E:ID_INPUT_TOUCHPAD=1") == 0) {
          found = true;
          break;
        }
        if (!nl) break;
        line = nl + 1;
      }
      free(content);
      return found;
    }
  }

  char *av[] = {"udevadm", "info", "--query=property", (char *)event_path, NULL};
  char *out = NULL;
  bool match = false;
  if (run_cmd_alloc(av, 2000, false, &out) == 0 && out) {
    char *line = out;
    while (line && *line) {
      char *nl = strchr(line, '\n');
      if (nl) *nl = '\0';
      if (strcmp(line, "ID_INPUT_TOUCHPAD=1") == 0) {
        match = true;
        break;
      }
      if (!nl) break;
      line = nl + 1;
    }
  }
  free(out);
  return match;
}

int main(void) {
  char *dev_json = hypr_ipc_query(NULL, NULL, "j/devices");
  if (!dev_json) return 0;

  JVal *root = jparse(dev_json);
  free(dev_json);
  if (!root || root->type != J_OBJ) {
    jval_free(root);
    return 0;
  }

  JVal *mice = jobj_get(root, "mice");
  char device[256] = "";
  if (mice && mice->type == J_ARR) {
    for (size_t i = 0; i < mice->u.arr.count; i++) {
      JVal *m = mice->u.arr.items[i];
      const char *name = (m && m->type == J_OBJ) ? jobj_get_str(m, "name", NULL) : NULL;
      if (!name) continue;
      if (strncasecmp(name, "iptsd-virtual-touchpad", 22) == 0) {
        snprintf(device, sizeof(device), "%s", name);
        break;
      }
      if (!device[0] &&
          (contains_ci(name, "touchpad") || contains_ci(name, "trackpad"))) {
        snprintf(device, sizeof(device), "%s", name);
      }
    }
  }

  if (!device[0] && mice && mice->type == J_ARR) {
    const char *ic_env = getenv("OMARCHY_INPUT_CLASS_PATH");
    const char *ud_env = getenv("OMARCHY_UDEV_DATA_PATH");
    const char *input_class = (ic_env && ic_env[0]) ? ic_env : "/sys/class/input";
    const char *udev_data = (ud_env && ud_env[0]) ? ud_env : "/run/udev/data";

    DIR *d = opendir(input_class);
    if (d) {
      struct dirent *ent;
      while ((ent = readdir(d)) != NULL) {
        if (strncmp(ent->d_name, "event", 5) != 0) continue;
        char ev_path[PATH_MAX], name_path[PATH_MAX], raw_name[256];
        snprintf(ev_path, sizeof(ev_path), "%s/%s", input_class, ent->d_name);
        snprintf(name_path, sizeof(name_path), "%s/device/name", ev_path);
        if (!read_small_file(name_path, raw_name, sizeof(raw_name))) continue;

        for (size_t k = 0; raw_name[k]; k++) {
          unsigned char c = (unsigned char)raw_name[k];
          if (c == ' ' || c == ',' || c == '\n') raw_name[k] = '-';
          else raw_name[k] = (char)tolower(c);
        }

        const char *matched_mouse = NULL;
        size_t rlen = strlen(raw_name);
        for (size_t i = 0; i < mice->u.arr.count; i++) {
          JVal *m = mice->u.arr.items[i];
          const char *mname = (m && m->type == J_OBJ) ? jobj_get_str(m, "name", NULL) : NULL;
          if (!mname) continue;
          if (strcmp(mname, raw_name) == 0 ||
              (strncmp(mname, raw_name, rlen) == 0 && mname[rlen] == '-' &&
               is_numeric(mname + rlen + 1))) {
            matched_mouse = mname;
            break;
          }
        }
        if (!matched_mouse) continue;
        if (!is_udev_touchpad(ev_path, udev_data)) continue;
        snprintf(device, sizeof(device), "%s", matched_mouse);
        break;
      }
      closedir(d);
    }
  }

  if (device[0]) printf("%s\n", device);
  bool found = device[0] != '\0';
  jval_free(root);
  return found ? 0 : 1;
}
