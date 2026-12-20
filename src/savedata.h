/* The save data as one file (GAMEPLAY > SAVE DATA): exported to save_dir/exports, imported from there.
 *
 * An export holds every file of the save folder (the garages, the records, the ghosts and cards, the online keys, the options and bindings) but the
 * logs, this machine's graphics state and the exports themselves. An import is checked whole first, the current save exported beside it, then
 * applied at the next start (savedata_apply_pending, before anything is read), so a running game never writes over it. */
#ifndef SAVEDATA_H
#define SAVEDATA_H

#include <stddef.h>

#define SAVEDATA_EXT ".s3dxsave"
#define SAVEDATA_LIST 12

/* the current save to save_dir/exports/<prefix>-YYYYMMDD-HHMMSS.s3dxsave: 0 and its file name (no folder), or -1 and why */
int savedata_export(const char *save_dir, const char *prefix, char *name, size_t name_n, char *why, size_t why_n);

/* the exports there, newest first: their file names, and each one's files and size; the count */
typedef struct {
  char name[96];
  int files;
  long bytes;
  long long when;
} savedata_file;
int savedata_list(const char *save_dir, savedata_file out[SAVEDATA_LIST]);

/* an export checked whole (every file's checksum, every name inside the save folder): its file count, or -1 and why */
int savedata_check(const char *path, char *why, size_t why_n);

/* an import asked for: the export checked, the current save exported first ("before-import"), then save_dir/import-pending names it: 0, or -1
 * and why */
int savedata_stage(const char *save_dir, const char *name, char *why, size_t why_n);

/* at the start, before the save is read: an import asked for put in place (the save's files replaced by the export's). 1 done, 0 none, -1 failed
 * (the save left as it was, the reason in the log) */
int savedata_apply_pending(const char *save_dir);

#endif
