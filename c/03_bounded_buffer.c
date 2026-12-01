/*
 * 3번: 생산자-소비자 문제 (제한 버퍼, Bounded Buffer)
 *
 * 생산자 2개 이상, 소비자 2개 이상이 하나의 원형 큐를 공유한다.
 * 뮤텍스 1개와 조건변수 2개(not_full, not_empty)로 상호 배제와
 * 동기화를 수행하며, 버퍼가 가득 차면 생산자가, 비면 소비자가 기다린다.
 *
 * 사용법: ./bin/03_bounded_buffer [-p 생산자수] [-c 소비자수]
 *                                [-b 버퍼크기] [-n 생산자당 항목수]
 *   예) ./bin/03_bounded_buffer -p 2 -c 2 -b 5 -n 4
 */
#include <errno.h>
#include <getopt.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define MAX_PRODUCERS 16
#define MAX_CONSUMERS 16
#define MAX_SLOTS 64

typedef struct {
    int producer_id;
    int sequence;
    int value;
} item_t;

typedef struct {
    item_t slots[MAX_SLOTS];
    int capacity;
    int head;
    int tail;
    int count;

    int producers_done;
    int producer_count;
    long long produced;
    long long consumed;

    pthread_mutex_t lock;
    pthread_cond_t not_empty;
    pthread_cond_t not_full;
} bounded_buffer_t;

typedef struct {
    bounded_buffer_t *buffer;
    int id;
    int items_to_produce;
    unsigned int seed;
} producer_arg_t;

typedef struct {
    bounded_buffer_t *buffer;
    int id;
    unsigned int seed;
    long long consumed;
} consumer_arg_t;

static void sleep_ms(int milliseconds) {
    struct timespec request;
    request.tv_sec = milliseconds / 1000;
    request.tv_nsec = (long)(milliseconds % 1000) * 1000000L;

    while (nanosleep(&request, &request) == -1 && errno == EINTR) {
        /* 시그널로 중단되면 남은 시간만큼 다시 잔다. */
    }
}

static int random_between(unsigned int *seed, int low, int high) {
    return low + (int)(rand_r(seed) % (unsigned int)(high - low + 1));
}

static void *producer_main(void *argp) {
    producer_arg_t *arg = argp;
    bounded_buffer_t *buffer = arg->buffer;

    for (int i = 1; i <= arg->items_to_produce; i++) {
        item_t item;
        item.producer_id = arg->id;
        item.sequence = i;
        item.value = arg->id * 1000 + i;

        pthread_mutex_lock(&buffer->lock);
        while (buffer->count == buffer->capacity) {
            printf("  [생산자 %d] 버퍼가 가득 참 (%d/%d) -> 대기\n",
                   arg->id, buffer->count, buffer->capacity);
            pthread_cond_wait(&buffer->not_full, &buffer->lock);
        }

        buffer->slots[buffer->tail] = item;
        buffer->tail = (buffer->tail + 1) % buffer->capacity;
        buffer->count++;
        buffer->produced++;

        printf("[생산자 %d] 항목 %d 생성 (value=%d)  버퍼 %d/%d\n",
               arg->id, i, item.value, buffer->count, buffer->capacity);
        pthread_cond_signal(&buffer->not_empty);
        pthread_mutex_unlock(&buffer->lock);

        sleep_ms(random_between(&arg->seed, 100, 400));
    }

    pthread_mutex_lock(&buffer->lock);
    buffer->producers_done++;
    printf("[생산자 %d] 생산 완료 (%d/%d)\n",
           arg->id, buffer->producers_done, buffer->producer_count);
    if (buffer->producers_done == buffer->producer_count) {
        /* 모든 생산자가 끝났음을 소비자들에게 알린다. */
        pthread_cond_broadcast(&buffer->not_empty);
    }
    pthread_mutex_unlock(&buffer->lock);

    return NULL;
}

static void *consumer_main(void *argp) {
    consumer_arg_t *arg = argp;
    bounded_buffer_t *buffer = arg->buffer;

    for (;;) {
        pthread_mutex_lock(&buffer->lock);
        while (buffer->count == 0 && !buffer->producers_done) {
            pthread_cond_wait(&buffer->not_empty, &buffer->lock);
        }

        if (buffer->count == 0 && buffer->producers_done) {
            pthread_mutex_unlock(&buffer->lock);
            break;
        }

        item_t item = buffer->slots[buffer->head];
        buffer->head = (buffer->head + 1) % buffer->capacity;
        buffer->count--;
        buffer->consumed++;
        arg->consumed++;

        printf("  [소비자 %d] 항목 소비 (생산자 %d, %d번째, value=%d)  버퍼 %d/%d\n",
               arg->id, item.producer_id, item.sequence, item.value,
               buffer->count, buffer->capacity);

        pthread_cond_signal(&buffer->not_full);
        pthread_mutex_unlock(&buffer->lock);

        sleep_ms(random_between(&arg->seed, 150, 500));
    }

    printf("  [소비자 %d] 종료 (소비한 항목 %lld개)\n", arg->id, arg->consumed);
    return NULL;
}

static void usage(const char *program) {
    printf("사용법: %s [-p 생산자수(2~%d)] [-c 소비자수(2~%d)]"
           " [-b 버퍼크기(1~%d)] [-n 생산자당 항목수]\n",
           program, MAX_PRODUCERS, MAX_CONSUMERS, MAX_SLOTS);
    printf("예: %s -p 2 -c 2 -b 5 -n 4\n", program);
}

static int parse_int(const char *text, int min, int max, int *value) {
    char *end = NULL;
    errno = 0;
    long parsed = strtol(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' || parsed < min || parsed > max) {
        return -1;
    }
    *value = (int)parsed;
    return 0;
}

int main(int argc, char *argv[]) {
    int producer_count = 2;
    int consumer_count = 2;
    int capacity = 5;
    int items_per_producer = 4;

    int opt;
    while ((opt = getopt(argc, argv, "p:c:b:n:h")) != -1) {
        switch (opt) {
        case 'p':
            if (parse_int(optarg, 2, MAX_PRODUCERS, &producer_count) == -1) {
                fprintf(stderr, "생산자 수는 2~%d 사이여야 합니다.\n", MAX_PRODUCERS);
                return EXIT_FAILURE;
            }
            break;
        case 'c':
            if (parse_int(optarg, 2, MAX_CONSUMERS, &consumer_count) == -1) {
                fprintf(stderr, "소비자 수는 2~%d 사이여야 합니다.\n", MAX_CONSUMERS);
                return EXIT_FAILURE;
            }
            break;
        case 'b':
            if (parse_int(optarg, 1, MAX_SLOTS, &capacity) == -1) {
                fprintf(stderr, "버퍼 크기는 1~%d 사이여야 합니다.\n", MAX_SLOTS);
                return EXIT_FAILURE;
            }
            break;
        case 'n':
            if (parse_int(optarg, 1, 100000, &items_per_producer) == -1) {
                fprintf(stderr, "생산자당 항목 수는 1~100000 사이여야 합니다.\n");
                return EXIT_FAILURE;
            }
            break;
        case 'h':
            usage(argv[0]);
            return EXIT_SUCCESS;
        default:
            usage(argv[0]);
            return EXIT_FAILURE;
        }
    }

    if (optind < argc) {
        usage(argv[0]);
        return EXIT_FAILURE;
    }

    setvbuf(stdout, NULL, _IOLBF, 0);

    bounded_buffer_t buffer;
    memset(&buffer, 0, sizeof(buffer));
    buffer.capacity = capacity;
    buffer.producer_count = producer_count;
    buffer.producers_done = 0;

    if (pthread_mutex_init(&buffer.lock, NULL) != 0 ||
        pthread_cond_init(&buffer.not_empty, NULL) != 0 ||
        pthread_cond_init(&buffer.not_full, NULL) != 0) {
        fprintf(stderr, "뮤텍스/조건변수 초기화 실패\n");
        return EXIT_FAILURE;
    }

    pthread_t producers[MAX_PRODUCERS];
    pthread_t consumers[MAX_CONSUMERS];
    producer_arg_t producer_args[MAX_PRODUCERS];
    consumer_arg_t consumer_args[MAX_CONSUMERS];

    printf("=== 생산자-소비자 (버퍼 %d칸, 생산자 %d명, 소비자 %d명, "
           "생산자당 항목 %d개) ===\n",
           capacity, producer_count, consumer_count, items_per_producer);

    unsigned int base_seed = (unsigned int)time(NULL);

    for (int i = 0; i < consumer_count; i++) {
        consumer_args[i].buffer = &buffer;
        consumer_args[i].id = i + 1;
        consumer_args[i].seed = base_seed + 100 + (unsigned int)i;
        consumer_args[i].consumed = 0;

        int rc = pthread_create(&consumers[i], NULL, consumer_main, &consumer_args[i]);
        if (rc != 0) {
            fprintf(stderr, "pthread_create(consumer) 실패: %s\n", strerror(rc));
            return EXIT_FAILURE;
        }
    }

    for (int i = 0; i < producer_count; i++) {
        producer_args[i].buffer = &buffer;
        producer_args[i].id = i + 1;
        producer_args[i].items_to_produce = items_per_producer;
        producer_args[i].seed = base_seed + (unsigned int)i;

        int rc = pthread_create(&producers[i], NULL, producer_main, &producer_args[i]);
        if (rc != 0) {
            fprintf(stderr, "pthread_create(producer) 실패: %s\n", strerror(rc));
            return EXIT_FAILURE;
        }
    }

    for (int i = 0; i < producer_count; i++) {
        pthread_join(producers[i], NULL);
    }
    for (int i = 0; i < consumer_count; i++) {
        pthread_join(consumers[i], NULL);
    }

    long long expected = (long long)producer_count * items_per_producer;
    long long consumed_sum = 0;
    for (int i = 0; i < consumer_count; i++) {
        consumed_sum += consumer_args[i].consumed;
    }

    printf("----------------------------------------------\n");
    printf("생산 항목 수 : %lld\n", buffer.produced);
    printf("소비 항목 수 : %lld (소비자별 합계 %lld)\n", buffer.consumed, consumed_sum);
    printf("남은 항목 수 : %d\n", buffer.count);
    printf("결과         : %s\n",
           (buffer.produced == expected && buffer.consumed == expected &&
            consumed_sum == expected && buffer.count == 0)
               ? "성공 (모든 항목을 생산하고 소비함)"
               : "실패");

    pthread_cond_destroy(&buffer.not_full);
    pthread_cond_destroy(&buffer.not_empty);
    pthread_mutex_destroy(&buffer.lock);

    return (buffer.produced == expected && buffer.consumed == expected &&
            consumed_sum == expected && buffer.count == 0)
               ? EXIT_SUCCESS
               : EXIT_FAILURE;
}
