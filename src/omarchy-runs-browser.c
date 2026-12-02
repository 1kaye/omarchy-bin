#include "common.h"
#include "json.h"

int main(void) {
  static const char *const browsers[] = {"chrome", "chromium", "brave",
                                         "msedge", "firefox"};
  pid_t pids[256];
  int np = find_pids_by_comm(browsers, 5, true, getuid(), pids, 256);
  if (np <= 0) return 1;

  char *clients = hypr_ipc_query(NULL, NULL, "j/clients");
  if (!clients) return 0; /* Preserve != "false" behavior when unreachable. */

  JVal *arr = jparse(clients);
  free(clients);
  if (!arr || arr->type != J_ARR) {
    jval_free(arr);
    return 0;
  }

  bool any = false;
  for (size_t i = 0; i < arr->u.arr.count && !any; i++) {
    JVal *c = arr->u.arr.items[i];
    if (!c || c->type != J_OBJ) continue;
    JVal *jpid = jobj_get(c, "pid");
    if (!jpid || jpid->type != J_NUM) continue;
    pid_t cp = (pid_t)jpid->u.num.d;
    for (int k = 0; k < np; k++) {
      if (pids[k] == cp) {
        any = true;
        break;
      }
    }
  }
  jval_free(arr);
  return any ? 0 : 1;
}
