#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>

#define ITERATIONS 100000

int shared_counter = 0;

pthread_mutex_t counter_mutex = PTHREAD_MUTEX_INITIALIZER;

void *increment_counter(void *arg)
{
    (void)arg;

    for (int i = 0; i < ITERATIONS; i++) {

        pthread_mutex_lock(&counter_mutex);

        shared_counter++;

        pthread_mutex_unlock(&counter_mutex);
    }

    return NULL;
}

int main(void)
{
    pthread_t thread1;
    pthread_t thread2;

    if (pthread_create(&thread1, NULL,
                       increment_counter, NULL) != 0) {
        fprintf(stderr, "Thread 1 creation failed\n");
        return EXIT_FAILURE;
    }

    if (pthread_create(&thread2, NULL,
                       increment_counter, NULL) != 0) {
        fprintf(stderr, "Thread 2 creation failed\n");
        pthread_join(thread1, NULL);
        return EXIT_FAILURE;
    }

    pthread_join(thread1, NULL);
    pthread_join(thread2, NULL);

    printf("Expected counter value: %d\n",
           ITERATIONS * 2);

    printf("Actual counter value:   %d\n",
           shared_counter);

    pthread_mutex_destroy(&counter_mutex);

    return EXIT_SUCCESS;
}