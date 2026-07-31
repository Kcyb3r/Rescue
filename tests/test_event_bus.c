#include "../src/main.h"
#include "../src/util.h"
#include <assert.h>

static void test_event_queue_push_pop(void) {
    event_queue_t q;
    event_queue_init(&q);

    event_t e1 = { .type = EVENT_METRIC_TICK, .target_pid = 0 };
    event_t e2 = { .type = EVENT_LEAK_SUSPECTED, .target_pid = 1234 };
    event_t e3 = { .type = EVENT_SHUTDOWN, .target_pid = 0 };

    assert(event_queue_push(&q, &e1) == true);
    assert(event_queue_push(&q, &e2) == true);
    assert(event_queue_push(&q, &e3) == true);
    assert(q.count == 3);

    event_t out;
    assert(event_queue_pop(&q, &out) == true);
    assert(out.type == EVENT_METRIC_TICK);
    assert(event_queue_pop(&q, &out) == true);
    assert(out.type == EVENT_LEAK_SUSPECTED);
    assert(out.target_pid == 1234);
    assert(event_queue_pop(&q, &out) == true);
    assert(out.type == EVENT_SHUTDOWN);
    assert(event_queue_pop(&q, &out) == false);

    printf("  PASS: push/pop basic\n");
}

static void test_event_queue_overflow(void) {
    event_queue_t q;
    event_queue_init(&q);

    event_t e = { .type = EVENT_METRIC_TICK };
    for (int i = 0; i < EVENT_QUEUE_SIZE; i++) {
        assert(event_queue_push(&q, &e) == true);
    }
    assert(event_queue_push(&q, &e) == false);
    assert(q.count == EVENT_QUEUE_SIZE);

    event_t out;
    event_queue_pop(&q, &out);
    assert(q.count == EVENT_QUEUE_SIZE - 1);
    assert(event_queue_push(&q, &e) == true);

    printf("  PASS: overflow handling\n");
}

static void test_ring_buffer_u64(void) {
    ring_buffer_u64 rb;
    ring_buffer_u64_init(&rb);

    for (uint64_t i = 0; i < 30; i++) {
        ring_buffer_u64_push(&rb, i * 1024);
    }
    assert(ring_buffer_u64_count(&rb) == 30);

    uint64_t avg = ring_buffer_u64_avg(&rb, 10);
    assert(avg > 0);

    printf("  PASS: u64 ring buffer\n");
}

int main(void) {
    printf("=== test_event_bus ===\n");
    test_event_queue_push_pop();
    test_event_queue_overflow();
    test_ring_buffer_u64();
    printf("=== All event bus tests passed ===\n");
    return 0;
}
