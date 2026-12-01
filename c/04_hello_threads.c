/*
 * 4번: 부모/자식 쓰레드 번갈아 출력
 *
 * 메인 쓰레드(부모)와 새로 만든 쓰레드(자식)가 1초마다 한 번씩
 * 번갈아 가며 "hello parent" / "hello child"를 출력한다.
 *
 * 동기화:
 *   - 이진 플래그 turn (0=부모 차례, 1=자식 차례)
 *   - 뮤텍스 1개와 조건변수 1개
 *   - turn이 바뀌면 pthread_cond_broadcast()로 상대 쓰레드를 깨운다.
 *
 * 사용법: ./bin/04_hello_threads [반복 횟수]
 *   예) ./bin/04_hello_threads 3
 */
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define TURN_PARENT 0
#define TURN_CHILD 1

typedef struct {
    pthread_mutex_t lock;
    pthread_cond_t cond;
    int turn;          /* 하나의 이진 플래그 */
    int rounds;        /* 각 쓰레드가 출력할 횟수 */
    double start_time;
} shared_state_t;

static double now_seconds(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == -1) {
        perror("clock_gettime");
        return 0.0;
    }
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1000000000.0;
}

static void sleep_one_second(void) {
    struct timespec request = {1, 0};
    while (nanosleep(&request, &request) == -1 && errno == EINTR) {
        /* 남은 시간만큼 다시 잔다. */
    }
}

/* 내 차례가 될 때까지 조건변수에서 기다린다. */
static void wait_for_turn(shared_state_t *state, int my_turn) {
    pthread_mutex_lock(&state->lock);
    while (state->turn != my_turn) {
        pthread_cond_wait(&state->cond, &state->lock);
    }
    pthread_mutex_unlock(&state->lock);
}

/* 상대방에게 차례를 넘기고 기다리는 쓰레드를 깨운다. */
static void hand_over_turn(shared_state_t *state, int next_turn) {
    pthread_mutex_lock(&state->lock);
    state->turn = next_turn;
    pthread_cond_broadcast(&state->cond);
    pthread_mutex_unlock(&state->lock);
}

static void print_message(shared_state_t *state, const char *who) {
    printf("[%6.2f초] hello %s\n", now_seconds() - state->start_time, who);
    fflush(stdout);
}

static void *child_main(void *arg) {
    shared_state_t *state = arg;

    for (int i = 0; i < state->rounds; i++) {
        wait_for_turn(state, TURN_CHILD);
        sleep_one_second();
        print_message(state, "child");
        hand_over_turn(state, TURN_PARENT);
    }

    return NULL;
}

int main(int argc, char *argv[]) {
    int rounds = 5;

    if (argc > 2) {
        fprintf(stderr, "사용법: %s [반복 횟수]\n", argv[0]);
        return EXIT_FAILURE;
    }
    if (argc == 2) {
        char *end = NULL;
        errno = 0;
        long parsed = strtol(argv[1], &end, 10);
        if (errno != 0 || end == argv[1] || *end != '\0' || parsed < 1 || parsed > 1000) {
            fprintf(stderr, "반복 횟수는 1~1000 사이의 정수여야 합니다.\n");
            return EXIT_FAILURE;
        }
        rounds = (int)parsed;
    }

    setvbuf(stdout, NULL, _IOLBF, 0);

    shared_state_t state;
    state.turn = TURN_PARENT;
    state.rounds = rounds;
    state.start_time = 0.0;
    pthread_mutex_init(&state.lock, NULL);
    pthread_cond_init(&state.cond, NULL);

    state.start_time = now_seconds();
    printf("부모/자식 쓰레드가 1초마다 번갈아 출력합니다. (각 %d회)\n", rounds);

    pthread_t child;
    int rc = pthread_create(&child, NULL, child_main, &state);
    if (rc != 0) {
        fprintf(stderr, "pthread_create 실패: %s\n", strerror(rc));
        return EXIT_FAILURE;
    }

    /* 메인 쓰레드가 부모 역할을 한다. */
    for (int i = 0; i < rounds; i++) {
        wait_for_turn(&state, TURN_PARENT);
        sleep_one_second();
        print_message(&state, "parent");
        hand_over_turn(&state, TURN_CHILD);
    }

    pthread_join(child, NULL);

    printf("총 %d회씩 번갈아 출력하고 종료합니다.\n", rounds);

    pthread_cond_destroy(&state.cond);
    pthread_mutex_destroy(&state.lock);
    return EXIT_SUCCESS;
}
