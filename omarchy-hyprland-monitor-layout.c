#include "common.h"

typedef struct {
  char name[128];
  int ox, oy;
  int x, y;
  int w, h;
  int sort_group;
  int sort_key;
} Rect;

static void usage(FILE *fp) {
  fprintf(fp,
          "Usage: omarchy-hyprland-monitor-layout NAME=XxY [NAME=XxY...]\n"
          "       omarchy-hyprland-monitor-layout --resized NAME OLD_SIZE OLD_SCALE NEW_SIZE NEW_SCALE [MODE [TRANSFORM]]\n");
}

static void logical_size(int w, int h, double s, int t, int *lw, int *lh) {
  if (s <= 0.0) s = 1.0;
  int rw = (int)llround((double)w / s);
  int rh = (int)llround((double)h / s);
  if ((t % 2) != 0) {
    *lw = rh;
    *lh = rw;
  } else {
    *lw = rw;
    *lh = rh;
  }
}

static bool overlaps(const Rect *a, const Rect *b) {
  return a->x < b->x + b->w && b->x < a->x + a->w &&
         a->y < b->y + b->h && b->y < a->y + a->h;
}

static bool is_piled(const Rect *r, int n) {
  for (int i = 0; i < n; i++) {
    for (int j = i + 1; j < n; j++) {
      if (overlaps(&r[i], &r[j])) return true;
    }
  }
  return false;
}

static void unpile(Rect *r, int n) {
  while (is_piled(r, n)) {
    int chosen = -1;
    bool chosen_ov = false;
    for (int i = 0; i < n; i++) {
      if (r[i].x == r[i].ox && r[i].y == r[i].oy) continue;
      Rect back = r[i];
      back.x = back.ox;
      back.y = back.oy;
      bool back_clear = true;
      for (int j = 0; j < n; j++) {
        if (j != i && overlaps(&back, &r[j])) {
          back_clear = false;
          break;
        }
      }
      if (!back_clear) continue;

      bool cur_ov = false;
      for (int j = 0; j < n; j++) {
        if (j != i && overlaps(&r[i], &r[j])) {
          cur_ov = true;
          break;
        }
      }
      if (chosen < 0 || (cur_ov && !chosen_ov)) {
        chosen = i;
        chosen_ov = cur_ov;
        if (chosen_ov) break;
      }
    }
    if (chosen < 0) break;
    r[chosen].x = r[chosen].ox;
    r[chosen].y = r[chosen].oy;
  }
}

static int cmp_rect(const void *pa, const void *pb) {
  const Rect *a = pa, *b = pb;
  if (a->sort_group != b->sort_group) return a->sort_group - b->sort_group;
  return a->sort_key - b->sort_key;
}

static bool parse_wxh(const char *s, int *w, int *h) {
  if (!s || !isdigit((unsigned char)*s)) return false;
  char *e1 = NULL, *e2 = NULL;
  long vw = strtol(s, &e1, 10);
  if (!e1 || *e1 != 'x' || !isdigit((unsigned char)e1[1])) return false;
  long vh = strtol(e1 + 1, &e2, 10);
  if (!e2 || *e2 != '\0') return false;
  *w = (int)vw;
  *h = (int)vh;
  return true;
}

int main(int argc, char **argv) {
  HyprMonitor mons[MAX_MONITORS];
  int nm = hypr_get_monitors(false, mons, MAX_MONITORS);
  if (nm < 0) nm = 0;

  char names[MAX_MONITORS][128];
  char positions[MAX_MONITORS][64];
  int count = 0;

  const char *resized_name = "";
  const char *resized_scale = "";
  const char *resized_mode = "";
  const char *resized_transform = "";

  if (argc >= 2 && strcmp(argv[1], "--resized") == 0) {
    int ow = 0, oh = 0, nw = 0, nh = 0;
    if (argc < 7 || argc > 9 ||
        !parse_wxh(argv[3], &ow, &oh) || !valid_float_str(argv[4]) ||
        !parse_wxh(argv[5], &nw, &nh) || !valid_float_str(argv[6]) ||
        (argc >= 8 && argv[7][0] && !valid_mode_str(argv[7])) ||
        (argc >= 9 && argv[8][0] && (strlen(argv[8]) != 1 || argv[8][0] < '0' || argv[8][0] > '7'))) {
      usage(stderr);
      return 1;
    }
    resized_name = argv[2];
    double os = strtod(argv[4], NULL);
    double ns = strtod(argv[6], NULL);
    resized_scale = argv[6];
    resized_mode = (argc >= 8) ? argv[7] : "";
    resized_transform = (argc >= 9) ? argv[8] : "";

    int target_idx = -1;
    for (int i = 0; i < nm; i++) {
      if (strcmp(mons[i].name, resized_name) == 0) {
        target_idx = i;
        break;
      }
    }
    if (target_idx >= 0) {
      int old_w, old_h, new_w, new_h;
      logical_size(ow, oh, os, mons[target_idx].transform, &old_w, &old_h);
      logical_size(nw, nh, ns, mons[target_idx].transform, &new_w, &new_h);

      Rect rects[MAX_MONITORS];
      int nr = 0;
      for (int i = 0; i < nm; i++) {
        if (mons[i].mirrorOf[0] && strcmp(mons[i].mirrorOf, "none") != 0) continue;
        Rect *rc = &rects[nr++];
        snprintf(rc->name, sizeof(rc->name), "%s", mons[i].name);
        rc->ox = mons[i].x;
        rc->oy = mons[i].y;
        if (strcmp(mons[i].name, resized_name) == 0) {
          rc->w = new_w;
          rc->h = new_h;
          rc->x = mons[i].x;
          rc->y = mons[i].y;
        } else {
          logical_size(mons[i].width, mons[i].height, mons[i].scaleVal, mons[i].transform,
                       &rc->w, &rc->h);
          rc->x = (mons[i].x >= mons[target_idx].x + old_w) ? (mons[i].x + new_w - old_w) : mons[i].x;
          rc->y = (mons[i].y >= mons[target_idx].y + old_h) ? (mons[i].y + new_h - old_h) : mons[i].y;
        }
      }

      unpile(rects, nr);

      if (is_piled(rects, nr)) {
        Rect old_rects[MAX_MONITORS];
        for (int i = 0; i < nr; i++) {
          old_rects[i] = rects[i];
          old_rects[i].x = old_rects[i].ox;
          old_rects[i].y = old_rects[i].oy;
        }
        if (!is_piled(old_rects, nr)) {
          memcpy(rects, old_rects, sizeof(Rect) * (size_t)nr);
        }
      }

      for (int i = 0; i < nr; i++) {
        if (strcmp(rects[i].name, resized_name) == 0) {
          rects[i].sort_group = 1;
          rects[i].sort_key = 0;
        } else if (rects[i].x > rects[i].ox || rects[i].y > rects[i].oy) {
          rects[i].sort_group = 0;
          rects[i].sort_key = -(rects[i].ox + rects[i].oy);
        } else {
          rects[i].sort_group = 2;
          rects[i].sort_key = rects[i].ox + rects[i].oy;
        }
      }
      qsort(rects, (size_t)nr, sizeof(Rect), cmp_rect);

      for (int i = 0; i < nr; i++) {
        snprintf(names[count], sizeof(names[0]), "%s", rects[i].name);
        snprintf(positions[count], sizeof(positions[0]), "%dx%d", rects[i].x, rects[i].y);
        count++;
      }
    }
  } else {
    for (int i = 1; i < argc && count < MAX_MONITORS; i++) {
      const char *eq = strchr(argv[i], '=');
      if (!eq) {
        usage(stderr);
        return 1;
      }
      size_t nlen = (size_t)(eq - argv[i]);
      if (nlen == 0 || nlen >= sizeof(names[0])) {
        usage(stderr);
        return 1;
      }
      memcpy(names[count], argv[i], nlen);
      names[count][nlen] = '\0';
      snprintf(positions[count], sizeof(positions[0]), "%s", eq + 1);
      if (!valid_connector(names[count]) || !valid_xy_str(positions[count])) {
        usage(stderr);
        return 1;
      }
      count++;
    }
  }

  if (count == 0) {
    usage(stderr);
    return 1;
  }

  char expr[8192];
  size_t epos = 0;
  expr[0] = '\0';

  for (int i = 0; i < count; i++) {
    bool found = false;
    for (int j = 0; j < nm; j++) {
      if (strcmp(mons[j].name, names[i]) == 0) {
        found = true;
        break;
      }
    }
    if (!found) {
      fprintf(stderr, "No such monitor: %s\n", names[i]);
      return 1;
    }

    if (strcmp(names[i], resized_name) == 0 && resized_mode[0]) {
      if (resized_transform[0]) {
        epos += (size_t)snprintf(
            expr + epos, sizeof(expr) - epos,
            "hl.monitor({ output = \"%s\", mode = \"%s\", position = \"%s\", scale = %s, transform = %s }) ",
            names[i], resized_mode, positions[i], resized_scale, resized_transform);
      } else {
        epos += (size_t)snprintf(
            expr + epos, sizeof(expr) - epos,
            "hl.monitor({ output = \"%s\", mode = \"%s\", position = \"%s\", scale = %s }) ",
            names[i], resized_mode, positions[i], resized_scale);
      }
    } else {
      epos += (size_t)snprintf(
          expr + epos, sizeof(expr) - epos,
          "hl.monitor({ output = \"%s\", position = \"%s\" }) ",
          names[i], positions[i]);
    }
  }

  char *ev[] = {"hyprctl", "eval", expr, NULL};
  run_cmd_capture(ev, NULL, 0);

  for (int i = 0; i < count; i++) {
    const char *sc = "";
    if (strcmp(names[i], resized_name) == 0) {
      sc = resized_scale;
    } else {
      for (int j = 0; j < nm; j++) {
        if (strcmp(mons[j].name, names[i]) == 0) {
          sc = mons[j].scale;
          break;
        }
      }
    }
    char *p_argv[] = {"omarchy-hyprland-monitor-persist", names[i], (char *)sc, "",
                      positions[i], NULL};
    run_cmd_capture(p_argv, NULL, 0);
  }

  return 0;
}
