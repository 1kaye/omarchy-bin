/* [OMARCHY-CUSTOM-KEEP: custom-tool]
 * Non-upstream static C replacement for shell clipboard plugin's image sweep
 * helper (used by cloned ~/.config/omarchy/plugins/ikaye.clipboard/). */
#include "common.h"
#include "json.h"
#include <sys/file.h>

int main(int argc, char **argv) {
  umask(077);
  if (argc < 3) return 0;
  const char *history_path = argv[1];
  const char *image_dir = argv[2];

  struct stat hst;
  if (lstat(history_path, &hst) != 0 || !S_ISREG(hst.st_mode) ||
      !dir_exists(image_dir)) {
    return 0;
  }

  /* [OMARCHY-CUSTOM-KEEP: clipboard-sweep-hardening]
   * Skip dotfiles (.lock/.gen) in the fast-path scan so startup avoids locking
   * and parsing clipboard-history.json when no images exist, fail safe on OOM
   * building `keep`, and reap orphaned clipboard.* temp files older than 60s. */
  DIR *d = opendir(image_dir);
  if (!d) return 0;
  bool any_file = false;
  struct dirent *ent;
  while ((ent = readdir(d)) != NULL) {
    if (ent->d_name[0] != '.') {
      any_file = true;
      break;
    }
  }
  closedir(d);
  if (!any_file) return 0;

  char lock_path[PATH_MAX];
  snprintf(lock_path, sizeof(lock_path), "%s/.lock", image_dir);
  int lfd = open(lock_path, O_CREAT | O_RDWR | O_NOFOLLOW | O_CLOEXEC, 0600);
  if (lfd < 0) return 0;
  if (flock(lfd, LOCK_EX) < 0) {
    close(lfd);
    return 0;
  }

  int hfd = open(history_path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
  if (hfd < 0) {
    close(lfd);
    return 0;
  }
  size_t hcap = 4096, hlen = 0;
  char *hbuf = malloc(hcap);
  while (hbuf) {
    if (hlen + 2048 >= hcap) {
      if (hcap >= 32 * 1024 * 1024) break;
      size_t nc = hcap * 2;
      char *nb = realloc(hbuf, nc);
      if (!nb) break;
      hbuf = nb;
      hcap = nc;
    }
    ssize_t n = read(hfd, hbuf + hlen, hcap - 1 - hlen);
    if (n > 0) hlen += (size_t)n;
    else if (n == 0) break;
    else if (errno != EINTR) break;
  }
  close(hfd);
  if (!hbuf) {
    close(lfd);
    return 0;
  }
  hbuf[hlen] = '\0';

  JVal *arr = jparse(hbuf);
  free(hbuf);
  if (!arr || arr->type != J_ARR) {
    jval_free(arr);
    close(lfd);
    return 0;
  }

  JVal *keep = j_arr();
  if (!keep) {
    jval_free(arr);
    close(lfd);
    return 0;
  }
  bool oom = false;
  for (size_t i = 0; i < arr->u.arr.count; i++) {
    JVal *it = arr->u.arr.items[i];
    if (!it || it->type != J_OBJ) continue;
    const char *tp = jobj_get_str(it, "type", NULL);
    if (!tp) tp = jobj_get_str(it, "kind", "");
    if (strcmp(tp, "image") != 0) continue;
    const char *p = jobj_get_str(it, "path", "");
    if (!p[0]) continue;
    if (!jarr_contains_str(keep, p)) {
      JVal *sv = j_str(p);
      if (!sv || !jarr_push(keep, sv)) {
        jval_free(sv);
        oom = true;
        break;
      }
    }
    char *rp = realpath(p, NULL);
    if (rp) {
      if (!jarr_contains_str(keep, rp)) {
        JVal *sv = j_str(rp);
        if (!sv || !jarr_push(keep, sv)) {
          jval_free(sv);
          free(rp);
          oom = true;
          break;
        }
      }
      free(rp);
    }
  }
  jval_free(arr);
  if (oom) {
    jval_free(keep);
    close(lfd);
    return 0;
  }

  time_t cutoff = time(NULL) - 60;
  d = opendir(image_dir);
  if (d) {
    while ((ent = readdir(d)) != NULL) {
      if (strncmp(ent->d_name, ".gen.tmp.", 9) == 0) {
        /* Held under .lock: any leftover .gen.tmp.* is orphaned. */
        char gtmp[PATH_MAX];
        snprintf(gtmp, sizeof(gtmp), "%s/%s", image_dir, ent->d_name);
        unlink(gtmp);
        continue;
      }
      if (ent->d_name[0] == '.') continue;
      char full[PATH_MAX];
      snprintf(full, sizeof(full), "%s/%s", image_dir, ent->d_name);
      struct stat lst;
      if (lstat(full, &lst) != 0 || !S_ISREG(lst.st_mode)) continue;
      if (jarr_contains_str(keep, full)) continue;
      char *rp = realpath(full, NULL);
      bool kept = (rp && jarr_contains_str(keep, rp));
      free(rp);
      if (kept) continue;
      if (lst.st_mtime < cutoff) unlink(full);
    }
    closedir(d);
  }

  jval_free(keep);
  close(lfd);
  return 0;
}
