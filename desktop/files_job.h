#include "files_transfer.h"

// Paths and file identities are snapshotted on copy, cut or drag. A worker
// never borrows the browser's mutable enumeration or touches UI controls.
struct source_entry {
    path_char path[WIN_PATH];
    uint64_t device, object;
};
struct file_batch {
    struct source_entry *entries;
    int count, move;
};
struct file_job {
    struct file_batch batch;
    path_char folder[WIN_PATH];
    SDL_AtomicInt cancel, finished, completed;
    SDL_Thread *thread;
    uint64_t folder_device, folder_object;
    int reported;
    char error[256];
};

static int source_identity(const path_char *path, uint64_t *device, uint64_t *object) {
#ifdef _WIN32
    HANDLE file =
        CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                    FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return 0;
    BY_HANDLE_FILE_INFORMATION info;
    int ok = GetFileInformationByHandle(file, &info);
    CloseHandle(file);
    if (!ok || (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
        return 0;
    *device = info.dwVolumeSerialNumber;
    *object = ((uint64_t)info.nFileIndexHigh << 32) | info.nFileIndexLow;
#else
    struct stat st;
    if (lstat(path, &st) || !(S_ISDIR(st.st_mode) || S_ISREG(st.st_mode)))
        return 0;
    *device = st.st_dev;
    *object = st.st_ino;
#endif
    return 1;
}

static void clear_batch(struct file_batch *batch) {
    free(batch->entries);
    *batch = (struct file_batch){0};
}
static int SDLCALL transfer_worker(void *data) {
    struct file_job *job = data;
    for (int i = 0; i < job->batch.count; i++) {
        struct source_entry *src = &job->batch.entries[i];
        uint64_t device, object;
        if (SDL_GetAtomicInt(&job->cancel))
            break;
        if (!source_identity(job->folder, &device, &object) || device != job->folder_device ||
            object != job->folder_object) {
            SDL_strlcpy(job->error, "Destination changed or unavailable", sizeof job->error);
            break;
        }
        if (!source_identity(src->path, &device, &object) || device != src->device ||
            object != src->object) {
            SDL_strlcpy(job->error, "Source changed or unavailable", sizeof job->error);
            break;
        }
        if (!transfer_item(src->path, job->folder, job->batch.move, &job->cancel, job->error,
                           sizeof job->error))
            break;
        SDL_SetAtomicInt(&job->completed, i + 1);
    }
    SDL_SetAtomicInt(&job->finished, 1);
    return 0;
}

static int start_job(win_app *a, struct file_job *job, const struct file_batch *batch,
                     const path_char *folder, int move) {
    if (!batch->count || job->thread)
        return 0;
    for (int i = 0; i < batch->count; i++)
        if (!transfer_target(batch->entries[i].path, folder)) {
            win_status(a, "Choose a folder outside the selection");
            return 0;
        }
    if (!source_identity(folder, &job->folder_device, &job->folder_object)) {
        win_status(a, "Destination is a link or unavailable");
        return 0;
    }
    job->reported = 0;
    size_t bytes = sizeof(*batch->entries) * batch->count;
    job->batch.entries = malloc(bytes);
    if (!job->batch.entries) {
        win_status(a, "Not enough memory for this transfer");
        return 0;
    }
    memcpy(job->batch.entries, batch->entries, bytes);
    job->batch.count = batch->count;
    job->batch.move = move;
    memcpy(job->folder, folder, sizeof job->folder);
    SDL_SetAtomicInt(&job->cancel, 0);
    SDL_SetAtomicInt(&job->finished, 0);
    SDL_SetAtomicInt(&job->completed, 0);
    job->error[0] = 0;
    job->thread = SDL_CreateThread(transfer_worker, "files-transfer", job);
    if (!job->thread) {
        clear_batch(&job->batch);
        win_status(a, "Could not start the transfer");
        return 0;
    }
    win_status(a, "%s %d item%s · Esc cancels", move ? "Moving" : "Copying", batch->count,
               batch->count == 1 ? "" : "s");
    return 1;
}

static void join_job(struct file_job *job) {
    if (job->thread) {
        SDL_WaitThread(job->thread, NULL);
        job->thread = NULL;
    }
    clear_batch(&job->batch);
}
