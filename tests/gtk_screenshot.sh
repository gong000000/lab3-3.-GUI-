#!/usr/bin/env bash
# 8, 9번 GTK 프로그램을 Xvfb에서 실행해 스크린샷을 만든다.
set -u

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT/c"
mkdir -p "$ROOT/docs/screenshots"

DEMO_FILE=/tmp/lab3_editor_demo.c
cat >"$DEMO_FILE" <<'EOF'
#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>

#define THREADS 4

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static long total = 0;

void *worker(void *arg) {
    long id = (long)arg;
    long sum = 0;
    for (long i = id * 1000; i < (id + 1) * 1000; i++) {
        sum += i;
    }
    pthread_mutex_lock(&lock);
    total += sum;
    pthread_mutex_unlock(&lock);
    return NULL;
}

int main(void) {
    pthread_t threads[THREADS];
    for (long i = 0; i < THREADS; i++) {
        pthread_create(&threads[i], NULL, worker, (void *)i);
    }
    for (int i = 0; i < THREADS; i++) {
        pthread_join(threads[i], NULL);
    }
    printf("total = %ld\n", total);
    return 0;
}
EOF

echo "=== 08_gtk_basic ==="
CAPTURE_ACTION=greet xvfb-run -a -s "-screen 0 1280x900x24" \
    "$ROOT/tests/capture_window.sh" "./bin/08_gtk_basic" "Lab3 - GTK" \
    "$ROOT/docs/screenshots/08_gtk_basic.png"

echo "=== 09_gtk_editor ==="
xvfb-run -a -s "-screen 0 1280x900x24" \
    "$ROOT/tests/capture_window.sh" "./bin/09_gtk_editor" "GTK 편집기" \
    "$ROOT/docs/screenshots/09_gtk_editor.png" "$DEMO_FILE"

rm -f "$DEMO_FILE"
