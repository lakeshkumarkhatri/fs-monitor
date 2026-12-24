#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <unistd.h>

void *monitor_thread(void *arg)
{
    (void)arg;

    for (int i = 1; i <= 5; i++) {
        printf("[Monitor Thread] Checking filesystem... %d\n", i);
        sleep(1);
    }

    return NULL;
}

void *logger_thread(void *arg)
{
    (void)arg;

    for (int i = 1; i <= 5; i++) {
        printf("[Logger Thread] Processing log... %d\n", i);
        sleep(1);
    }

    return NULL;
}

int main(void)
{
    pthread_t monitor;
    pthread_t logger;

    printf("Main process started. PID: %d\n", getpid());

    if (pthread_create(&monitor, NULL, monitor_thread, NULL) != 0) {
        fprintf(stderr, "Failed to create monitor thread\n");
        return EXIT_FAILURE;
    }

    if (pthread_create(&logger, NULL, logger_thread, NULL) != 0) {
        fprintf(stderr, "Failed to create logger thread\n");
        pthread_join(monitor, NULL);
        return EXIT_FAILURE;
    }

    pthread_join(monitor, NULL);
    pthread_join(logger, NULL);

    printf("Both threads completed successfully.\n");

    return EXIT_SUCCESS;
}
