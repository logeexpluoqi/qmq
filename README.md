# qmq

`qmq` 是一个轻量、无动态内存分配的 C 语言 FIFO 环形消息队列，适合
嵌入式系统中的消息异步处理。队列存储由调用方提供，库只负责管理读写位置
并复制消息内容。

## 特性

- 不使用堆内存，适合资源受限的嵌入式环境
- 支持运行时指定消息大小和队列深度
- 通过 `QMQ_CREATE` 提供编译期类型安全的队列接口
- 支持普通入队和覆盖入队
- 支持可选的锁回调
- 队列满或空时立即返回，不阻塞调用方

## 文件说明

- `qmq.h`：数据结构、函数声明和类型安全宏
- `qmq.c`：队列实现
- `main.c`：运行时接口、复杂结构体和异步生产消费示例

## 编译和运行

库本身不依赖第三方库；`qmq.c` 和 `qmq.h` 可作为 C99 代码使用。由于 `main.c`
还使用了 C11 线程 API 演示异步执行，在支持 `<threads.h>` 的环境中请使用 C11
并链接线程库：

```sh
cc -std=c11 -Wall -Wextra -Werror qmq.c main.c -pthread -o qmq_demo
./qmq_demo
```

如果目标平台没有 C11 线程实现，可以只移植或参考其中的结构体队列示例，
并将异步部分替换为平台自己的任务、信号量或消息通知机制。

## 运行时接口

先准备一段存储空间，然后调用 `qmq_init`：

```c
int storage[8];
Qmq queue;

qmq_init(&queue, storage, sizeof(storage), sizeof(storage[0]), 8, NULL);
```

最后一个参数是可选的锁回调。入队、出队期间，库会调用 `lock(true)` 加锁，
操作完成后调用 `lock(false)` 解锁；不需要加锁时传入 `NULL`。

常用操作如下：

```c
int value = 42;
int output;

qmq_push(&queue, &value);       /* 队列满时返回 -1 */
qmq_pop(&queue, &output);       /* 队列空时返回 -1 */
qmq_push_cover(&queue, &value); /* 满时覆盖最旧消息 */
qmq_count(&queue);              /* 获取当前消息数量 */
```

参数有效且操作成功时返回 `0`；参数无效时返回 `-1`。普通的
`qmq_push` 在队列满时返回 `-1`，`qmq_pop` 在队列空时返回 `-1`。
`qmq_push_cover` 在队列未满时正常入队；队列已满时写入新消息并丢弃最旧消息。

## 复杂结构体消息

队列按 `elems` 字节复制消息，因此 `elem` 可以是包含多个字段的结构体，
也可以是结构体数组中的单个元素。例如：

```c
typedef struct {
	uint32_t id;
	int temperature;
	char name[16];
} SensorMessage;

QMQ_CREATE(sensor_messages, SensorMessage, 8)

SensorMessage message = {1, 25, "temperature"};
SensorMessage output;

qmq_sensor_messages_init(NULL);
qmq_sensor_messages_push(message);
qmq_sensor_messages_pop(&output);
```

结构体会被整体复制，字符串指针等指针字段只会复制指针本身，不会复制指针
指向的内容。需要传递变长数据时，应把数据直接放在结构体的数组字段中，或由
调用方负责管理其生命周期。

## 异步生产和消费

`qmq_push`、`qmq_pop` 本身不会等待：队列满时入队失败，队列空时出队失败。
异步任务通常由应用层循环调用这两个接口，并在失败时使用任务让出、延时、
信号量或事件通知。例如 `main.c` 中的异步示例包含一个生产者和一个消费者：

1. 生产者生成 `1` 到 `8` 的消息，队列满时让出线程后重试。
2. 消费者在队列空时让出线程，收到消息后继续处理。
3. 两个线程共享同一个 `Qmq`，并通过 `async_lock` 回调保护入队和出队临界区。

核心初始化形式如下：

```c
Qmq queue;
uint32_t storage[4];

qmq_init(&queue, storage, sizeof(storage), sizeof(storage[0]), 4, async_lock);
```

锁回调的具体实现属于应用层。示例使用 C11 的 `mtx_t`，嵌入式项目应替换为
平台提供的临界区、互斥锁或其他同步原语。单生产者/单消费者且硬件保证访问
安全时，也可以不使用锁；多个生产者或多个消费者必须提供能够覆盖整个操作
临界区的正确同步机制。

## 类型安全接口

`QMQ_CREATE` 会在当前源文件中创建一个固定类型和固定容量的队列：

```c
QMQ_CREATE(events, uint32_t, 16)

int main(void)
{
	uint32_t event;

	qmq_events_init(NULL);
	qmq_events_push(123);
	qmq_events_pop(&event);

	return 0;
}
```

对于 `QMQ_CREATE(events, uint32_t, 16)`，生成的接口包括：

- `qmq_events_init(lock)`：初始化队列
- `qmq_events_push(value)`：普通入队
- `qmq_events_push_cover(value)`：覆盖入队
- `qmq_events_pop(&value)`：出队
- `qmq_events_count()`：获取消息数量
- `qmq_events_full()` / `qmq_events_empty()`：查询队列状态

每次调用 `QMQ_CREATE` 都会创建当前源文件私有的队列对象，因此不同源文件中
可以使用相同的队列名称而互不影响。

## 并发使用注意事项

队列适合单生产者、单消费者（SPSC）场景。`head`、`tail` 和 `count` 使用了
`volatile`，用于让两端观察彼此的进度。若存在多个生产者或多个消费者，请提供
能覆盖整个入队/出队临界区的可重入锁回调，并确保锁的实现满足目标平台的并发要求。

库不会等待空间或消息可用，调用方应根据返回值决定重试、丢弃或执行其他处理。
