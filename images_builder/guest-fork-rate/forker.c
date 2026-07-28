#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <time.h>
#include <pthread.h>

#define BATCH_CREATIONS 100000UL   // how many pthread_create/join before re-checking time
#define TARGET_SECONDS  1.0        // run at least this long per measurement

static void *thread_func(void *arg)
{
    // do nothing, just return
    (void)arg;
    return NULL;
}

static double timespec_diff_sec(const struct timespec *start,
                                const struct timespec *end)
{
    time_t ds = end->tv_sec - start->tv_sec;
    long   dn = end->tv_nsec - start->tv_nsec;
    return (double)ds + (double)dn / 1e9;
}

int main(void)
{
    for (;;) { // infinite measurement loop
        struct timespec t_start, t_now;
        unsigned long long nb_threads = 0;

        if (clock_gettime(CLOCK_MONOTONIC, &t_start) != 0) {
            perror("clock_gettime");
            return EXIT_FAILURE;
        }

        for (;;) {
            // do BATCH_CREATIONS create/join cycles before touching time again
            for (unsigned long i = 0; i < BATCH_CREATIONS; ++i) {
                pthread_t th;

                if (pthread_create(&th, NULL, thread_func, NULL) != 0) {
                    perror("pthread_create");
                    return EXIT_FAILURE;
                }

                if (pthread_join(th, NULL) != 0) {
                    perror("pthread_join");
                    return EXIT_FAILURE;
                }

                nb_threads++;
            }

            if (clock_gettime(CLOCK_MONOTONIC, &t_now) != 0) {
                perror("clock_gettime");
                return EXIT_FAILURE;
            }

            double elapsed = timespec_diff_sec(&t_start, &t_now);

            // stop once we've run at least TARGET_SECONDS
            if (elapsed >= TARGET_SECONDS) {
                double bw = nb_threads / elapsed; // threads per second
                printf("bandwidth de création : %.0f threads/s "
                       "(%llu threads en %.3f s)\n",
                       bw, nb_threads, elapsed);
                fflush(stdout);
                break;
            }
        }

        // then loop again for a new measurement
    }

    return EXIT_SUCCESS;
}