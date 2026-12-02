#include "common.h"
#include <regex.h>
#include "json.h"

typedef struct {
  int focus_id;
  char address[64];
  char cls[256];
  char initial_cls[256];
  char initial_title[512];
} ClientInfo;

static int cmp_client_focus(const void *a, const void *b) {
  const ClientInfo *ca = (const ClientInfo *)a;
  const ClientInfo *cb = (const ClientInfo *)b;
  if (ca->focus_id < cb->focus_id) return -1;
  if (ca->focus_id > cb->focus_id) return 1;
  return 0;
}

int main(int argc, char **argv) {
  const char *app = (argc >= 2) ? argv[1] : "";
  if (!app[0]) {
    fprintf(stderr, "Usage: omarchy-hyprland-focus-app <app-name>\n");
    return 1;
  }

  regex_t re;
  if (regcomp(&re, app, REG_EXTENDED | REG_ICASE | REG_NOSUB) != 0) return 1;

  char *clients_json = hypr_ipc_query(NULL, NULL, "j/clients");
  if (!clients_json) {
    regfree(&re);
    return 1;
  }

  JVal *arr = jparse(clients_json);
  free(clients_json);
  if (!arr || arr->type != J_ARR || arr->u.arr.count == 0) {
    jval_free(arr);
    regfree(&re);
    return 1;
  }

  size_t n = arr->u.arr.count;
  ClientInfo *list = calloc(n, sizeof(ClientInfo));
  size_t cnt = 0;
  for (size_t i = 0; i < n; i++) {
    JVal *c = arr->u.arr.items[i];
    if (!c || c->type != J_OBJ) continue;
    const char *addr = jobj_get_str(c, "address", "");
    if (!addr[0]) continue;
    JVal *fid = jobj_get(c, "focusHistoryID");
    list[cnt].focus_id = (fid && fid->type == J_NUM) ? (int)fid->u.num.d : 0;
    snprintf(list[cnt].address, sizeof(list[cnt].address), "%s", addr);
    snprintf(list[cnt].cls, sizeof(list[cnt].cls), "%s",
             jobj_get_str(c, "class", ""));
    snprintf(list[cnt].initial_cls, sizeof(list[cnt].initial_cls), "%s",
             jobj_get_str(c, "initialClass", ""));
    snprintf(list[cnt].initial_title, sizeof(list[cnt].initial_title), "%s",
             jobj_get_str(c, "initialTitle", ""));
    cnt++;
  }
  jval_free(arr);

  qsort(list, cnt, sizeof(ClientInfo), cmp_client_focus);

  char address[64] = "";
  for (size_t i = 0; i < cnt; i++) {
    if (regexec(&re, list[i].cls, 0, NULL, 0) == 0) {
      snprintf(address, sizeof(address), "%s", list[i].address);
      break;
    }
  }
  if (!address[0]) {
    for (size_t i = 0; i < cnt; i++) {
      if (strcmp(list[i].initial_cls, "org.omarchy.agent") == 0 &&
          regexec(&re, list[i].initial_title, 0, NULL, 0) == 0) {
        snprintf(address, sizeof(address), "%s", list[i].address);
        break;
      }
    }
  }
  free(list);
  regfree(&re);

  if (!address[0]) return 1;

  char cmd1[192], cmd2[96];
  snprintf(cmd1, sizeof(cmd1),
           "dispatch hl.dsp.focus({ window = \"address:%s\" })", address);
  char *r = hypr_ipc_query(NULL, NULL, cmd1);
  if (r && strcmp(r, "ok") == 0) {
    free(r);
    return 0;
  }
  free(r);

  snprintf(cmd2, sizeof(cmd2), "dispatch focuswindow address:%s", address);
  r = hypr_ipc_query(NULL, NULL, cmd2);
  bool ok = (r != NULL);
  free(r);
  return ok ? 0 : 1;
}
