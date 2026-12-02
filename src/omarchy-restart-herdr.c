#include "common.h"
#include "json.h"

int main(void) {
  char *st_av[] = {"herdr", "status", "server", "--json", NULL};
  char *st_out = NULL;
  int rc = run_cmd_alloc(st_av, 3000, false, &st_out);
  bool running = false;
  if (rc == 0 && st_out) {
    JVal *v = jparse(st_out);
    if (v && v->type == J_OBJ) {
      JVal *r = jobj_get(v, "running");
      if (r && r->type == J_BOOL && r->u.b) running = true;
    }
    jval_free(v);
  }
  free(st_out);
  if (!running) return 0;

  char *rel_av[] = {"herdr", "server", "reload-config", NULL};
  char *rel_out = NULL;
  run_cmd_alloc(rel_av, 5000, false, &rel_out);
  if (!rel_out) return 1;

  JVal *rv = jparse(rel_out);
  free(rel_out);
  if (!rv || rv->type != J_OBJ) {
    jval_free(rv);
    return 1;
  }

  JVal *res = jobj_get(rv, "result");
  if (res && res->type == J_OBJ) {
    JVal *diags = jobj_get(res, "diagnostics");
    if (diags && diags->type == J_ARR) {
      for (size_t i = 0; i < diags->u.arr.count; i++) {
        JVal *d = diags->u.arr.items[i];
        if (d && d->type == J_STR) fprintf(stderr, "%s\n", d->u.s);
      }
    }
  }
  JVal *err = jobj_get(rv, "error");
  if (err && err->type == J_OBJ) {
    const char *msg = jobj_get_str(err, "message", NULL);
    if (msg) fprintf(stderr, "%s\n", msg);
  }

  const char *status = "failed";
  if (res && res->type == J_OBJ) status = jobj_get_str(res, "status", "failed");
  int exit_rc = (strcmp(status, "failed") == 0) ? 1 : 0;
  jval_free(rv);
  return exit_rc;
}
