#include "common.h"

static int run_hook_file(const char *path, int argc, char **argv) {
  char **av = calloc((size_t)argc + 3, sizeof(char *));
  if (!av) return 1;
  av[0] = "bash";
  av[1] = (char *)path;
  for (int i = 0; i < argc; i++) av[2 + i] = argv[i];
  av[2 + argc] = NULL;
  int rc = run_cmd_status(av);
  free(av);
  if (rc != 0) printf("Hook failed: %s\n", path);
  return rc;
}

static int cmp_strp(const void *a, const void *b) {
  const char *const *sa = (const char *const *)a;
  const char *const *sb = (const char *const *)b;
  return strcmp(*sa, *sb);
}

int main(int argc, char **argv) {
  if (argc < 2) {
    printf("Usage: omarchy-hook [name] [args...]\n");
    return 1;
  }
  const char *hook = argv[1];
  if (!hook[0] || strchr(hook, '/') != NULL || strcmp(hook, ".") == 0 ||
      strcmp(hook, "..") == 0) {
    fprintf(stderr, "Invalid hook name: %s\n", hook);
    return 2;
  }

  char hook_path[PATH_MAX], hook_dir[PATH_MAX];
  snprintf(hook_path, sizeof(hook_path), "%s/.config/omarchy/hooks/%s",
           get_home(), hook);
  snprintf(hook_dir, sizeof(hook_dir), "%s.d", hook_path);

  if (file_exists(hook_path)) {
    run_hook_file(hook_path, argc - 2, argv + 2);
  }

  DIR *d = opendir(hook_dir);
  if (d) {
    char **files = NULL;
    size_t count = 0, cap = 0;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
      if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
        continue;
      if (ends_with(ent->d_name, ".sample")) continue;
      char full[PATH_MAX];
      snprintf(full, sizeof(full), "%s/%s", hook_dir, ent->d_name);
      if (!file_exists(full)) continue;
      if (count == cap) {
        size_t nc = cap ? cap * 2 : 8;
        char **nf = realloc(files, nc * sizeof(char *));
        if (!nf) break;
        files = nf;
        cap = nc;
      }
      files[count++] = strdup(full);
    }
    closedir(d);
    if (count > 1) qsort(files, count, sizeof(char *), cmp_strp);
    for (size_t i = 0; i < count; i++) {
      run_hook_file(files[i], argc - 2, argv + 2);
      free(files[i]);
    }
    free(files);
  }
  return 0;
}
