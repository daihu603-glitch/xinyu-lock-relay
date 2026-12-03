#include <stdio.h>
#include <string.h>

#include "../../main/src/cloud.c"

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: check failed: %s\n", __func__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static lock_record_t records[LOCK_LOG_CAPACITY];
static unsigned record_count;

bool lock_log_read(unsigned newest_index, lock_record_t *record)
{
    if (newest_index >= record_count) return false;
    *record = records[newest_index];
    return true;
}

static void reset_records(void)
{
    memset(records, 0, sizeof(records));
    record_count = 0;
}

static void add_record(uint32_t sequence, uint8_t method, uint8_t result)
{
    records[record_count++] = (lock_record_t){
        .sequence = sequence, .boot = 2, .seconds = sequence * 3,
        .method = method, .result = result, .epoch = 1704067200 + sequence,
    };
}

static int test_notification_filter(void)
{
    const uint8_t methods[] = {LOG_PIN, LOG_FINGER, LOG_FACE, LOG_CARD, LOG_REMOTE, LOG_LAN};
    for (size_t i = 0; i < sizeof(methods); ++i) {
        lock_record_t record = {.method = methods[i], .result = 1};
        CHECK(notifiable(&record));
        record.result = 0;
        CHECK(!notifiable(&record));
    }
    lock_record_t record = {.method = LOG_TAMPER, .result = 2};
    CHECK(notifiable(&record));
    record = (lock_record_t){.method = LOG_DOOR, .result = 2};
    CHECK(notifiable(&record));
    record.result = DOOR_OPEN_TOO_LONG;
    CHECK(notifiable(&record));
    record.result = 1;
    CHECK(!notifiable(&record));
    record = (lock_record_t){.method = LOG_ADMIN, .result = 1};
    CHECK(!notifiable(&record));
    record = (lock_record_t){.method = LOG_BLE, .result = 1};
    CHECK(!notifiable(&record));
    return 0;
}

static int test_empty_log(void)
{
    reset_records();
    lock_record_t result;
    CHECK(!notification_after(0, true, &result));
    CHECK(!notification_after(0, false, &result));
    return 0;
}

static int test_short_log_and_cursor(void)
{
    reset_records();
    add_record(3, LOG_TAMPER, 3);
    add_record(2, LOG_FACE, 0);
    add_record(1, LOG_FACE, 1);
    lock_record_t result;
    CHECK(notification_after(0, true, &result));
    CHECK(result.sequence == 3 && result.method == LOG_TAMPER);
    CHECK(notification_after(0, false, &result));
    CHECK(result.sequence == 1 && result.method == LOG_FACE);
    CHECK(notification_after(1, false, &result));
    CHECK(result.sequence == 3 && result.method == LOG_TAMPER);
    CHECK(!notification_after(3, false, &result));
    CHECK(!notification_after(99, false, &result));
    return 0;
}

static int test_full_log_and_middle_cursor(void)
{
    reset_records();
    for (unsigned sequence = LOCK_LOG_CAPACITY; sequence > 0; --sequence) {
        uint8_t result = sequence == 1 || sequence == 33 || sequence == 64 ? 1 : 0;
        add_record(sequence, LOG_FACE, result);
    }
    CHECK(record_count == LOCK_LOG_CAPACITY);
    lock_record_t result;
    CHECK(notification_after(0, true, &result) && result.sequence == 64);
    CHECK(notification_after(0, false, &result) && result.sequence == 1);
    CHECK(notification_after(1, false, &result) && result.sequence == 33);
    CHECK(notification_after(33, false, &result) && result.sequence == 64);
    CHECK(!notification_after(64, false, &result));
    return 0;
}

static int test_only_non_notifiable_records(void)
{
    reset_records();
    for (unsigned sequence = 10; sequence > 0; --sequence) add_record(sequence, LOG_ADMIN, 1);
    lock_record_t result;
    CHECK(!notification_after(0, true, &result));
    CHECK(!notification_after(0, false, &result));
    return 0;
}

int main(void)
{
    int (*tests[])(void) = {
        test_notification_filter, test_empty_log, test_short_log_and_cursor,
        test_full_log_and_middle_cursor, test_only_non_notifiable_records,
    };
    for (size_t i = 0; i < sizeof(tests) / sizeof(tests[0]); ++i) {
        if (tests[i]()) return 1;
    }
    printf("cloud_notifications: %zu tests passed\n", sizeof(tests) / sizeof(tests[0]));
    return 0;
}
