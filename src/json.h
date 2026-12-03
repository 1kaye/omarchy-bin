#ifndef OMARCHY_BIN_JSON_H
#define OMARCHY_BIN_JSON_H

#include <ctype.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
  J_NULL = 0,
  J_BOOL,
  J_NUM,
  J_STR,
  J_ARR,
  J_OBJ
} JType;

typedef struct JVal JVal;

typedef struct {
  char *key;
  JVal *val;
} JKV;

struct JVal {
  JType type;
  /* [OMARCHY-CUSTOM-KEEP: json-str-len-nul-safe]
   * Exact decoded byte length for J_STR values so embedded NUL (\u0000) bytes
   * survive JSON parsing, cloning, and serialization without strlen truncation. */
  size_t str_len;
  union {
    bool b;
    struct {
      double d;
      char *raw;
    } num;
    char *s;
    struct {
      JVal **items;
      size_t count;
      size_t cap;
    } arr;
    struct {
      JKV *items;
      size_t count;
      size_t cap;
    } obj;
  } u;
};

static inline JVal *jval_new(JType t) {
  JVal *v = calloc(1, sizeof(JVal));
  if (v) v->type = t;
  return v;
}

static inline JVal *j_null(void) { return jval_new(J_NULL); }

static inline JVal *j_bool(bool b) {
  JVal *v = jval_new(J_BOOL);
  if (v) v->u.b = b;
  return v;
}

static inline JVal *j_num_raw(double d, const char *raw) {
  JVal *v = jval_new(J_NUM);
  if (!v) return NULL;
  v->u.num.d = d;
  if (raw) v->u.num.raw = strdup(raw);
  return v;
}

static inline JVal *j_int(long long n) {
  char buf[48];
  snprintf(buf, sizeof(buf), "%lld", n);
  return j_num_raw((double)n, buf);
}

static inline JVal *j_str_n(const char *s, size_t len) {
  JVal *v = jval_new(J_STR);
  if (!v) return NULL;
  v->u.s = malloc(len + 1);
  if (!v->u.s) {
    free(v);
    return NULL;
  }
  if (len > 0 && s) memcpy(v->u.s, s, len);
  v->u.s[len] = '\0';
  v->str_len = len;
  return v;
}

static inline JVal *j_str(const char *s) {
  return j_str_n(s ? s : "", s ? strlen(s) : 0);
}

static inline JVal *j_arr(void) { return jval_new(J_ARR); }
static inline JVal *j_obj(void) { return jval_new(J_OBJ); }

static inline void jval_free(JVal *v) {
  if (!v) return;
  switch (v->type) {
  case J_NUM:
    free(v->u.num.raw);
    break;
  case J_STR:
    free(v->u.s);
    break;
  case J_ARR:
    for (size_t i = 0; i < v->u.arr.count; i++) jval_free(v->u.arr.items[i]);
    free(v->u.arr.items);
    break;
  case J_OBJ:
    for (size_t i = 0; i < v->u.obj.count; i++) {
      free(v->u.obj.items[i].key);
      jval_free(v->u.obj.items[i].val);
    }
    free(v->u.obj.items);
    break;
  default:
    break;
  }
  free(v);
}

static inline JVal *jval_clone(const JVal *v) {
  if (!v) return NULL;
  switch (v->type) {
  case J_NULL:
    return j_null();
  case J_BOOL:
    return j_bool(v->u.b);
  case J_NUM:
    return j_num_raw(v->u.num.d, v->u.num.raw);
  case J_STR:
    return j_str_n(v->u.s, v->str_len);
  case J_ARR: {
    JVal *a = j_arr();
    if (!a) return NULL;
    for (size_t i = 0; i < v->u.arr.count; i++) {
      JVal *c = jval_clone(v->u.arr.items[i]);
      if (!c) {
        jval_free(a);
        return NULL;
      }
      if (a->u.arr.count == a->u.arr.cap) {
        size_t nc = a->u.arr.cap ? a->u.arr.cap * 2 : 8;
        JVal **ni = realloc(a->u.arr.items, nc * sizeof(JVal *));
        if (!ni) {
          jval_free(c);
          jval_free(a);
          return NULL;
        }
        a->u.arr.items = ni;
        a->u.arr.cap = nc;
      }
      a->u.arr.items[a->u.arr.count++] = c;
    }
    return a;
  }
  case J_OBJ: {
    JVal *o = j_obj();
    if (!o) return NULL;
    for (size_t i = 0; i < v->u.obj.count; i++) {
      JVal *c = jval_clone(v->u.obj.items[i].val);
      if (!c) {
        jval_free(o);
        return NULL;
      }
      if (o->u.obj.count == o->u.obj.cap) {
        size_t nc = o->u.obj.cap ? o->u.obj.cap * 2 : 8;
        JKV *ni = realloc(o->u.obj.items, nc * sizeof(JKV));
        if (!ni) {
          jval_free(c);
          jval_free(o);
          return NULL;
        }
        o->u.obj.items = ni;
        o->u.obj.cap = nc;
      }
      o->u.obj.items[o->u.obj.count].key = strdup(v->u.obj.items[i].key);
      o->u.obj.items[o->u.obj.count].val = c;
      o->u.obj.count++;
    }
    return o;
  }
  }
  return NULL;
}

static inline bool jarr_push(JVal *arr, JVal *val) {
  if (!arr || arr->type != J_ARR || !val) return false;
  if (arr->u.arr.count == arr->u.arr.cap) {
    size_t nc = arr->u.arr.cap ? arr->u.arr.cap * 2 : 8;
    JVal **ni = realloc(arr->u.arr.items, nc * sizeof(JVal *));
    if (!ni) return false;
    arr->u.arr.items = ni;
    arr->u.arr.cap = nc;
  }
  arr->u.arr.items[arr->u.arr.count++] = val;
  return true;
}

static inline bool jarr_contains_str(const JVal *arr, const char *s) {
  if (!arr || arr->type != J_ARR || !s) return false;
  for (size_t i = 0; i < arr->u.arr.count; i++) {
    if (arr->u.arr.items[i]->type == J_STR &&
        strcmp(arr->u.arr.items[i]->u.s, s) == 0) {
      return true;
    }
  }
  return false;
}

static inline JVal *jobj_get(const JVal *obj, const char *key) {
  if (!obj || obj->type != J_OBJ || !key) return NULL;
  for (size_t i = 0; i < obj->u.obj.count; i++) {
    if (strcmp(obj->u.obj.items[i].key, key) == 0) return obj->u.obj.items[i].val;
  }
  return NULL;
}

static inline const char *jobj_get_str(const JVal *obj, const char *key,
                                       const char *defval) {
  JVal *v = jobj_get(obj, key);
  return (v && v->type == J_STR) ? v->u.s : defval;
}

static inline bool jobj_set(JVal *obj, const char *key, JVal *val) {
  if (!obj || obj->type != J_OBJ || !key || !val) return false;
  for (size_t i = 0; i < obj->u.obj.count; i++) {
    if (strcmp(obj->u.obj.items[i].key, key) == 0) {
      jval_free(obj->u.obj.items[i].val);
      obj->u.obj.items[i].val = val;
      return true;
    }
  }
  if (obj->u.obj.count == obj->u.obj.cap) {
    size_t nc = obj->u.obj.cap ? obj->u.obj.cap * 2 : 8;
    JKV *ni = realloc(obj->u.obj.items, nc * sizeof(JKV));
    if (!ni) return false;
    obj->u.obj.items = ni;
    obj->u.obj.cap = nc;
  }
  obj->u.obj.items[obj->u.obj.count].key = strdup(key);
  obj->u.obj.items[obj->u.obj.count].val = val;
  obj->u.obj.count++;
  return true;
}

static inline bool jobj_del(JVal *obj, const char *key) {
  if (!obj || obj->type != J_OBJ || !key) return false;
  for (size_t i = 0; i < obj->u.obj.count; i++) {
    if (strcmp(obj->u.obj.items[i].key, key) == 0) {
      free(obj->u.obj.items[i].key);
      jval_free(obj->u.obj.items[i].val);
      for (size_t j = i + 1; j < obj->u.obj.count; j++) {
        obj->u.obj.items[j - 1] = obj->u.obj.items[j];
      }
      obj->u.obj.count--;
      return true;
    }
  }
  return false;
}

static inline const char *jparse_ws(const char *p) {
  while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
  return p;
}

static inline int jhex4(const char *p, uint32_t *out) {
  uint32_t v = 0;
  for (int i = 0; i < 4; i++) {
    unsigned char c = (unsigned char)p[i];
    if (!c) return -1;
    v <<= 4;
    if (c >= '0' && c <= '9') v |= (uint32_t)(c - '0');
    else if (c >= 'a' && c <= 'f') v |= (uint32_t)(c - 'a' + 10);
    else if (c >= 'A' && c <= 'F') v |= (uint32_t)(c - 'A' + 10);
    else return -1;
  }
  *out = v;
  return 0;
}

static inline size_t jutf8_encode(uint32_t cp, char *dst) {
  if (cp < 0x80) {
    dst[0] = (char)cp;
    return 1;
  } else if (cp < 0x800) {
    dst[0] = (char)(0xC0 | (cp >> 6));
    dst[1] = (char)(0x80 | (cp & 0x3F));
    return 2;
  } else if (cp < 0x10000) {
    dst[0] = (char)(0xE0 | (cp >> 12));
    dst[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
    dst[2] = (char)(0x80 | (cp & 0x3F));
    return 3;
  } else {
    dst[0] = (char)(0xF0 | (cp >> 18));
    dst[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    dst[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    dst[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
  }
}

static inline char *jparse_raw_str_len(const char *p, const char **end_out,
                                       size_t *len_out) {
  if (*p != '"') return NULL;
  p++;
  size_t cap = 64, len = 0;
  char *out = malloc(cap);
  if (!out) return NULL;
  while (*p && *p != '"') {
    unsigned char ch = (unsigned char)*p;
    if (ch < 0x20) {
      free(out);
      return NULL;
    }
    if (len + 8 >= cap) {
      cap *= 2;
      char *nb = realloc(out, cap);
      if (!nb) {
        free(out);
        return NULL;
      }
      out = nb;
    }
    if (ch == '\\') {
      p++;
      if (!*p) {
        free(out);
        return NULL;
      }
      switch (*p) {
      case '"': out[len++] = '"'; p++; break;
      case '\\': out[len++] = '\\'; p++; break;
      case '/': out[len++] = '/'; p++; break;
      case 'b': out[len++] = '\b'; p++; break;
      case 'f': out[len++] = '\f'; p++; break;
      case 'n': out[len++] = '\n'; p++; break;
      case 'r': out[len++] = '\r'; p++; break;
      case 't': out[len++] = '\t'; p++; break;
      case 'u': {
        uint32_t cp = 0;
        if (jhex4(p + 1, &cp) < 0) {
          free(out);
          return NULL;
        }
        p += 5;
        if (cp >= 0xD800 && cp <= 0xDBFF && p[0] == '\\' && p[1] == 'u') {
          uint32_t lo = 0;
          if (jhex4(p + 2, &lo) == 0 && lo >= 0xDC00 && lo <= 0xDFFF) {
            cp = 0x10000 + (((cp - 0xD800) << 10) | (lo - 0xDC00));
            p += 6;
          }
        }
        len += jutf8_encode(cp, out + len);
        break;
      }
      default:
        free(out);
        return NULL;
      }
    } else {
      out[len++] = *p++;
    }
  }
  if (*p != '"') {
    free(out);
    return NULL;
  }
  out[len] = '\0';
  if (end_out) *end_out = p + 1;
  if (len_out) *len_out = len;
  return out;
}

static inline char *jparse_raw_str(const char *p, const char **end_out) {
  return jparse_raw_str_len(p, end_out, NULL);
}

static inline JVal *jparse_val(const char *p, const char **end_out, int depth) {
  if (depth > 256) return NULL;
  p = jparse_ws(p);
  if (*p == 'n' && strncmp(p, "null", 4) == 0) {
    if (end_out) *end_out = p + 4;
    return j_null();
  }
  if (*p == 't' && strncmp(p, "true", 4) == 0) {
    if (end_out) *end_out = p + 4;
    return j_bool(true);
  }
  if (*p == 'f' && strncmp(p, "false", 5) == 0) {
    if (end_out) *end_out = p + 5;
    return j_bool(false);
  }
  if (*p == '"') {
    size_t slen = 0;
    char *s = jparse_raw_str_len(p, end_out, &slen);
    if (!s) return NULL;
    JVal *v = jval_new(J_STR);
    if (!v) {
      free(s);
      return NULL;
    }
    v->u.s = s;
    v->str_len = slen;
    return v;
  }
  if (*p == '-' || (*p >= '0' && *p <= '9')) {
    const char *start = p;
    if (*p == '-') p++;
    if (*p == '0') {
      p++;
    } else if (*p >= '1' && *p <= '9') {
      while (*p >= '0' && *p <= '9') p++;
    } else {
      return NULL;
    }
    if (*p == '.') {
      p++;
      if (*p < '0' || *p > '9') return NULL;
      while (*p >= '0' && *p <= '9') p++;
    }
    if (*p == 'e' || *p == 'E') {
      p++;
      if (*p == '+' || *p == '-') p++;
      if (*p < '0' || *p > '9') return NULL;
      while (*p >= '0' && *p <= '9') p++;
    }
    size_t rlen = (size_t)(p - start);
    char *raw = malloc(rlen + 1);
    if (!raw) return NULL;
    memcpy(raw, start, rlen);
    raw[rlen] = '\0';
    double d = strtod(raw, NULL);
    JVal *v = jval_new(J_NUM);
    if (!v) {
      free(raw);
      return NULL;
    }
    v->u.num.d = d;
    v->u.num.raw = raw;
    if (end_out) *end_out = p;
    return v;
  }
  if (*p == '[') {
    p = jparse_ws(p + 1);
    JVal *arr = j_arr();
    if (!arr) return NULL;
    if (*p == ']') {
      if (end_out) *end_out = p + 1;
      return arr;
    }
    while (true) {
      JVal *item = jparse_val(p, &p, depth + 1);
      if (!item || !jarr_push(arr, item)) {
        jval_free(item);
        jval_free(arr);
        return NULL;
      }
      p = jparse_ws(p);
      if (*p == ',') {
        p++;
        continue;
      }
      if (*p == ']') {
        if (end_out) *end_out = p + 1;
        return arr;
      }
      jval_free(arr);
      return NULL;
    }
  }
  if (*p == '{') {
    p = jparse_ws(p + 1);
    JVal *obj = j_obj();
    if (!obj) return NULL;
    if (*p == '}') {
      if (end_out) *end_out = p + 1;
      return obj;
    }
    while (true) {
      p = jparse_ws(p);
      char *key = jparse_raw_str(p, &p);
      if (!key) {
        jval_free(obj);
        return NULL;
      }
      p = jparse_ws(p);
      if (*p != ':') {
        free(key);
        jval_free(obj);
        return NULL;
      }
      JVal *val = jparse_val(p + 1, &p, depth + 1);
      if (!val || !jobj_set(obj, key, val)) {
        free(key);
        jval_free(val);
        jval_free(obj);
        return NULL;
      }
      free(key);
      p = jparse_ws(p);
      if (*p == ',') {
        p++;
        continue;
      }
      if (*p == '}') {
        if (end_out) *end_out = p + 1;
        return obj;
      }
      jval_free(obj);
      return NULL;
    }
  }
  return NULL;
}

static inline JVal *jparse(const char *s) {
  if (!s) return NULL;
  const char *end = NULL;
  JVal *v = jparse_val(s, &end, 0);
  if (!v) return NULL;
  end = jparse_ws(end);
  if (*end != '\0') {
    jval_free(v);
    return NULL;
  }
  return v;
}

typedef struct {
  char *buf;
  size_t len;
  size_t cap;
} JSB;

static inline bool jsb_append_n(JSB *sb, const char *s, size_t n) {
  if (sb->len + n + 1 > sb->cap) {
    size_t nc = sb->cap ? sb->cap * 2 : 256;
    while (nc < sb->len + n + 1) nc *= 2;
    char *nb = realloc(sb->buf, nc);
    if (!nb) return false;
    sb->buf = nb;
    sb->cap = nc;
  }
  memcpy(sb->buf + sb->len, s, n);
  sb->len += n;
  sb->buf[sb->len] = '\0';
  return true;
}

static inline bool jsb_append(JSB *sb, const char *s) {
  return jsb_append_n(sb, s, strlen(s));
}

static inline bool jsb_append_c(JSB *sb, char c) {
  return jsb_append_n(sb, &c, 1);
}

static inline void jsb_write_str_n(JSB *sb, const char *s, size_t len) {
  jsb_append_c(sb, '"');
  const unsigned char *p = (const unsigned char *)(s ? s : "");
  for (size_t i = 0; i < len; i++) {
    unsigned char ch = p[i];
    switch (ch) {
    case '"': jsb_append(sb, "\\\""); break;
    case '\\': jsb_append(sb, "\\\\"); break;
    case '\b': jsb_append(sb, "\\b"); break;
    case '\f': jsb_append(sb, "\\f"); break;
    case '\n': jsb_append(sb, "\\n"); break;
    case '\r': jsb_append(sb, "\\r"); break;
    case '\t': jsb_append(sb, "\\t"); break;
    default:
      if (ch < 0x20) {
        char esc[8];
        snprintf(esc, sizeof(esc), "\\u%04x", ch);
        jsb_append(sb, esc);
      } else {
        jsb_append_c(sb, (char)ch);
      }
      break;
    }
  }
  jsb_append_c(sb, '"');
}

static inline void jsb_write_str(JSB *sb, const char *s) {
  jsb_write_str_n(sb, s ? s : "", s ? strlen(s) : 0);
}

static inline int jkv_cmp(const void *a, const void *b) {
  const JKV *ka = (const JKV *)a;
  const JKV *kb = (const JKV *)b;
  return strcmp(ka->key, kb->key);
}

static inline void jsb_indent(JSB *sb, int indent) {
  for (int i = 0; i < indent * 2; i++) jsb_append_c(sb, ' ');
}

static inline void jsb_dump_val(JSB *sb, const JVal *v, bool pretty,
                                bool sorted, int indent) {
  if (!v) {
    jsb_append(sb, "null");
    return;
  }
  switch (v->type) {
  case J_NULL:
    jsb_append(sb, "null");
    break;
  case J_BOOL:
    jsb_append(sb, v->u.b ? "true" : "false");
    break;
  case J_NUM:
    if (v->u.num.raw) {
      jsb_append(sb, v->u.num.raw);
    } else {
      char nb[64];
      snprintf(nb, sizeof(nb), "%.15g", v->u.num.d);
      jsb_append(sb, nb);
    }
    break;
  case J_STR:
    jsb_write_str_n(sb, v->u.s, v->str_len);
    break;
  case J_ARR:
    if (v->u.arr.count == 0) {
      jsb_append(sb, "[]");
      break;
    }
    jsb_append_c(sb, '[');
    if (pretty) jsb_append_c(sb, '\n');
    for (size_t i = 0; i < v->u.arr.count; i++) {
      if (pretty) jsb_indent(sb, indent + 1);
      jsb_dump_val(sb, v->u.arr.items[i], pretty, sorted, indent + 1);
      if (i + 1 < v->u.arr.count) jsb_append_c(sb, ',');
      if (pretty) jsb_append_c(sb, '\n');
    }
    if (pretty) jsb_indent(sb, indent);
    jsb_append_c(sb, ']');
    break;
  case J_OBJ: {
    if (v->u.obj.count == 0) {
      jsb_append(sb, "{}");
      break;
    }
    JKV *sorted_items = NULL;
    const JKV *items = v->u.obj.items;
    if (sorted && v->u.obj.count > 1) {
      sorted_items = malloc(v->u.obj.count * sizeof(JKV));
      if (sorted_items) {
        memcpy(sorted_items, v->u.obj.items, v->u.obj.count * sizeof(JKV));
        qsort(sorted_items, v->u.obj.count, sizeof(JKV), jkv_cmp);
        items = sorted_items;
      }
    }
    jsb_append_c(sb, '{');
    if (pretty) jsb_append_c(sb, '\n');
    for (size_t i = 0; i < v->u.obj.count; i++) {
      if (pretty) jsb_indent(sb, indent + 1);
      jsb_write_str(sb, items[i].key);
      jsb_append(sb, pretty ? ": " : ":");
      jsb_dump_val(sb, items[i].val, pretty, sorted, indent + 1);
      if (i + 1 < v->u.obj.count) jsb_append_c(sb, ',');
      if (pretty) jsb_append_c(sb, '\n');
    }
    if (pretty) jsb_indent(sb, indent);
    jsb_append_c(sb, '}');
    free(sorted_items);
    break;
  }
  }
}

static inline char *jdump_alloc(const JVal *v, bool pretty, bool sorted,
                                size_t *out_len) {
  JSB sb = {0};
  jsb_dump_val(&sb, v, pretty, sorted, 0);
  if (pretty) jsb_append_c(&sb, '\n');
  if (out_len) *out_len = sb.len;
  return sb.buf;
}

#endif
