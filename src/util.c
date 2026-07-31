#include "util.h"

void ring_buffer_f_init(ring_buffer_f *rb) {
    rb->head = 0;
    rb->count = 0;
    memset(rb->samples, 0, sizeof(rb->samples));
}

void ring_buffer_f_push(ring_buffer_f *rb, float value) {
    rb->samples[rb->head] = value;
    rb->head = (rb->head + 1) % WINDOW_SIZE;
    if (rb->count < WINDOW_SIZE) rb->count++;
}

float ring_buffer_f_avg(const ring_buffer_f *rb, int n) {
    if (n > rb->count) n = rb->count;
    if (n == 0) return 0.0f;
    float sum = 0.0f;
    int idx = (rb->head - n + WINDOW_SIZE) % WINDOW_SIZE;
    for (int i = 0; i < n; i++) {
        sum += rb->samples[idx];
        idx = (idx + 1) % WINDOW_SIZE;
    }
    return sum / n;
}

int ring_buffer_f_count(const ring_buffer_f *rb) {
    return rb->count;
}

void ring_buffer_u64_init(ring_buffer_u64 *rb) {
    rb->head = 0;
    rb->count = 0;
    memset(rb->samples, 0, sizeof(rb->samples));
}

void ring_buffer_u64_push(ring_buffer_u64 *rb, uint64_t value) {
    rb->samples[rb->head] = value;
    rb->head = (rb->head + 1) % WINDOW_SIZE;
    if (rb->count < WINDOW_SIZE) rb->count++;
}

uint64_t ring_buffer_u64_avg(const ring_buffer_u64 *rb, int n) {
    if (n > rb->count) n = rb->count;
    if (n == 0) return 0;
    uint64_t sum = 0;
    int idx = (rb->head - n + WINDOW_SIZE) % WINDOW_SIZE;
    for (int i = 0; i < n; i++) {
        sum += rb->samples[idx];
        idx = (idx + 1) % WINDOW_SIZE;
    }
    return sum / n;
}

int ring_buffer_u64_count(const ring_buffer_u64 *rb) {
    return rb->count;
}

void event_queue_init(event_queue_t *q) {
    q->head = 0;
    q->tail = 0;
    q->count = 0;
    pthread_mutex_init(&q->mutex, NULL);
}

bool event_queue_push(event_queue_t *q, const event_t *e) {
    pthread_mutex_lock(&q->mutex);
    if (q->count >= EVENT_QUEUE_SIZE) {
        pthread_mutex_unlock(&q->mutex);
        return false;
    }
    q->events[q->tail] = *e;
    q->tail = (q->tail + 1) % EVENT_QUEUE_SIZE;
    q->count++;
    pthread_mutex_unlock(&q->mutex);
    return true;
}

bool event_queue_pop(event_queue_t *q, event_t *e) {
    pthread_mutex_lock(&q->mutex);
    if (q->count == 0) {
        pthread_mutex_unlock(&q->mutex);
        return false;
    }
    *e = q->events[q->head];
    q->head = (q->head + 1) % EVENT_QUEUE_SIZE;
    q->count--;
    pthread_mutex_unlock(&q->mutex);
    return true;
}

const char *action_level_name(action_level_t level) {
    switch (level) {
        case ACTION_NONE:         return "none";
        case ACTION_NOTIFY:       return "notify";
        case ACTION_SUSPEND:      return "suspend";
        case ACTION_CLOSE:        return "close";
        case ACTION_CONFIRM_KILL: return "confirm_kill";
    }
    return "unknown";
}

const char *priority_tier_name(priority_tier_t tier) {
    switch (tier) {
        case PRIORITY_NEVER_CLOSE: return "never_close";
        case PRIORITY_MIDDLE:      return "middle";
        case PRIORITY_CLOSE_FIRST: return "close_first";
        case PRIORITY_CLOSE_WILD:  return "close_wild";
    }
    return "unknown";
}
