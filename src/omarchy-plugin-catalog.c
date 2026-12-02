#include "common.h"
#include "json.h"

typedef struct {
  char **items;
  size_t count;
  size_t cap;
} StrVec;

static void svec_push(StrVec *v, const char *s) {
  if (v->count == v->cap) {
    size_t nc = v->cap ? v->cap * 2 : 16;
    char **ni = realloc(v->items, nc * sizeof(char *));
    if (!ni) return;
    v->items = ni;
    v->cap = nc;
  }
  v->items[v->count++] = strdup(s);
}

static int cmp_strp(const void *a, const void *b) {
  return strcmp(*(const char *const *)a, *(const char *const *)b);
}

static void walk_first_party(const char *dir, int depth, StrVec *out) {
  if (depth > 4) return;
  DIR *d = opendir(dir);
  if (!d) return;
  struct dirent *ent;
  while ((ent = readdir(d)) != NULL) {
    if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
      continue;
    char full[PATH_MAX];
    snprintf(full, sizeof(full), "%s/%s", dir, ent->d_name);
    struct stat lst;
    if (lstat(full, &lst) != 0) continue;
    if (S_ISDIR(lst.st_mode)) {
      walk_first_party(full, depth + 1, out);
    } else if (S_ISREG(lst.st_mode) && depth >= 2) {
      if (strcmp(ent->d_name, "manifest.json") == 0 ||
          ends_with(ent->d_name, ".manifest.json")) {
        svec_push(out, full);
      }
    }
  }
  closedir(d);
}

static void walk_user_plugins(const char *user_dir, StrVec *out) {
  DIR *d = opendir(user_dir);
  if (!d) return;
  struct dirent *ent;
  while ((ent = readdir(d)) != NULL) {
    if (ent->d_name[0] == '.') continue;
    char pdir[PATH_MAX];
    snprintf(pdir, sizeof(pdir), "%s/%s", user_dir, ent->d_name);
    if (!dir_exists(pdir)) continue;
    char mpath[PATH_MAX];
    snprintf(mpath, sizeof(mpath), "%s/manifest.json", pdir);
    if (file_exists(mpath)) svec_push(out, mpath);
  }
  closedir(d);
}

static int cmp_entry_by_id(const void *a, const void *b) {
  const JVal *ja = *(const JVal *const *)a;
  const JVal *jb = *(const JVal *const *)b;
  return strcmp(jobj_get_str(ja, "id", ""), jobj_get_str(jb, "id", ""));
}

int main(void) {
  char om_path[PATH_MAX], fp_dir[PATH_MAX], usr_dir[PATH_MAX];
  omarchy_dir(om_path, sizeof(om_path));
  snprintf(fp_dir, sizeof(fp_dir), "%s/shell/plugins", om_path);
  snprintf(usr_dir, sizeof(usr_dir), "%s/.config/omarchy/plugins", get_home());

  StrVec fp_files = {0}, usr_files = {0};
  walk_first_party(fp_dir, 1, &fp_files);
  walk_user_plugins(usr_dir, &usr_files);

  if (fp_files.count > 1) qsort(fp_files.items, fp_files.count, sizeof(char *), cmp_strp);
  if (usr_files.count > 1) qsort(usr_files.items, usr_files.count, sizeof(char *), cmp_strp);

  if (fp_files.count == 0 && usr_files.count == 0) {
    printf("[]\n");
    return 0;
  }

  StrVec all = {0};
  for (size_t i = 0; i < fp_files.count; i++) {
    svec_push(&all, fp_files.items[i]);
    free(fp_files.items[i]);
  }
  free(fp_files.items);
  for (size_t i = 0; i < usr_files.count; i++) {
    svec_push(&all, usr_files.items[i]);
    free(usr_files.items[i]);
  }
  free(usr_files.items);

  JVal **entries = calloc(all.count, sizeof(JVal *));
  size_t ecnt = 0;

  for (size_t i = 0; i < all.count; i++) {
    const char *mpath = all.items[i];
    char *txt = read_file_alloc(mpath, NULL);
    if (!txt) continue;
    JVal *m = jparse(txt);
    free(txt);
    if (!m || m->type != J_OBJ) {
      jval_free(m);
      continue;
    }

    const char *id = jobj_get_str(m, "id", "");
    if (!id[0]) {
      jval_free(m);
      continue;
    }

    char src_dir[PATH_MAX];
    snprintf(src_dir, sizeof(src_dir), "%s", mpath);
    char *sl = strrchr(src_dir, '/');
    if (sl) *sl = '\0';

    JVal *obj = j_obj();
    jobj_set(obj, "id", j_str(id));
    jobj_set(obj, "name", j_str(jobj_get_str(m, "name", id)));
    jobj_set(obj, "description", j_str(jobj_get_str(m, "description", "")));

    JVal *kinds = jobj_get(m, "kinds");
    jobj_set(obj, "kinds",
             (kinds && kinds->type == J_ARR) ? jval_clone(kinds) : j_arr());
    jobj_set(obj, "firstParty", j_bool(strncmp(id, "omarchy.", 8) == 0));
    jobj_set(obj, "manifestPath", j_str(mpath));
    jobj_set(obj, "sourceDir", j_str(src_dir));

    JVal *ep = jobj_get(m, "entryPoints");
    JVal *ep_clone = (ep && ep->type == J_OBJ) ? jval_clone(ep) : j_obj();
    jobj_set(obj, "entryPoints", ep_clone);

    JVal *bw = jobj_get(m, "barWidget");
    jobj_set(obj, "barWidget", bw ? jval_clone(bw) : j_null());

    JVal *bar = jobj_get(m, "bar");
    jobj_set(obj, "bar", bar ? jval_clone(bar) : j_null());

    const char *bwp =
        (ep && ep->type == J_OBJ) ? jobj_get_str(ep, "barWidget", NULL) : NULL;
    if (bwp) {
      char full[PATH_MAX];
      snprintf(full, sizeof(full), "%s/%s", src_dir, bwp);
      jobj_set(obj, "barWidgetPath", j_str(full));
    } else {
      jobj_set(obj, "barWidgetPath", j_null());
    }

    const char *bp =
        (ep && ep->type == J_OBJ) ? jobj_get_str(ep, "bar", NULL) : NULL;
    if (bp) {
      char full[PATH_MAX];
      snprintf(full, sizeof(full), "%s/%s", src_dir, bp);
      jobj_set(obj, "barPath", j_str(full));
    } else {
      jobj_set(obj, "barPath", j_null());
    }

    jval_free(m);
    entries[ecnt++] = obj;
  }

  for (size_t i = 0; i < all.count; i++) free(all.items[i]);
  free(all.items);

  if (ecnt > 1) qsort(entries, ecnt, sizeof(JVal *), cmp_entry_by_id);

  JVal *res = j_arr();
  const char *prev_id = NULL;
  for (size_t i = 0; i < ecnt; i++) {
    const char *id = jobj_get_str(entries[i], "id", "");
    if (prev_id && strcmp(prev_id, id) == 0) {
      jval_free(entries[i]);
      continue;
    }
    prev_id = id;
    jarr_push(res, entries[i]);
  }
  free(entries);

  char *out = jdump_alloc(res, true, false, NULL);
  jval_free(res);
  if (out) {
    fputs(out, stdout);
    free(out);
  }
  return 0;
}
