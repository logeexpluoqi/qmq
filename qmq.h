/**
 * Author: luoqi
 * Created Date: 2026-09-01 18:22:59
 * Last Modified: 2026-09-02 17:49:30
 * Modified By: luoqi at <**@****>
 * Copyright (c) 2026 <*****>
 * Description:
 * Tiny, type-safe FIFO ring-buffer queue for embedded systems.
 * Two usage models are provided:
 *
 *  1. Runtime API  — operates on a @ref Qmq instance backed by a caller
 *     supplied byte buffer and a per-element size (memcpy based). Suitable
 *     for heterogeneous payloads or when the element size is only known at
 *     runtime.
 *
 *  2. Typed macro API — @ref QMQ_CREATE generates a lightweight typed struct
 *     plus `static inline` accessors that wrap the runtime layer above for a
 *     fixed element type and a compile-time depth. It gives compile-time type
 *     checking and "plain struct" ergonomics, while reusing the very same
 *     generic ring-buffer implementation (single source of truth for the
 *     queue logic).
 *
 * Both models share the same semantics: FIFO semantics, optional locking
 * (a single shared lock is passed as a callback), and a full/empty policy
 * where push into a full queue or pop from an empty queue fails without
 * blocking.
 *
 * Thread-safety note: intended for a single-producer / single-consumer
 * (SPSC) pattern. `head`, `tail` and `count` are declared `volatile` to let
 * each side observe the other's progress. If you diverge from SPSC, provide
 * a proper lock and ensure it is re-entrant across the push/pop critical
 * sections.
 *
 * Copyright (c) 2026 <*****>
 */

#ifndef _QMQ_H_
#define _QMQ_H_
#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

/**
 * @brief Qmq is a generic runtime queue.
 *
 * The storage is a byte buffer supplied by the caller at init time. All
 * operations copy `elems` bytes per element.
 */
typedef struct {
    void *buf;               //< storage, caller supplied
    size_t elems;            //< element size in bytes
    size_t depth;            //< maximum number of elements
    volatile size_t count;   //< number of buffered elements
    volatile size_t head;    //< next element to pop
    volatile size_t tail;    //< next free slot to push
    void (*lock)(bool lock); //< optional lock callback, may be NULL
} Qmq;

/**
 * @brief Initializes a Qmq instance.
 * @param mq    Pointer to the Qmq instance.
 * @param buf   Storage buffer. Must not be NULL and must be at least
 *              `elems * depth` bytes.
 * @param bufsz Size of `buf` in bytes (used only for validation).
 * @param elems Element size in bytes, must be > 0.
 * @param depth Queue depth (max element count), must be > 0.
 * @param lock  Optional lock callback; pass NULL to disable locking.
 * @return 0 on success, -1 on invalid arguments.
 */
int qmq_init(Qmq *mq, void *buf, size_t bufsz, size_t elems, size_t depth, void (*lock)(bool));

/**
 * @brief Pushes one element into the queue.
 * @param mq   Pointer to the Qmq instance.
 * @param elem Pointer to the element to copy in; must point to `elems` bytes.
 * @return 0 on success, -1 if the queue is full or arguments are invalid.
 * @note On a full queue the return is -1 and the lock is correctly released.
 */
int qmq_push(Qmq *mq, const void *elem);

/**
 * @brief Pushes one element into the queue, even if the queue is full.
 * @param mq   Pointer to the Qmq instance.
 * @param elem Pointer to the element to copy in; must point to `elems` bytes.
 * @return 0 on success, -1 if arguments are invalid.
 * @note On a full queue the return is -1 and the lock is correctly released.
 */
int qmq_push_cover(Qmq *mq, const void *elem);

/**
 * @brief Pops one element out of the queue.
 * @param mq   Pointer to the Qmq instance.
 * @param elem Pointer to a buffer that receives the element (`elems` bytes).
 * @return 0 on success, -1 if the queue is empty or arguments are invalid.
 * @note On an empty queue the return is -1 and the lock is correctly released.
 */
int qmq_pop(Qmq *mq, void *elem);

/**
 * @brief Returns the current number of buffered elements.
 * @param mq Pointer to the Qmq instance.
 * @return The current element count.
 */
size_t qmq_count(const Qmq *mq);

/**
 * @brief QMQ_CREATE declares a global, typed FIFO ring-buffer queue named
 *        `name`, built on top of the generic runtime queue (@ref Qmq).
 *
 * Each QMQ_CREATE creates a single global queue instance: a file-scope
 * storage array `qmq_<name>_buf_[depth]` plus a handle `qmq_<name>_mq_`,
 * together with `static inline` typed accessors that operate on that global
 * instance. No external buffer or per-instance struct is needed.
 *
 * For `QMQ_CREATE(qrow, uint32_t, 16)` the following are produced:
 *
 *  - Global storage: `static uint32_t qmq_qrow_buf_[16];` / `static Qmq qmq_qrow_mq_;`
 *  - `qrow_qmq_init(lock)`   — initialize; pass NULL to disable locking.
 *  - `qrow_qmq_push(&v)`     — enqueue, expects `uint32_t *`.
 *  - `qrow_qmq_pop(&out)`    — dequeue, writes `uint32_t`.
 *  - `qrow_qmq_count()`      — number of buffered elements.
 *  - `qrow_qmq_full()`       — true if full.
 *  - `qrow_qmq_empty()`      — true if empty.
 *
 * Naming rule: accessors are `name_qmq_init/push/pop/count/...`; storage is
 * `qmq_<name>_buf_` / `qmq_<name>_mq_`.
 *
 * Because the objects are `static` at file scope, every translation unit that
 * invokes QMQ_CREATE owns an independent queue. Type checking is enforced by
 * the typed parameter lists; element size and buffer size are derived from
 * `type` and `depth`.
 *
 * @param name  Queue name (used as a C identifier prefix).
 * @param type  Element C type.
 * @param depth Queue capacity; must be a compile-time constant > 0.
 */

#ifndef QMQ_CREATE
#define QMQ_CREATE(name, type, depth)                                                                        \
    static type qmq_##name##_buf_[(depth)];                                                                  \
    static Qmq qmq_##name##_;                                                                                \
                                                                                                             \
    static inline void qmq_##name##_init(void (*lock)(bool))                                                 \
    {                                                                                                        \
        qmq_init(&qmq_##name##_, qmq_##name##_buf_, sizeof(qmq_##name##_buf_), sizeof(type), (depth), lock); \
    }                                                                                                        \
                                                                                                             \
    static inline int qmq_##name##_push(const type elem)                                                     \
    {                                                                                                        \
        return qmq_push(&qmq_##name##_, &elem);                                                              \
    }                                                                                                        \
                                                                                                             \
    static inline int qmq_##name##_push_cover(const type elem)                                               \
    {                                                                                                        \
        return qmq_push_cover(&qmq_##name##_, &elem);                                                        \
    }                                                                                                        \
                                                                                                             \
    static inline int qmq_##name##_pop(type *elem)                                                           \
    {                                                                                                        \
        return qmq_pop(&qmq_##name##_, elem);                                                                \
    }                                                                                                        \
                                                                                                             \
    static inline size_t qmq_##name##_count(void)                                                            \
    {                                                                                                        \
        return qmq_count(&qmq_##name##_);                                                                    \
    }                                                                                                        \
                                                                                                             \
    static inline int qmq_##name##_full(void)                                                                \
    {                                                                                                        \
        return qmq_##name##_count() >= (depth);                                                              \
    }                                                                                                        \
                                                                                                             \
    static inline int qmq_##name##_empty(void)                                                               \
    {                                                                                                        \
        return qmq_##name##_count() == 0;                                                                    \
    }
#else
#error "QMQ_CREATE already defined"
#endif

#ifdef __cplusplus
}
#endif
#endif
