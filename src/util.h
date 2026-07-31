#ifndef RESCUE_UTIL_H
#define RESCUE_UTIL_H

#include "main.h"

void ring_buffer_f_init(ring_buffer_f *rb);
void ring_buffer_f_push(ring_buffer_f *rb, float value);
float ring_buffer_f_avg(const ring_buffer_f *rb, int n);
int ring_buffer_f_count(const ring_buffer_f *rb);

void ring_buffer_u64_init(ring_buffer_u64 *rb);
void ring_buffer_u64_push(ring_buffer_u64 *rb, uint64_t value);
uint64_t ring_buffer_u64_avg(const ring_buffer_u64 *rb, int n);
int ring_buffer_u64_count(const ring_buffer_u64 *rb);

void event_queue_init(event_queue_t *q);
bool event_queue_push(event_queue_t *q, const event_t *e);
bool event_queue_pop(event_queue_t *q, event_t *e);

const char *action_level_name(action_level_t level);
const char *priority_tier_name(priority_tier_t tier);

#endif
