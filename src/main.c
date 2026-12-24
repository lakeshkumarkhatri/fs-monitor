#define _GNU_SOURCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/inotify.h>
#include <time.h>
#include <openssl/evp.h>
#include <pthread.h>
#include <sys/wait.h>
#include <stdint.h>
#include <limits.h>

#define BUFFER_SIZE 4096
#define PATH_SIZE 1024
#define HASH_SIZE 65
#define MAX_FILES 1000
#define BASELINE_FILE "data/baseline.dat"
#define QUEUE_SIZE 128

/* Structure for storing filesystem events */
struct queued_event {
    uint32_t mask;
    char name[PATH_SIZE];
};

/* Thread-safe event queue */
struct event_queue {
    struct queued_event events[QUEUE_SIZE];

    int front;
    int rear;
    int count;
    int shutdown;

    pthread_mutex_t mutex;
    pthread_cond_t not_empty;
    pthread_cond_t not_full;
};

/* Shared event queue */
struct event_queue event_queue = {
    .front = 0,
    .rear = 0,
    .count = 0,
    .shutdown = 0,
    .mutex = PTHREAD_MUTEX_INITIALIZER,
    .not_empty = PTHREAD_COND_INITIALIZER,
    .not_full = PTHREAD_COND_INITIALIZER
};

/* Pipe used to communicate with logger process */
int logger_pipe_fd = -1;

volatile sig_atomic_t stop_monitoring = 0;

char monitored_directory[PATH_SIZE];

struct baseline_entry {
    char filename[PATH_SIZE];
    char hash[HASH_SIZE];
};

struct baseline_entry baseline[MAX_FILES];
int baseline_count = 0;

/* Handle Ctrl+C */
void handle_signal(int signal_number)
{
    (void)signal_number;
    stop_monitoring = 1;
}
/* Add a filesystem event to the shared queue */
int enqueue_event(uint32_t mask, const char *name)
{
    pthread_mutex_lock(&event_queue.mutex);

    /* Wait while the queue is full */
    while (event_queue.count == QUEUE_SIZE &&
           !event_queue.shutdown) {

        pthread_cond_wait(
            &event_queue.not_full,
            &event_queue.mutex
        );
    }

    if (event_queue.shutdown) {
        pthread_mutex_unlock(&event_queue.mutex);
        return -1;
    }

    event_queue.events[event_queue.rear].mask = mask;

    snprintf(
        event_queue.events[event_queue.rear].name,
        PATH_SIZE,
        "%s",
        name
    );

    event_queue.rear =
        (event_queue.rear + 1) % QUEUE_SIZE;

    event_queue.count++;

    pthread_cond_signal(&event_queue.not_empty);

    pthread_mutex_unlock(&event_queue.mutex);

    return 0;
}

/* Remove a filesystem event from the shared queue */
int dequeue_event(struct queued_event *event)
{
    pthread_mutex_lock(&event_queue.mutex);

    /* Wait until an event arrives or shutdown begins */
    while (event_queue.count == 0 &&
           !event_queue.shutdown) {

        pthread_cond_wait(
            &event_queue.not_empty,
            &event_queue.mutex
        );
    }

    if (event_queue.count == 0 &&
        event_queue.shutdown) {

        pthread_mutex_unlock(&event_queue.mutex);
        return 0;
    }

    *event = event_queue.events[event_queue.front];

    event_queue.front =
        (event_queue.front + 1) % QUEUE_SIZE;

    event_queue.count--;

    pthread_cond_signal(&event_queue.not_full);

    pthread_mutex_unlock(&event_queue.mutex);

    return 1;
}
/* Safely shut down the event queue */
void shutdown_event_queue(void)
{
    pthread_mutex_lock(&event_queue.mutex);

    event_queue.shutdown = 1;

    pthread_cond_broadcast(&event_queue.not_empty);
    pthread_cond_broadcast(&event_queue.not_full);

    pthread_mutex_unlock(&event_queue.mutex);
}
/* Write messages to activity log */
void log_event(const char *message)
{
    time_t now = time(NULL);
    struct tm local_time;
    char timestamp[30];
    char log_line[2048];

    if (localtime_r(&now, &local_time) == NULL)
        return;

    strftime(timestamp, sizeof(timestamp),
             "%Y-%m-%d %H:%M:%S", &local_time);

    snprintf(log_line, sizeof(log_line),
             "[%s] %s\n", timestamp, message);

    /* Use the logger process when its pipe is available */
    if (logger_pipe_fd != -1) {
        size_t total_written = 0;
        size_t length = strlen(log_line);

        while (total_written < length) {
            ssize_t written = write(
                logger_pipe_fd,
                log_line + total_written,
                length - total_written
            );

            if (written == -1) {
                if (errno == EINTR)
                    continue;

                perror("[LOGGER] Pipe write failed");
                return;
            }

            total_written += (size_t)written;
        }

        return;
    }

    /* Fallback: direct logging before logger startup */
    FILE *file = fopen("logs/activity.log", "a");

    if (file == NULL) {
        perror("Log file");
        return;
    }

    fputs(log_line, file);
    fclose(file);
}

/* Calculate SHA-256 fingerprint */
int calculate_sha256(const char *filepath,
                     char *output,
                     size_t output_size)
{
    FILE *file;
    EVP_MD_CTX *context;

    unsigned char buffer[4096];
    unsigned char digest[EVP_MAX_MD_SIZE];

    unsigned int digest_length = 0;
    size_t bytes_read;

    if (output_size < HASH_SIZE)
        return -1;

    file = fopen(filepath, "rb");

    if (file == NULL)
        return -1;

    context = EVP_MD_CTX_new();

    if (context == NULL) {
        fclose(file);
        return -1;
    }

    if (EVP_DigestInit_ex(context, EVP_sha256(), NULL) != 1) {
        EVP_MD_CTX_free(context);
        fclose(file);
        return -1;
    }

    while ((bytes_read = fread(buffer, 1, sizeof(buffer), file)) > 0) {

        if (EVP_DigestUpdate(context, buffer, bytes_read) != 1) {
            EVP_MD_CTX_free(context);
            fclose(file);
            return -1;
        }
    }

    if (ferror(file)) {
        EVP_MD_CTX_free(context);
        fclose(file);
        return -1;
    }

    if (EVP_DigestFinal_ex(context, digest, &digest_length) != 1 ||
        digest_length != 32) {

        EVP_MD_CTX_free(context);
        fclose(file);
        return -1;
    }

    EVP_MD_CTX_free(context);
    fclose(file);

    /* Convert binary hash to hexadecimal */
    for (unsigned int i = 0; i < digest_length; i++) {
        snprintf(output + (i * 2),
                 output_size - (i * 2),
                 "%02x", digest[i]);
    }

    output[digest_length * 2] = '\0';

    return 0;
}

/* Search for a file in the saved baseline */
int find_baseline_entry(const char *filename)
{
    for (int i = 0; i < baseline_count; i++) {

        if (strcmp(baseline[i].filename, filename) == 0)
            return i;
    }

    return -1;
}

/* Load saved baseline */
int load_baseline(void)
{
    FILE *file = fopen(BASELINE_FILE, "r");

    char line[PATH_SIZE + HASH_SIZE + 10];

    baseline_count = 0;

    if (file == NULL)
        return -1;

    while (fgets(line, sizeof(line), file) != NULL) {

        char *separator = strchr(line, '\t');
        size_t filename_length;
        char *hash;

        if (separator == NULL)
            continue;

        *separator = '\0';

        hash = separator + 1;
        hash[strcspn(hash, "\r\n")] = '\0';

        filename_length = strlen(line);

        if (filename_length == 0 ||
            filename_length >= PATH_SIZE ||
            strlen(hash) != 64)
            continue;

        if (baseline_count >= MAX_FILES)
            break;

        /*
         * Safe copy:
         * filename_length was checked against PATH_SIZE above.
         */
        memcpy(baseline[baseline_count].filename,
               line, filename_length + 1);

        memcpy(baseline[baseline_count].hash,
               hash, HASH_SIZE);

        baseline_count++;
    }

    fclose(file);

    return 0;
}

/* Create baseline from regular files in directory */
int create_baseline(const char *directory)
{
    DIR *dir = opendir(directory);

    struct dirent *entry;
    struct stat info;

    char filepath[PATH_SIZE];
    char hash[HASH_SIZE];

    FILE *output;

    int count = 0;

    if (dir == NULL) {
        perror("Cannot open directory");
        return -1;
    }

    output = fopen(BASELINE_FILE, "w");

    if (output == NULL) {
        perror("Cannot create baseline");
        closedir(dir);
        return -1;
    }

    while ((entry = readdir(dir)) != NULL) {

        int path_length;

        if (strcmp(entry->d_name, ".") == 0 ||
            strcmp(entry->d_name, "..") == 0)
            continue;

        path_length = snprintf(
            filepath,
            sizeof(filepath),
            "%s/%s",
            directory,
            entry->d_name
        );

        if (path_length < 0 ||
            (size_t)path_length >= sizeof(filepath))
            continue;

        if (lstat(filepath, &info) == -1 ||
            !S_ISREG(info.st_mode))
            continue;

        if (count >= MAX_FILES) {
            printf("Maximum baseline file limit reached.\n");
            break;
        }

        /* Tab and newline filenames are not supported */
        if (strchr(entry->d_name, '\t') != NULL ||
            strchr(entry->d_name, '\n') != NULL) {

            printf("Skipping unsupported filename: %s\n",
                   entry->d_name);
            continue;
        }

        if (calculate_sha256(filepath, hash, sizeof(hash)) == -1) {
            printf("Could not hash: %s\n", entry->d_name);
            continue;
        }

        if (fprintf(output, "%s\t%s\n",
                    entry->d_name, hash) < 0) {

            perror("Writing baseline");
            fclose(output);
            closedir(dir);
            return -1;
        }

        printf("[BASELINE ADDED] %s\n", entry->d_name);

        count++;
    }

    fclose(output);
    closedir(dir);

    printf("\nBaseline created successfully.\n");
    printf("Files recorded: %d\n", count);

    char message[128];

    snprintf(message, sizeof(message),
             "Baseline created with %d files", count);

    log_event(message);

    return 0;
}

/* Collect metadata and verify file integrity */
void log_file_metadata(const char *directory,
                       const char *filename)
{
    struct stat info;

    char filepath[PATH_SIZE];
    char hash[HASH_SIZE];
    char message[1024];
    char modified[30];

    struct tm local_time;

    int path_length;

    path_length = snprintf(
        filepath,
        sizeof(filepath),
        "%s/%s",
        directory,
        filename
    );

    if (path_length < 0 ||
        (size_t)path_length >= sizeof(filepath))
        return;

    if (stat(filepath, &info) == -1 ||
        !S_ISREG(info.st_mode))
        return;

    if (localtime_r(&info.st_mtime, &local_time) == NULL)
        return;

    strftime(modified, sizeof(modified),
             "%Y-%m-%d %H:%M:%S", &local_time);

    if (calculate_sha256(filepath, hash, sizeof(hash)) == -1)
        return;

    snprintf(
        message,
        sizeof(message),
        "Metadata | File: %s | Size: %ld bytes | "
        "Permissions: %04o | Owner ID: %u | "
        "Modified: %s | SHA-256: %s",
        filename,
        (long)info.st_size,
        (unsigned int)(info.st_mode & 07777),
        (unsigned int)info.st_uid,
        modified,
        hash
    );

    log_event(message);

    int index = find_baseline_entry(filename);

    if (index == -1) {

        snprintf(
            message,
            sizeof(message),
            "NEW FILE ALERT: %s is not in the saved baseline",
            filename
        );

        printf("[NEW FILE ALERT] %s\n", filename);
        log_event(message);
    }

    else if (strcmp(hash, baseline[index].hash) != 0) {

        snprintf(
            message,
            sizeof(message),
            "INTEGRITY ALERT: File content changed: %s",
            filename
        );

        printf("[INTEGRITY ALERT] Content changed: %s\n",
               filename);

        log_event(message);
    }

    else {

        printf("[INTEGRITY OK] %s\n", filename);
    }
}

/* Display and process filesystem events */
void display_event(struct inotify_event *event)
{
    const char *name =
        (event->len > 0 && event->name[0] != '\0')
        ? event->name : "[Directory itself]";

    char message[512];

    if (event->mask & IN_Q_OVERFLOW) {

        printf("[WARNING] Event queue overflow.\n");
        log_event("WARNING: Event queue overflow");

        return;
    }

    printf("\n----------------------------------------\n");

    if (event->mask & IN_CREATE) {

        printf("[CREATED] %s\n", name);

        snprintf(message, sizeof(message),
                 "File or directory created: %s", name);

        log_event(message);
    }

    if (event->mask & IN_MODIFY) {

        printf("[MODIFIED] %s\n", name);

        snprintf(message, sizeof(message),
                 "File modified: %s", name);

        log_event(message);
    }

    if (event->mask & IN_CLOSE_WRITE) {

        printf("[WRITE COMPLETED] %s\n", name);

        snprintf(message, sizeof(message),
                 "Write completed: %s", name);

        log_event(message);
    }

    if (event->mask & IN_DELETE) {

        printf("[DELETED] %s\n", name);

        snprintf(message, sizeof(message),
                 "File or directory deleted: %s", name);

        log_event(message);
    }

    if (event->mask & IN_MOVED_FROM) {

        printf("[MOVED OUT] %s\n", name);

        snprintf(message, sizeof(message),
                 "Moved out: %s", name);

        log_event(message);
    }

    if (event->mask & IN_MOVED_TO) {

        printf("[MOVED IN] %s\n", name);

        snprintf(message, sizeof(message),
                 "Moved in: %s", name);

        log_event(message);
    }

    if (event->mask & IN_ATTRIB) {

        printf("[ATTRIBUTES CHANGED] %s\n", name);

        snprintf(message, sizeof(message),
                 "Attributes changed: %s", name);

        log_event(message);
    }

    if (event->mask & IN_DELETE_SELF) {

        printf("[WARNING] Monitored directory deleted.\n");

        log_event("WARNING: Monitored directory deleted");
    }

    if (event->mask & IN_MOVE_SELF) {

        printf("[WARNING] Monitored directory moved.\n");

        log_event("WARNING: Monitored directory moved");
    }

    /*
     * Check integrity after a write has finished
     * or file attributes have changed.
     */
    if (event->len > 0 &&
        !(event->mask & IN_ISDIR) &&
        !(event->mask & (IN_DELETE | IN_MOVED_FROM)) &&
        (event->mask & (IN_CLOSE_WRITE | IN_ATTRIB))) {

        log_file_metadata(monitored_directory, name);
    }

    printf("----------------------------------------\n");

    fflush(stdout);
}
/* Worker thread: process queued filesystem events */
void *event_worker(void *argument)
{
    struct queued_event queued;

    (void)argument;

    while (dequeue_event(&queued) == 1) {
        union {
            struct inotify_event alignment;
            char buffer[sizeof(struct inotify_event) + PATH_SIZE];
        } storage;

        struct inotify_event *event =
            (struct inotify_event *)storage.buffer;
        size_t name_length = strlen(queued.name);

        memset(&storage, 0, sizeof(storage));
        event->mask = queued.mask;

        if (name_length > 0) {
            event->len = (uint32_t)(name_length + 1);
            memcpy(storage.buffer + sizeof(struct inotify_event),
                   queued.name, name_length + 1);
        } else {
            event->len = 0;
        }

        display_event(event);
    }

    printf("\n[WORKER] Event processing thread stopped.\n");
    return NULL;
}

/* Child process: receive log messages and write activity log */
void logger_process(int read_fd)
{
    char buffer[1024];
    ssize_t bytes_read;
    int exit_status = EXIT_SUCCESS;

    FILE *log_file = fopen("logs/activity.log", "a");
    if (log_file == NULL) {
        perror("[LOGGER] Cannot open activity log");
        close(read_fd);
        _exit(EXIT_FAILURE);
    }

    while ((bytes_read = read(read_fd, buffer, sizeof(buffer))) > 0) {
        size_t written = fwrite(buffer, 1, (size_t)bytes_read, log_file);

        if (written != (size_t)bytes_read) {
            perror("[LOGGER] Log write failed");
            exit_status = EXIT_FAILURE;
            break;
        }

        if (fflush(log_file) == EOF) {
            perror("[LOGGER] Log flush failed");
            exit_status = EXIT_FAILURE;
            break;
        }
    }

    if (bytes_read == -1) {
        if (errno != EINTR)
            perror("[LOGGER] Pipe read failed");
        exit_status = EXIT_FAILURE;
    }

    if (fclose(log_file) == EOF) {
        perror("[LOGGER] Log close failed");
        exit_status = EXIT_FAILURE;
    }

    close(read_fd);
    _exit(exit_status);
}

int main(int argc, char *argv[])
{
    struct stat info;
    struct sigaction sa;

    int notify_fd = -1;
    int watch_descriptor = -1;
    int pipe_fds[2] = {-1, -1};
    pid_t logger_pid = -1;
    pthread_t worker_thread;
    int worker_started = 0;
    int exit_status = EXIT_SUCCESS;

    printf("========================================\n");
    printf("     LINUX FILE SYSTEM MONITOR\n");
    printf("========================================\n");

    /* Baseline creation mode */
    if (argc == 3 && strcmp(argv[1], "--baseline") == 0) {
        if (stat(argv[2], &info) == -1 || !S_ISDIR(info.st_mode)) {
            fprintf(stderr, "Invalid directory.\n");
            return EXIT_FAILURE;
        }

        return create_baseline(argv[2]) == 0
               ? EXIT_SUCCESS : EXIT_FAILURE;
    }

    /* Normal monitoring mode */
    if (argc != 2) {
        fprintf(stderr,
                "Usage:\n"
                "  %s <directory>\n"
                "  %s --baseline <directory>\n",
                argv[0], argv[0]);
        return EXIT_FAILURE;
    }

    if (stat(argv[1], &info) == -1) {
        perror("Directory access");
        return EXIT_FAILURE;
    }

    if (!S_ISDIR(info.st_mode)) {
        fprintf(stderr, "Path is not a directory.\n");
        return EXIT_FAILURE;
    }

    if (access(argv[1], R_OK | X_OK) == -1) {
        perror("Directory permissions");
        return EXIT_FAILURE;
    }

    int path_length = snprintf(monitored_directory,
                               sizeof(monitored_directory),
                               "%s", argv[1]);

    if (path_length < 0 ||
        (size_t)path_length >= sizeof(monitored_directory)) {
        fprintf(stderr, "Directory path too long.\n");
        return EXIT_FAILURE;
    }

    /* Load saved baseline before starting the logger process. */
    if (load_baseline() == -1) {
        fprintf(stderr,
                "Baseline not found. Create it first using:\n"
                "./fsmonitor --baseline %s\n",
                monitored_directory);
        return EXIT_FAILURE;
    }

    /* Create the parent-to-child logger pipe. */
    if (pipe(pipe_fds) == -1) {
        perror("Logger pipe");
        return EXIT_FAILURE;
    }

    /* Avoid process termination if the logger closes its read end. */
    if (signal(SIGPIPE, SIG_IGN) == SIG_ERR) {
        perror("Ignore SIGPIPE");
        close(pipe_fds[0]);
        close(pipe_fds[1]);
        return EXIT_FAILURE;
    }

    /*
     * Fork before creating any threads. The child becomes the
     * dedicated activity-log writer.
     */
    logger_pid = fork();

    if (logger_pid == -1) {
        perror("Logger fork");
        close(pipe_fds[0]);
        close(pipe_fds[1]);
        return EXIT_FAILURE;
    }

    if (logger_pid == 0) {
    /* The parent handles Ctrl+C; the logger exits when its pipe closes. */
    struct sigaction child_sa;
    memset(&child_sa, 0, sizeof(child_sa));
    child_sa.sa_handler = SIG_IGN;
    sigemptyset(&child_sa.sa_mask);

    if (sigaction(SIGINT, &child_sa, NULL) == -1) {
        perror("[LOGGER] Cannot ignore SIGINT");
        _exit(EXIT_FAILURE);
    }

    close(pipe_fds[1]);
    logger_process(pipe_fds[0]);
}

    /* Parent process keeps only the pipe write end. */
    close(pipe_fds[0]);
    pipe_fds[0] = -1;
    logger_pipe_fd = pipe_fds[1];

    printf("\nTarget Directory: %s\n", monitored_directory);
    printf("Baseline files loaded: %d\n", baseline_count);

    /* Initialize inotify. */
    notify_fd = inotify_init1(IN_CLOEXEC);
    if (notify_fd == -1) {
        perror("inotify initialization");
        exit_status = EXIT_FAILURE;
        goto cleanup;
    }

    unsigned int event_mask =
        IN_CREATE |
        IN_MODIFY |
        IN_CLOSE_WRITE |
        IN_DELETE |
        IN_MOVED_FROM |
        IN_MOVED_TO |
        IN_ATTRIB |
        IN_DELETE_SELF |
        IN_MOVE_SELF;

    /* Add directory watch. */
    watch_descriptor = inotify_add_watch(notify_fd,
                                         monitored_directory,
                                         event_mask);
    if (watch_descriptor == -1) {
        perror("inotify watch");
        exit_status = EXIT_FAILURE;
        goto cleanup;
    }

    /* Configure Ctrl+C. */
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handle_signal;
    sigemptyset(&sa.sa_mask);

    if (sigaction(SIGINT, &sa, NULL) == -1) {
        perror("Signal handler");
        exit_status = EXIT_FAILURE;
        goto cleanup;
    }

    /* Start the event worker only after the logger child exists. */
    int thread_result = pthread_create(&worker_thread,
                                       NULL,
                                       event_worker,
                                       NULL);
    if (thread_result != 0) {
        fprintf(stderr, "Failed to create worker thread: %s\n",
                strerror(thread_result));
        exit_status = EXIT_FAILURE;
        goto cleanup;
    }
    worker_started = 1;

    printf("[THREAD] Event-processing worker started.\n");
    printf("[PROCESS] Logger child process started (PID: %ld).\n",
           (long)logger_pid);
    printf("\nDirectory validation: SUCCESS\n");
    printf("inotify initialization: SUCCESS\n");
    printf("Directory watch: ACTIVE\n");
    printf("Activity logging: ENABLED\n");
    printf("Metadata collection: ENABLED\n");
    printf("SHA-256 fingerprinting: ENABLED\n");
    printf("Integrity verification: ENABLED\n");
    printf("\nMonitoring filesystem activities...\n");
    printf("Press Ctrl+C to stop monitoring.\n");
    fflush(stdout);

    /* Aligned buffer for kernel inotify events. */
    union {
        struct inotify_event alignment;
        char buffer[BUFFER_SIZE];
    } event_buffer;

    /* Main thread reads inotify events and queues them for the worker. */
    while (!stop_monitoring) {
        ssize_t length = read(notify_fd,
                              event_buffer.buffer,
                              sizeof(event_buffer.buffer));

        if (length == -1) {
            if (errno == EINTR) {
                if (stop_monitoring)
                    break;
                continue;
            }

            perror("Event reading");
            exit_status = EXIT_FAILURE;
            break;
        }

        if (length == 0)
            continue;

        size_t position = 0;
        size_t available = (size_t)length;

        while (position + sizeof(struct inotify_event) <= available) {
            struct inotify_event *event =
                (struct inotify_event *)(event_buffer.buffer + position);

            size_t record_size =
                sizeof(struct inotify_event) + (size_t)event->len;

            /* Guard against malformed or incomplete event records. */
            if (record_size > available - position) {
                fprintf(stderr, "Invalid inotify event record.\n");
                exit_status = EXIT_FAILURE;
                stop_monitoring = 1;
                break;
            }

            char event_name[PATH_SIZE] = {0};

            if (event->len > 0) {
                size_t name_length = strnlen(event->name, event->len);

                if (name_length >= sizeof(event_name))
                    name_length = sizeof(event_name) - 1;

                memcpy(event_name, event->name, name_length);
                event_name[name_length] = '\0';
            }

            if (enqueue_event(event->mask, event_name) == -1) {
                if (!event_queue.shutdown) {
                    fprintf(stderr, "Failed to enqueue filesystem event.\n");
                    exit_status = EXIT_FAILURE;
                }
                stop_monitoring = 1;
                break;
            }

            position += record_size;
        }
    }

    printf("\nStopping filesystem monitor...\n");

cleanup:
    if (watch_descriptor != -1 && notify_fd != -1)
        inotify_rm_watch(notify_fd, watch_descriptor);

    if (notify_fd != -1)
        close(notify_fd);

    /*
     * Signal shutdown and let the worker drain all queued events.
     * Join before closing the pipe so all final log messages reach
     * the logger child.
     */
    if (worker_started) {
        shutdown_event_queue();
        pthread_join(worker_thread, NULL);
    }

    if (logger_pipe_fd != -1) {
        close(logger_pipe_fd);
        logger_pipe_fd = -1;
    }

    if (logger_pid > 0) {
        int wait_status;
        pid_t waited;

        do {
            waited = waitpid(logger_pid, &wait_status, 0);
        } while (waited == -1 && errno == EINTR);

        if (waited == -1) {
            perror("Waiting for logger process");
            exit_status = EXIT_FAILURE;
        } else if (WIFEXITED(wait_status) &&
                   WEXITSTATUS(wait_status) != EXIT_SUCCESS) {
            fprintf(stderr, "Logger process reported a failure.\n");
            exit_status = EXIT_FAILURE;
        } else if (WIFSIGNALED(wait_status)) {
            fprintf(stderr, "Logger process terminated by signal %d.\n",
                    WTERMSIG(wait_status));
            exit_status = EXIT_FAILURE;
        }
    }

    printf("Monitoring stopped successfully.\n");
    return exit_status;
}




