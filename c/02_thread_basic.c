/*
 * 2번: 쓰레드 관련 함수 연습
 *
 * 1부터 N까지의 합을 여러 개의 작업 쓰레드가 나누어 계산하고,
 * pthread_create/join, pthread_mutex, pthread_once를 사용해
 * 결과를 합산하는 프로그램이다.
 *
 * 사용법: ./bin/02_thread_basic [쓰레드 수] [N]
 *   예) ./bin/02_thread_basic 4 1000000
 */
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define MAX_THREADS 32

typedef struct {
    int id;
    long long start;
    long long end;
    long long partial_sum;
} worker_arg_t;

static pthread_mutex_t sum_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_once_t once_control = PTHREAD_ONCE_INIT;
static long long total_sum = 0;
static double start_time = 0.0;

static double now_seconds(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == -1) {
        perror("clock_gettime");
        return 0.0;
    }
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1000000000.0;
}

/* pthread_once()에 의해 전체 쓰레드 중 단 한 번만 실행된다. */
static void init_once(void) {
    start_time = now_seconds();
    printf("[once] 공용 자원 초기화를 한 번만 수행했습니다. (thread=%lu)\n",
           (unsigned long)pthread_self());
}

static void *worker(void *arg) {
    worker_arg_t *work = arg;

    pthread_once(&once_control, init_once);

    long long sum = 0;
    for (long long i = work->start; i <= work->end; i++) {
        sum += i;
    }
    work->partial_sum = sum;

    printf("[thread %d] id=%lu, %lld..%lld, 부분합=%lld\n",
           work->id, (unsigned long)pthread_self(), work->start, work->end, sum);

    /* 공유 변수 total_sum은 반드시 뮤텍스로 보호한다. */
    pthread_mutex_lock(&sum_lock);
    total_sum += sum;
    pthread_mutex_unlock(&sum_lock);

    return NULL;
}

static int parse_positive(const char *text, long long min, long long max,
                          long long *value) {
    char *end = NULL;
    errno = 0;
    long long parsed = strtoll(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' || parsed < min || parsed > max) {
        return -1;
    }
    *value = parsed;
    return 0;
}

int main(int argc, char *argv[]) {
    long long thread_count = 4;
    long long limit = 1000000LL;

    if (argc > 1 && parse_positive(argv[1], 1, MAX_THREADS, &thread_count) == -1) {
        fprintf(stderr, "쓰레드 수는 1~%d 사이여야 합니다.\n", MAX_THREADS);
        return EXIT_FAILURE;
    }
    if (argc > 2 && parse_positive(argv[2], 1, 1000000000LL, &limit) == -1) {
        fprintf(stderr, "N은 1 이상 10억 이하의 정수여야 합니다.\n");
        return EXIT_FAILURE;
    }
    if (argc > 3) {
        fprintf(stderr, "사용법: %s [쓰레드 수] [N]\n", argv[0]);
        return EXIT_FAILURE;
    }

    setvbuf(stdout, NULL, _IOLBF, 0);

    int n = (int)thread_count;
    pthread_t threads[MAX_THREADS];
    worker_arg_t args[MAX_THREADS];

    printf("1..%lld 합계를 쓰레드 %d개로 계산합니다.\n", limit, n);

    long long chunk = limit / n;
    long long remainder = limit % n;
    long long next = 1;

    for (int i = 0; i < n; i++) {
        long long count = chunk + (i < remainder ? 1 : 0);
        args[i].id = i + 1;
        args[i].start = next;
        args[i].end = next + count - 1;
        args[i].partial_sum = 0;
        next += count;

        int rc = pthread_create(&threads[i], NULL, worker, &args[i]);
        if (rc != 0) {
            fprintf(stderr, "pthread_create 실패: %s\n", strerror(rc));
            return EXIT_FAILURE;
        }
    }

    for (int i = 0; i < n; i++) {
        int rc = pthread_join(threads[i], NULL);
        if (rc != 0) {
            fprintf(stderr, "pthread_join 실패: %s\n", strerror(rc));
            return EXIT_FAILURE;
        }
    }

    long long expected = limit * (limit + 1) / 2;
    double elapsed = now_seconds() - start_time;

    printf("----------------------------------------------\n");
    printf("쓰레드 합계  : %lld\n", total_sum);
    printf("예상 값      : %lld\n", expected);
    printf("결과         : %s\n", total_sum == expected ? "일치" : "불일치");
    printf("소요 시간    : %.6f초\n", elapsed);

    pthread_mutex_destroy(&sum_lock);
    return total_sum == expected ? EXIT_SUCCESS : EXIT_FAILURE;
}
