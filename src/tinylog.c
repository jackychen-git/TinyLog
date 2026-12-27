#include "tinylog.h"

#include <stdarg.h>
#include <stdio.h>

#if TINYLOG_ENABLE_FREERTOS
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"

#if configSUPPORT_STATIC_ALLOCATION != 1
#error "TinyLog requires configSUPPORT_STATIC_ALLOCATION=1"
#endif
#if (TINYLOG_TASK_STACK_DEPTH) < 1
#error "TINYLOG_TASK_STACK_DEPTH must be positive"
#endif
#endif

static tinylog_clock_t uptime_ms;
static tinylog_output_t output_fn;
static void *output_context;
static tinylog_status_t last_status;

void tinylog_set_output(tinylog_output_t output, void *context)
{
    output_fn = output;
    output_context = output != NULL ? context : NULL;
}

static void tinylog_set_status(tinylog_status_t status)
{
#if TINYLOG_ENABLE_FREERTOS
    taskENTER_CRITICAL();
#endif
    last_status = status;
#if TINYLOG_ENABLE_FREERTOS
    taskEXIT_CRITICAL();
#endif
}

tinylog_status_t tinylog_last_status(void)
{
#if TINYLOG_ENABLE_FREERTOS
    taskENTER_CRITICAL();
    tinylog_status_t status = last_status;
    taskEXIT_CRITICAL();
    return status;
#else
    return last_status;
#endif
}

static size_t tinylog_send(const char *data, size_t length)
{
    if (output_fn != NULL) {
        return output_fn(data, length, output_context);
    }
#if TINYLOG_ENABLE_STDOUT
    return fwrite(data, 1, length, stdout);
#else
    return 0;
#endif
}

#if TINYLOG_ENABLE_ASYNC || TINYLOG_ENABLE_FREERTOS
typedef struct {
    char data[TINYLOG_BUFFER_SIZE];
    size_t length;
} tinylog_record_t;

static uint32_t dropped;
static uint32_t output_errors;

#if TINYLOG_ENABLE_FREERTOS
static QueueHandle_t log_queue;
static StaticQueue_t queue_control;
static uint8_t queue_storage[(TINYLOG_QUEUE_DEPTH) * sizeof(tinylog_record_t)];
static StaticTask_t task_control;
static StackType_t task_stack[TINYLOG_TASK_STACK_DEPTH];

static void tinylog_output_task(void *context)
{
    QueueHandle_t queue = context;
    tinylog_record_t record;

    for (;;) {
        if (xQueueReceive(queue, &record, portMAX_DELAY) == pdPASS &&
            tinylog_send(record.data, record.length) != record.length) {
            taskENTER_CRITICAL();
            ++output_errors;
            taskEXIT_CRITICAL();
        }
    }
}

int tinylog_freertos_start(void)
{
    if (log_queue != NULL) {
        return 1;
    }
    if ((UBaseType_t)(TINYLOG_TASK_PRIORITY) >= configMAX_PRIORITIES) {
        return 0;
    }
    QueueHandle_t queue = xQueueCreateStatic(TINYLOG_QUEUE_DEPTH, sizeof(tinylog_record_t),
                                             queue_storage, &queue_control);
    if (queue == NULL ||
        xTaskCreateStatic(tinylog_output_task, "TinyLog", TINYLOG_TASK_STACK_DEPTH,
                          queue, TINYLOG_TASK_PRIORITY, task_stack, &task_control) == NULL) {
        return 0;
    }
    log_queue = queue;
    return 1;
}

size_t tinylog_pending(void)
{
    return log_queue != NULL ? uxQueueMessagesWaiting(log_queue) : 0;
}
#else
static tinylog_record_t queue[TINYLOG_QUEUE_DEPTH];
static size_t read_index;
static size_t write_index;
static size_t pending;

size_t tinylog_process(size_t budget)
{
    size_t processed = 0;

    while (processed < budget && pending != 0) {
        const tinylog_record_t *record = &queue[read_index];
        if (tinylog_send(record->data, record->length) != record->length) {
            /* A partial write cannot be retried safely as a complete line. */
            ++output_errors;
        }
        read_index = (read_index + 1) % (TINYLOG_QUEUE_DEPTH);
        --pending;
        ++processed;
    }
    return processed;
}

size_t tinylog_pending(void)
{
    return pending;
}
#endif

static uint32_t tinylog_counter(const uint32_t *counter)
{
#if TINYLOG_ENABLE_FREERTOS
    taskENTER_CRITICAL();
    uint32_t value = *counter;
    taskEXIT_CRITICAL();
    return value;
#else
    return *counter;
#endif
}

uint32_t tinylog_dropped(void)
{
    return tinylog_counter(&dropped);
}

uint32_t tinylog_output_errors(void)
{
    return tinylog_counter(&output_errors);
}
#endif

void tinylog_set_clock(tinylog_clock_t clock_ms)
{
    uptime_ms = clock_ms;
}

static const char *tinylog_basename(const char *path)
{
    const char *name = path;

    for (; *path != '\0'; ++path) {
        if (*path == '/' || *path == '\\') {
            name = path + 1;
        }
    }
    return name;
}

#if TINYLOG_ENABLE_COLOR
#define TINYLOG_LABEL(color, text) "\x1b[" color "m" text "\x1b[0m"
#else
#define TINYLOG_LABEL(color, text) text
#endif

static const char *tinylog_level_label(tinylog_level_t level)
{
    switch (level) {
    case TINYLOG_LEVEL_DEBUG: return TINYLOG_LABEL("36", "[DEBUG]");
    case TINYLOG_LEVEL_INFO:  return TINYLOG_LABEL("32", "[INFO ]");
    case TINYLOG_LEVEL_WARN:  return TINYLOG_LABEL("33", "[WARN ]");
    case TINYLOG_LEVEL_ERROR: return TINYLOG_LABEL("31", "[ERROR]");
    default:                 return "[UNKWN]";
    }
}

static tinylog_status_t tinylog_vwrite(tinylog_level_t level, const char *module_label,
                                       const char *file, unsigned long line,
                                       const char *format, va_list args)
{
#if TINYLOG_ENABLE_FREERTOS
    if (log_queue == NULL) {
        return TINYLOG_NOT_STARTED;
    }
    /* Each producer owns its record until the kernel copies it by value. */
    tinylog_record_t item = {0};
    char *record = item.data;
#elif TINYLOG_ENABLE_ASYNC
    if (pending == (TINYLOG_QUEUE_DEPTH)) {
        ++dropped;
        return TINYLOG_QUEUE_FULL;
    }
    /* Format into the free slot; publish it only after formatting succeeds. */
    char *record = queue[write_index].data;
#else
    char record[TINYLOG_BUFFER_SIZE];
#endif
    const size_t capacity = (TINYLOG_BUFFER_SIZE) - 1; /* Reserve the newline. */
    size_t used;
    int count;
    tinylog_status_t status = TINYLOG_OK;

    if (file != NULL) {
        uint32_t now = uptime_ms != NULL ? uptime_ms() : 0;
        count = snprintf(record, capacity, "[%08lu]%s%s[%s:%lu] ", (unsigned long)now,
                         tinylog_level_label(level), module_label, tinylog_basename(file), line);
    } else {
        count = snprintf(record, capacity, "%s ", tinylog_level_label(level));
    }
    if (count < 0) {
        return TINYLOG_FORMAT_ERROR;
    }
    /* Both formatters report the required length, even on truncation. */
    used = 0;
    if ((unsigned)count < capacity) {
        used = (size_t)count;
        count = vsnprintf(record + used, capacity - used, format, args);
        if (count < 0) {
            return TINYLOG_FORMAT_ERROR;
        }
    }
    if ((unsigned)count >= capacity - used) {
        used = capacity - 1;
        status = TINYLOG_TRUNCATED;
    } else {
        used += (size_t)count;
    }
    record[used++] = '\n';
    record[used] = '\0';
#if TINYLOG_ENABLE_FREERTOS
    item.length = used;
    if (xQueueSend(log_queue, &item, 0) != pdPASS) {
        taskENTER_CRITICAL();
        ++dropped;
        taskEXIT_CRITICAL();
        return TINYLOG_QUEUE_FULL;
    }
    return status;
#elif TINYLOG_ENABLE_ASYNC
    queue[write_index].length = used;
    write_index = (write_index + 1) % (TINYLOG_QUEUE_DEPTH);
    ++pending;
    return status;
#else
    return tinylog_send(record, used) == used ? status : TINYLOG_OUTPUT_ERROR;
#endif
}

void tinylog_write_at(tinylog_level_t level, const char *file, unsigned long line,
                      const char *format, ...)
{
    va_list args;

    va_start(args, format);
    tinylog_set_status(tinylog_vwrite(level, "", file, line, format, args));
    va_end(args);
}

void tinylog_write_module_at(tinylog_level_t level, const char *module_label,
                             const char *file, unsigned long line, const char *format, ...)
{
    va_list args;

    va_start(args, format);
    tinylog_set_status(tinylog_vwrite(level, module_label != NULL ? module_label : "",
                                      file, line, format, args));
    va_end(args);
}

void tinylog_write(tinylog_level_t level, const char *format, ...)
{
    va_list args;

    va_start(args, format);
    tinylog_set_status(tinylog_vwrite(level, "", NULL, 0, format, args));
    va_end(args);
}
