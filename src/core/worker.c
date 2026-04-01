#define _GNU_SOURCE
#include "worker.h"
#include "../utils/common.h"
#include "../utils/fs_utils.h"
#include "backup_manager.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#define MAX_WATCHES 8192
#define EVENT_BUF_LEN (64 * (sizeof(struct inotify_event) + NAME_MAX + 1))

struct Watch {
  int wd;
  char *path;
};

struct WatchMap {
  struct Watch watch_map[MAX_WATCHES];
  int watch_count;
};

int initial_copy(const char *src, const char *dst) {
  struct stat st;
  if (lstat(src, &st) != 0)
    return -1;

  if (S_ISDIR(st.st_mode)) {
    if (mkdir(dst, st.st_mode) != 0 && errno != EEXIST)
      return -1;

    DIR *d = opendir(src);
    if (!d)
      return -1;

    struct dirent *ent;
    while ((ent = readdir(d))) {
      if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
        continue;

      char src_path[PATH_MAX];
      char dst_path[PATH_MAX];
      snprintf(src_path, sizeof(src_path), "%s/%s", src, ent->d_name);
      snprintf(dst_path, sizeof(dst_path), "%s/%s", dst, ent->d_name);

      if (initial_copy(src_path, dst_path) != 0) {
        closedir(d);
        return -1;
      }
    }
    closedir(d);
  } else if (S_ISLNK(st.st_mode)) {
    char link_target[PATH_MAX];
    ssize_t len = readlink(src, link_target, sizeof(link_target) - 1);
    if (len == -1)
      return -1;
    link_target[len] = '\0';
    if (symlink(link_target, dst) != 0 && errno != EEXIST)
      return -1;
  } else if (S_ISREG(st.st_mode)) {
    if (copy_file(src, dst) != 0)
      return -1;
  }

  return 0;
}

void add_watch_to_map(struct WatchMap *map, int wd, const char *path) {
  if (map->watch_count >= MAX_WATCHES)
    return;
  map->watch_map[map->watch_count].wd = wd;
  map->watch_map[map->watch_count].path = strdup(path);
  map->watch_count++;
}

struct Watch *find_watch_by_wd(struct WatchMap *map, int wd) {
  for (int i = 0; i < map->watch_count; i++) {
    if (map->watch_map[i].wd == wd)
      return &map->watch_map[i];
  }
  return NULL;
}

void free_watch_map(struct WatchMap *map) {
  for (int i = 0; i < map->watch_count; i++) {
    free(map->watch_map[i].path);
  }
  map->watch_count = 0;
}

void remove_watch_from_map(struct WatchMap *map, int wd) {
  for (int i = 0; i < map->watch_count; i++) {
    if (map->watch_map[i].wd == wd) {
      free(map->watch_map[i].path);
      map->watch_map[i] = map->watch_map[map->watch_count - 1];
      map->watch_count--;
      return;
    }
  }
}

void add_watch_recursive(int notify_fd, struct WatchMap *map,
                         const char *path) {
  int wd = inotify_add_watch(notify_fd, path,
                             IN_CREATE | IN_DELETE | IN_MODIFY | IN_MOVED_FROM |
                                 IN_MOVED_TO | IN_DELETE_SELF);
  if (wd >= 0) {
    add_watch_to_map(map, wd, path);
  }

  DIR *dir = opendir(path);
  if (!dir)
    return;

  struct dirent *entry;
  while ((entry = readdir(dir)) != NULL) {
    if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
      continue;

    char full_path[PATH_MAX];
    snprintf(full_path, sizeof(full_path), "%s/%s", path, entry->d_name);

    struct stat st;
    if (lstat(full_path, &st) == 0 && S_ISDIR(st.st_mode)) {
      add_watch_recursive(notify_fd, map, full_path);
    }
  }
  closedir(dir);
}

void sync_change(const char *source_root, const char *target_root,
                 const char *event_path, uint32_t mask) {
  const char *rel_path = event_path + strlen(source_root);
  if (*rel_path == '/')
    rel_path++;

  char target_path[PATH_MAX];
  if (*rel_path == '\0') {
    snprintf(target_path, sizeof(target_path), "%s", target_root);
  } else {
    snprintf(target_path, sizeof(target_path), "%s/%s", target_root, rel_path);
  }

  if (mask & IN_CREATE) {
    struct stat st;
    if (lstat(event_path, &st) == 0) {
      if (S_ISDIR(st.st_mode)) {
        mkdir(target_path, st.st_mode);
      } else if (S_ISLNK(st.st_mode)) {
        char link_target[PATH_MAX];
        ssize_t len =
            readlink(event_path, link_target, sizeof(link_target) - 1);
        if (len != -1) {
          link_target[len] = '\0';
          symlink(link_target, target_path);
        }
      } else {
        copy_file(event_path, target_path);
      }
    }
  } else if (mask & IN_DELETE) {
    if (mask & IN_ISDIR) {
      rmdir(target_path);
    } else {
      unlink(target_path);
    }
  } else if (mask & IN_MODIFY) {
    if (!(mask & IN_ISDIR)) {
      copy_file(event_path, target_path);
    }
  }
}

void monitor_loop(const char *source, const char *target) {
  int notify_fd = inotify_init();
  if (notify_fd < 0) {
    ERR("inotify_init");
    return;
  }

  struct WatchMap map = {0};
  add_watch_recursive(notify_fd, &map, source);

  uint32_t pending_cookie = 0;
  char pending_move_source[PATH_MAX] = "";

  while (is_running) {
    char buffer[EVENT_BUF_LEN];
    ssize_t len = read(notify_fd, buffer, EVENT_BUF_LEN);
    if (len < 0) {
      if (errno == EINTR) {
        if (!is_running)
          break;
        continue;
      }
      ERR("read");
      break;
    }

    ssize_t i = 0;
    while (i < len) {
      struct inotify_event *event = (struct inotify_event *)&buffer[i];

      struct Watch *watch = find_watch_by_wd(&map, event->wd);
      if (!watch) {
        i += sizeof(struct inotify_event) + event->len;
        continue;
      }

      char event_path[PATH_MAX];
      if (event->len > 0) {
        snprintf(event_path, sizeof(event_path), "%s/%s", watch->path,
                 event->name);
      } else {
        strncpy(event_path, watch->path, sizeof(event_path));
      }

      if (event->mask & IN_IGNORED) {
        remove_watch_from_map(&map, event->wd);
        i += sizeof(struct inotify_event) + event->len;
        continue;
      }

      if (event->mask & IN_MOVED_FROM) {
        pending_cookie = event->cookie;
        strncpy(pending_move_source, event_path, sizeof(pending_move_source));
      } else if (event->mask & IN_MOVED_TO) {
        if (event->cookie == pending_cookie && pending_cookie != 0) {
          if (strncmp(pending_move_source, source, strlen(source)) == 0 &&
              strncmp(event_path, source, strlen(source)) == 0) {
            const char *rel_src = pending_move_source + strlen(source);
            if (*rel_src == '/')
              rel_src++;

            const char *rel_dst = event_path + strlen(source);
            if (*rel_dst == '/')
              rel_dst++;

            char tgt_src[PATH_MAX], tgt_dst[PATH_MAX];
            if (*rel_src)
              snprintf(tgt_src, sizeof(tgt_src), "%s/%s", target, rel_src);
            else
              snprintf(tgt_src, sizeof(tgt_src), "%s", target);

            if (*rel_dst)
              snprintf(tgt_dst, sizeof(tgt_dst), "%s/%s", target, rel_dst);
            else
              snprintf(tgt_dst, sizeof(tgt_dst), "%s", target);

            rename(tgt_src, tgt_dst);

            size_t old_len = strlen(pending_move_source);
            for (int k = 0; k < map.watch_count; k++) {
              if (strncmp(map.watch_map[k].path, pending_move_source,
                          old_len) == 0) {
                char new_w_path[PATH_MAX];
                snprintf(new_w_path, sizeof(new_w_path), "%s%s", event_path,
                         map.watch_map[k].path + old_len);
                free(map.watch_map[k].path);
                map.watch_map[k].path = strdup(new_w_path);
              }
            }
          }
          pending_cookie = 0;
        } else {
          if (event->mask & IN_ISDIR) {
            mkdir(event_path, 0755);
            add_watch_recursive(notify_fd, &map, event_path);

            // Fix bug: initial_copy(event_path, target) was wrong and redundant
            const char *rel = event_path + strlen(source);
            if (*rel == '/')
              rel++;
            char tgt_path[PATH_MAX];
            snprintf(tgt_path, sizeof(tgt_path), "%s/%s", target, rel);
            initial_copy(event_path, tgt_path);
          } else {
            sync_change(source, target, event_path, IN_CREATE);
          }
        }
      } else if (event->mask & IN_CREATE) {
        if (event->mask & IN_ISDIR) {
          add_watch_recursive(notify_fd, &map, event_path);
        }
        sync_change(source, target, event_path, event->mask);
      } else {
        sync_change(source, target, event_path, event->mask);
      }
      i += sizeof(struct inotify_event) + event->len;
    }
  }
  close(notify_fd);
  free_watch_map(&map);
}

int sync_dir(const char *src, const char *dst) {
  DIR *d_src = opendir(src);
  if (!d_src) {
    ERR("opendir src");
    return -1;
  }

  struct dirent *ent;
  while ((ent = readdir(d_src))) {
    if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
      continue;

    char src_p[PATH_MAX], dst_p[PATH_MAX];
    snprintf(src_p, sizeof(src_p), "%s/%s", src, ent->d_name);
    snprintf(dst_p, sizeof(dst_p), "%s/%s", dst, ent->d_name);

    struct stat st_src;
    if (lstat(src_p, &st_src) != 0)
      continue;

    struct stat st_dst;
    bool exists = (lstat(dst_p, &st_dst) == 0);

    if (S_ISDIR(st_src.st_mode)) {
      if (!exists)
        mkdir(dst_p, st_src.st_mode);
      sync_dir(src_p, dst_p);
    } else if (S_ISLNK(st_src.st_mode)) {
      char link_src[PATH_MAX];
      ssize_t len_s = readlink(src_p, link_src, sizeof(link_src) - 1);
      if (len_s > 0)
        link_src[len_s] = 0;
      else
        link_src[0] = 0;

      bool different = !exists;
      if (exists) {
        if (!S_ISLNK(st_dst.st_mode))
          different = true;
        else {
          char link_dst[PATH_MAX];
          ssize_t len_d = readlink(dst_p, link_dst, sizeof(link_dst) - 1);
          if (len_d > 0)
            link_dst[len_d] = 0;
          else
            link_dst[0] = 0;
          if (strcmp(link_src, link_dst) != 0)
            different = true;
        }
      }

      if (different) {
        // Bug fix: use rm_rf instead of unlink so it cleanly wipes directories
        // as well
        if (exists)
          rm_rf(dst_p);
        symlink(link_src, dst_p);
      }
    } else {
      bool update = !exists;
      if (exists) {
        if (st_src.st_size != st_dst.st_size ||
            st_src.st_mtime != st_dst.st_mtime) {
          update = true;
        }
      }
      if (update) {
        // Similarly safely remove in case dst_p was directory
        if (exists && S_ISDIR(st_dst.st_mode)) {
          rm_rf(dst_p);
        }
        copy_file(src_p, dst_p);
        struct timeval times[2];
        times[0].tv_sec = st_src.st_atime;
        times[0].tv_usec = 0;
        times[1].tv_sec = st_src.st_mtime;
        times[1].tv_usec = 0;
        utimes(dst_p, times);
      }
    }
  }
  closedir(d_src);

  DIR *d_dst = opendir(dst);
  if (!d_dst)
    return 0;

  while ((ent = readdir(d_dst))) {
    if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
      continue;

    char src_p[PATH_MAX], dst_p[PATH_MAX];
    snprintf(src_p, sizeof(src_p), "%s/%s", src, ent->d_name);
    snprintf(dst_p, sizeof(dst_p), "%s/%s", dst, ent->d_name);

    struct stat st;
    if (lstat(src_p, &st) != 0 && errno == ENOENT) {
      if (lstat(dst_p, &st) == 0 && S_ISDIR(st.st_mode)) {
        rm_rf(dst_p);
      } else {
        unlink(dst_p);
      }
    }
  }
  closedir(d_dst);
  return 0;
}
