#include "common.h"
#include "json.h"

int main(void) {
  char *monitors = hypr_ipc_query(NULL, NULL, "j/monitors");
  if (!monitors) return 2;

  JVal *arr = jparse(monitors);
  free(monitors);
  if (!arr || arr->type != J_ARR) {
    jval_free(arr);
    return 2;
  }

  bool any_lock = false;
  bool any_readable = false;
  for (size_t i = 0; i < arr->u.arr.count; i++) {
    JVal *m = arr->u.arr.items[i];
    if (!m || m->type != J_OBJ) continue;
    JVal *blockers = jobj_get(m, "solitaryBlockedBy");
    if (blockers && blockers->type == J_ARR) {
      if (jarr_contains_str(blockers, "LOCK")) {
        any_lock = true;
        break;
      }
      if (!jarr_contains_str(blockers, "WORKSPACE")) any_readable = true;
    } else {
      any_readable = true;
    }
  }
  jval_free(arr);

  if (any_lock) return 0;
  if (any_readable) return 1;
  return 2;
}
