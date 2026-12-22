/**
 * Author: luoqi
 * Created Date: 2026-09-01 18:22:51
 * Last Modified: 2026-11-20 23:38:37
 * Modified By: luoqi at <**@****>
 * Copyright (c) 2026 <*****>
 * Description:
 */

#include <string.h>
#include "qmq.h"

static inline void *slot_(const Qmq *mq, size_t idx)
{
    return (uint8_t *)mq->buf + idx * mq->elems;
}

static inline size_t next_idx_(const Qmq *mq, size_t idx)
{
    size_t depth = mq->depth;
    if((depth & (depth - 1)) == 0) {
        return (idx + 1) & (depth - 1);
    }
    return (idx + 1) % depth;
}

static inline void lock_(const Qmq *mq)
{
    if(mq->lock) {
        mq->lock(true);
    }
}

static inline void unlock_(const Qmq *mq)
{
    if(mq->lock) {
        mq->lock(false);
    }
}

int qmq_init(Qmq *mq, void *buf, size_t bufsz, size_t elems, size_t depth, void (*lock)(bool))
{
    if(!mq || !buf || elems == 0 || depth == 0 || depth > (SIZE_MAX / elems) || bufsz < elems * depth) {
        return -1;
    }
    mq->buf = buf;
    mq->elems = elems;
    mq->depth = depth;
    mq->count = 0;
    mq->head = 0;
    mq->tail = 0;
    mq->lock = lock;
    return 0;
}

int qmq_push(Qmq *mq, const void *elem)
{
    if(!mq || !elem) {
        return -1;
    }
    lock_(mq);
    if(mq->count >= mq->depth) {
        unlock_(mq);
        return -1;
    }
    memcpy(slot_(mq, mq->tail), elem, mq->elems);
    mq->tail = next_idx_(mq, mq->tail);
    mq->count++;
    unlock_(mq);
    return 0;
}

int qmq_push_cover(Qmq *mq, const void *elem)
{
    if(!mq || !elem) {
        return -1;
    }
    lock_(mq);
    memcpy(slot_(mq, mq->tail), elem, mq->elems);
    mq->tail = next_idx_(mq, mq->tail);
    if((mq->count < mq->depth)) {
        mq->count++;
    } else {
        mq->head = next_idx_(mq, mq->head);
    }
    unlock_(mq);
    return 0;
}

int qmq_pop(Qmq *mq, void *elem)
{
    if(!mq || !elem) {
        return -1;
    }
    lock_(mq);
    if(mq->count == 0) {
        unlock_(mq);
        return -1;
    }
    memcpy(elem, slot_(mq, mq->head), mq->elems);
    mq->head = next_idx_(mq, mq->head);
    mq->count--;
    unlock_(mq);
    return 0;
}

size_t qmq_count(const Qmq *mq)
{
    if(!mq) {
        return 0;
    }
    return mq->count;
}
