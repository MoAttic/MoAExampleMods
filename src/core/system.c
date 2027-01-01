#include "core/system.h"

#include <errno.h>
#include <stdlib.h>

#ifdef _WIN32
#include <windows.h>

static const wchar_t *wide(const char *path)
{
    int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, nullptr, 0);
    NEED(count > 0, "a path is no UTF-8 text");
    wchar_t *out = mem((size_t)count, sizeof *out);
    (void)MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, out, count);
    return out;
}

static const char *narrow(const wchar_t *name)
{
    int count = WideCharToMultiByte(CP_UTF8, 0, name, -1, nullptr, 0, nullptr, nullptr);
    NEED(count > 0, "a file name is no text");
    char *out = mem((size_t)count, 1);
    (void)WideCharToMultiByte(CP_UTF8, 0, name, -1, out, count, nullptr, nullptr);
    return out;
}
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

FILE *file_open(const char *path, FileUse use)
{
    FileFacts facts;
    NEED(!file_facts(path, &facts) || !facts.folder, "%s is a folder and no file", path);
#ifdef _WIN32
    FILE *out = _wfopen(wide(path), use == FILE_TO_READ ? L"rb" : L"wb");
#else
    FILE *out = fopen(path, use == FILE_TO_READ ? "rb" : "wb");
#endif
    NEED(out, "%s cannot be %s: %s", path, use == FILE_TO_READ ? "opened" : "written", strerror(errno));
    return out;
}

void file_seek(FILE *file, uint64_t at)
{
#ifdef _WIN32
    int moved = _fseeki64(file, (int64_t)at, SEEK_SET);
#else
    int moved = fseeko(file, (off_t)at, SEEK_SET);
#endif
    NEED(!moved, "the file cannot be read at %llu", (unsigned long long)at);
}

bool file_facts(const char *path, FileFacts *out)
{
#ifdef _WIN32
    WIN32_FILE_ATTRIBUTE_DATA found;
    if (!GetFileAttributesExW(wide(path), GetFileExInfoStandard, &found)) {
        return false;
    }
    out->folder = (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    out->size = (uint64_t)found.nFileSizeHigh << 32 | found.nFileSizeLow;
    out->changed = (int64_t)((uint64_t)found.ftLastWriteTime.dwHighDateTime << 32 | found.ftLastWriteTime.dwLowDateTime);
    return true;
#else
    struct stat found;
    if (stat(path, &found)) {
        return false;
    }
#ifdef __APPLE__
    const struct timespec changed = found.st_mtimespec;
#else
    const struct timespec changed = found.st_mtim;
#endif
    out->folder = S_ISDIR(found.st_mode);
    out->size = (uint64_t)found.st_size;
    out->changed = (int64_t)changed.tv_sec * 1000000000 + changed.tv_nsec;
    return out->folder || S_ISREG(found.st_mode);
#endif
}

void file_delete(const char *path)
{
#ifdef _WIN32
    (void)DeleteFileW(wide(path));
#else
    (void)remove(path);
#endif
}

void file_put_over(const char *fresh, const char *target)
{
#ifdef _WIN32
    bool good = MoveFileExW(wide(fresh), wide(target), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
#else
    bool good = !rename(fresh, target);
#endif
    if (!good) {
        file_delete(fresh);
        fail("%s cannot be written", target);
    }
}

void folder_make(const char *path)
{
#ifdef _WIN32
    bool good = CreateDirectoryW(wide(path), nullptr);
#else
    bool good = !mkdir(path, 0777);
#endif
    FileFacts facts;
    NEED(good || (file_facts(path, &facts) && facts.folder), "the folder %s cannot be made", path);
}

static void add_name(Names *out, const char *folder, const char *name)
{
    FileFacts facts;
    if (name[0] != '.' && file_facts(text("%s/%s", folder, name), &facts) && !facts.folder) {
        PUSH(out, name);
    }
}

static int by_bytes(const void *a, const void *b) { return strcmp(*(const char *const *)a, *(const char *const *)b); }

Names folder_files(const char *folder)
{
    Names out = {0};
#ifdef _WIN32
    WIN32_FIND_DATAW entry;
    HANDLE search = FindFirstFileW(wide(text("%s/*", folder)), &entry);
    for (bool more = search != INVALID_HANDLE_VALUE; more; more = FindNextFileW(search, &entry)) {
        add_name(&out, folder, narrow(entry.cFileName));
    }
    if (search != INVALID_HANDLE_VALUE) {
        (void)FindClose(search);
    }
#else
    DIR *entries = opendir(folder);
    for (const struct dirent *entry; entries && (entry = readdir(entries));) {
        add_name(&out, folder, text("%s", entry->d_name));
    }
    if (entries) {
        (void)closedir(entries);
    }
#endif
    if (out.count) {
        qsort(out.items, out.count, sizeof *out.items, by_bytes);
    }
    return out;
}
