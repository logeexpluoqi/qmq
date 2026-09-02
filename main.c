#include <stdbool.h>
#include <threads.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "qmq.h"

QMQ_CREATE(numbers, uint32_t, 4)

typedef struct {
    uint32_t id;
    int temperature;
    char name[16];
} SensorMessage;

QMQ_CREATE(sensor_messages, SensorMessage, 4)

static mtx_t async_mutex;

static void async_lock(bool lock)
{
    if(lock) {
        mtx_lock(&async_mutex);
    } else {
        mtx_unlock(&async_mutex);
    }
}

static void runtime_queue_example(void)
{
    int storage[3];
    int value;
    Qmq queue;

    if(qmq_init(&queue, storage, sizeof(storage), sizeof(storage[0]), 3, NULL) != 0) {
        return;
    }

    qmq_push(&queue, &(int){10});
    qmq_push(&queue, &(int){20});
    qmq_push_cover(&queue, &(int){30});
    qmq_push_cover(&queue, &(int){40});

    printf("运行时队列：当前有 %zu 条消息\n", qmq_count(&queue));
    while(qmq_pop(&queue, &value) == 0) {
        printf("  pop: %d\n", value);
    }
}

static void typed_queue_example(void)
{
    uint32_t value;

    qmq_numbers_init(NULL);
    qmq_numbers_push(100);
    qmq_numbers_push(200);

    printf("类型队列：当前有 %zu 条消息\n", qmq_numbers_count());
    while(qmq_numbers_pop(&value) == 0) {
        printf("  pop: %u\n", (unsigned)value);
    }
}

static void struct_queue_example(void)
{
    SensorMessage input = {1, 25, "温度传感器"};
    SensorMessage output;

    qmq_sensor_messages_init(NULL);
    qmq_sensor_messages_push(input);

    if(qmq_sensor_messages_pop(&output) == 0) {
        printf("结构体队列：id=%u, temperature=%d, name=%s\n",
               (unsigned)output.id, output.temperature, output.name);
    }
}

typedef struct {
    Qmq *queue;
    int message_count;
    volatile bool stop;
} AsyncContext;

static int async_producer(void *arg)
{
    AsyncContext *context = arg;

    for(int index = 0; index < context->message_count && !context->stop; index++) {
        uint32_t message = (uint32_t)(index + 1);

        while(!context->stop && qmq_push(context->queue, &message) != 0) {
            thrd_yield();
        }
        if(!context->stop) {
            printf("异步生产者：发送消息 %u\n", (unsigned)message);
        }
    }
    return 0;
}

static int async_consumer(void *arg)
{
    AsyncContext *context = arg;
    int received = 0;

    while(received < context->message_count && !context->stop) {
        uint32_t message;

        if(qmq_pop(context->queue, &message) == 0) {
            printf("异步消费者：收到消息 %u\n", (unsigned)message);
            received++;
        } else {
            thrd_yield();
        }
    }
    return 0;
}

static void async_queue_example(void)
{
    uint32_t storage[4];
    Qmq queue;
    AsyncContext context = {&queue, 8, false};
    thrd_t producer;
    thrd_t consumer;

    if(mtx_init(&async_mutex, mtx_plain) != thrd_success ||
       qmq_init(&queue, storage, sizeof(storage), sizeof(storage[0]), 4, async_lock) != 0) {
        return;
    }

    if(thrd_create(&producer, async_producer, &context) != thrd_success) {
        mtx_destroy(&async_mutex);
        return;
    }
    if(thrd_create(&consumer, async_consumer, &context) == thrd_success) {
        thrd_join(producer, NULL);
        thrd_join(consumer, NULL);
    } else {
        context.stop = true;
        thrd_join(producer, NULL);
    }
    mtx_destroy(&async_mutex);
}

int main(void)
{
    runtime_queue_example();
    typed_queue_example();
    struct_queue_example();
    async_queue_example();
    return 0;
}