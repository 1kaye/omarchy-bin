#include "common.h"
#include "json.h"

int main(void) {
  char *dev_json = hypr_ipc_query(NULL, NULL, "j/devices");
  if (!dev_json) return 0;

  JVal *root = jparse(dev_json);
  free(dev_json);
  if (!root || root->type != J_OBJ) {
    jval_free(root);
    return 0;
  }

  const char *picked = NULL;
  JVal *touch = jobj_get(root, "touch");
  if (touch && touch->type == J_ARR) {
    for (size_t i = 0; i < touch->u.arr.count; i++) {
      JVal *t = touch->u.arr.items[i];
      const char *name = (t && t->type == J_OBJ) ? jobj_get_str(t, "name", NULL) : NULL;
      if (name && strncmp(name, "iptsd-virtual-touchscreen", 25) == 0) {
        picked = name;
        break;
      }
    }
    if (!picked) {
      for (size_t i = 0; i < touch->u.arr.count; i++) {
        JVal *t = touch->u.arr.items[i];
        const char *name = (t && t->type == J_OBJ) ? jobj_get_str(t, "name", NULL) : NULL;
        if (name && name[0]) {
          picked = name;
          break;
        }
      }
    }
  }

  if (!picked) {
    JVal *tablets = jobj_get(root, "tablets");
    if (tablets && tablets->type == J_ARR) {
      for (size_t i = 0; i < tablets->u.arr.count; i++) {
        JVal *tb = tablets->u.arr.items[i];
        const char *name = (tb && tb->type == J_OBJ) ? jobj_get_str(tb, "name", NULL) : NULL;
        if (name && name[0]) {
          picked = name;
          break;
        }
      }
    }
  }

  if (picked) printf("%s\n", picked);
  bool found = picked != NULL;
  jval_free(root);
  return found ? 0 : 1;
}
