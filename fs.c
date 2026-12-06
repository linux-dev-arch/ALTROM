#include <stdint.h>

/*
 * ALTROM filesystem interface - for use without filemgr.c
 */

#define FS_MAX_PATH 128

#define FS_ATTR_DIRECTORY 0x10
#define FS_ATTR_VOLUME_ID 0x08

static char fs_cwd[FS_MAX_PATH] = "/";

/* -------------------------------------------------- */
/* String helpers                                      */
/* -------------------------------------------------- */

static int fs_strlen(const char *s)
{
    int len = 0;

    while (s[len])
        len++;

    return len;
}

static void fs_strcpy(char *dst, const char *src)
{
    while (*src)
        *dst++ = *src++;

    *dst = '\0';
}

static int fs_str_equal(const char *a, const char *b)
{
    while (*a && *b) {
        if (*a != *b)
            return 0;

        a++;
        b++;
    }

    return *a == *b;
}

/* -------------------------------------------------- */
/* Initialization                                      */
/* -------------------------------------------------- */

/*
 * Returns:
 *   0  success
 *  -1  SD initialization failed
 *  -2  FAT mount failed
 */

int fs_init(void)
{
    if (sd_init() != 0)
        return -1;

    if (fat_mount() != FAT_OK)
        return -2;

    fs_strcpy(fs_cwd, "/");

    return 0;
}

/* -------------------------------------------------- */
/* Current directory                                   */
/* -------------------------------------------------- */

const char *fs_getcwd(void)
{
    return fs_cwd;
}

/* -------------------------------------------------- */
/* Path handling                                       */
/* -------------------------------------------------- */

/*
 * Convert a relative or absolute path into an absolute path.
 *
 * Supports:
 *   /GAMES
 *   GAMES
 *   ../
 *   ./FILE.TXT
 *   GAMES/DOOM
 */

static int fs_resolve_path(char *dst, const char *path)
{
    char temp[FS_MAX_PATH];
    int len = 0;
    int i = 0;

    if (!path || !*path)
        return -1;

    /* Start with root or current directory. */
    if (path[0] == '/') {
        temp[len++] = '/';
    } else {
        while (fs_cwd[i]) {
            if (len >= FS_MAX_PATH - 1)
                return -1;

            temp[len++] = fs_cwd[i++];
        }

        if (len > 1)
            temp[len++] = '/';
    }

    /* Append input path. */
    i = 0;

    while (path[i]) {
        if (len >= FS_MAX_PATH - 1)
            return -1;

        temp[len++] = path[i++];
    }

    temp[len] = '\0';

    /*
     * Normalize path components.
     * Output is constructed directly in dst.
     */

    int out = 1;
    int pos = 1;

    dst[0] = '/';
    dst[1] = '\0';

    while (pos < len) {

        while (temp[pos] == '/')
            pos++;

        if (pos >= len)
            break;

        int start = pos;

        while (temp[pos] && temp[pos] != '/')
            pos++;

        int part_len = pos - start;

        if (part_len == 1 && temp[start] == '.')
            continue;

        if (part_len == 2 &&
            temp[start] == '.' &&
            temp[start + 1] == '.') {

            if (out > 1) {
                out--;

                while (out > 1 && dst[out - 1] != '/')
                    out--;

                if (out > 1)
                    out--;
            }

            dst[out] = '\0';
            continue;
        }

        if (out > 1) {
            if (out >= FS_MAX_PATH - 1)
                return -1;

            dst[out++] = '/';
        }

        if (out + part_len >= FS_MAX_PATH)
            return -1;

        for (int j = 0; j < part_len; j++)
            dst[out++] = temp[start + j];

        dst[out] = '\0';
    }

    return 0;
}

/* -------------------------------------------------- */
/* Directory navigation                                */
/* -------------------------------------------------- */

/*
 * Change current directory.
 *
 * Examples:
 *   fs_chdir("GAMES");
 *   fs_chdir("..");
 *   fs_chdir("/");
 *   fs_chdir("/GAMES/DOOM");
 *
 * Returns 0 on success, -1 on invalid path,
 * -2 if the path is not a directory.
 */

int fs_chdir(const char *path)
{
    char new_path[FS_MAX_PATH];
    fat_dir_t dir;

    if (fs_resolve_path(new_path, path) != 0)
        return -1;

    if (fat_opendir(&dir, new_path) != FAT_OK)
        return -2;

    fs_strcpy(fs_cwd, new_path);

    return 0;
}

/* -------------------------------------------------- */
/* Directory listing                                   */
/* -------------------------------------------------- */

/*
 * Callback receives each directory entry.
 *
 * Return value:
 *   Number of entries listed
 *  -1 if directory could not be opened
 *
 * Volume labels are skipped.
 */

typedef void (*fs_list_callback_t)(const fat_ent_t *entry);

int fs_list(fs_list_callback_t callback)
{
    fat_dir_t dir;
    fat_ent_t entry;
    int count = 0;

    if (fat_opendir(&dir, fs_cwd) != FAT_OK)
        return -1;

    while (fat_dir_next(&dir, &entry) == 0) {

        if (entry.attr & FS_ATTR_VOLUME_ID)
            continue;

        if (callback)
            callback(&entry);

        count++;
    }

    return count;
}

/* -------------------------------------------------- */
/* File operations                                     */
/* -------------------------------------------------- */

/*
 * Load a file into a memory address.
 *
 * Returns:
 *   File size on success
 *  -1 if file cannot be opened
 *  -2 if read failed
 */

int fs_load_file(const char *path, uint32_t address)
{
    fat_file_t file;
    char full_path[FS_MAX_PATH];

    if (fs_resolve_path(full_path, path) != 0)
        return -1;

    if (fat_open(&file, full_path) != FAT_OK)
        return -1;

    uint32_t size = file.size;

    int bytes = fat_read(
        &file,
        (void *)(uintptr_t)address,
        size
    );

    if (bytes != (int)size)
        return -2;

    return (int)size;
}

/* -------------------------------------------------- */
/* Utilities                                           */
/* -------------------------------------------------- */

/*
 * Check whether a filename has a given three-letter
 * extension. Case-sensitive, like the original function.
 */

int fs_has_ext(const char *name, const char *ext)
{
    int len = fs_strlen(name);

    if (len < 4)
        return 0;

    return name[len - 4] == '.' &&
           name[len - 3] == ext[0] &&
           name[len - 2] == ext[1] &&
           name[len - 1] == ext[2];
}

/*
 * Construct a path from directory + filename.
 * Returns 0 on success, -1 if it would overflow.
 */

int fs_make_path(char *dst, const char *dir, const char *name)
{
    int i = 0;
    int j = 0;

    while (dir[i]) {
        if (j >= FS_MAX_PATH - 1)
            return -1;

        dst[j++] = dir[i++];
    }

    if (j > 1 && dst[j - 1] == '/') {
        /* Already has a trailing slash. */
    } else if (j > 1) {
        if (j >= FS_MAX_PATH - 1)
            return -1;

        dst[j++] = '/';
    } else if (j == 0) {
        dst[j++] = '/';
    }

    i = 0;

    while (name[i]) {
        if (j >= FS_MAX_PATH - 1)
            return -1;

        dst[j++] = name[i++];
    }

    dst[j] = '\0';

    return 0;
}
