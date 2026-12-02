#include "common.h"

int main(int argc, char **argv) {
  if (argc != 3) {
    printf("Usage: omarchy-hook-install <type> <file>\n");
    return 1;
  }
  const char *hook_type = argv[1];
  const char *hook_file = argv[2];

  if (!hook_type[0] || strchr(hook_type, '/') != NULL ||
      strcmp(hook_type, ".") == 0 || strcmp(hook_type, "..") == 0) {
    fprintf(stderr, "Invalid hook name: %s\n", hook_type);
    return 2;
  }

  if (!file_exists(hook_file)) {
    printf("Hook file not found: %s\n", hook_file);
    return 1;
  }

  char *fdup = strdup(hook_file);
  if (!fdup) return 1;
  const char *bname = basename(fdup);

  char hook_dir[PATH_MAX], hook_path[PATH_MAX];
  snprintf(hook_dir, sizeof(hook_dir), "%s/.config/omarchy/hooks/%s.d",
           get_home(), hook_type);
  snprintf(hook_path, sizeof(hook_path), "%s/%s", hook_dir, bname);
  free(fdup);

  mkdir_p(hook_dir);
  if (!copy_file(hook_file, hook_path)) return 1;
  if (chmod(hook_path, 0755) != 0) return 1;

  printf("Installed %s hook: %s\n", hook_type, hook_path);
  return 0;
}
