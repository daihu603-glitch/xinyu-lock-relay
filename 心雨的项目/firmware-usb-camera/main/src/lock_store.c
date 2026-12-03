#include "lock_store.h"
#include <ctype.h>
#include <string.h>
#include <time.h>
#include <sys/time.h>
#include "freertos/FreeRTOS.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "sdkconfig.h"

#define MAX_CARDS LOCK_CARD_CAPACITY
#define LOG_CAPACITY LOCK_LOG_CAPACITY
#define LOG_VERSION 2
#define LEGACY_LOG_CAPACITY 32
#define STORE_VERSION 1

typedef struct {
    uint32_t version;
    char pin[LOCK_PIN_SIZE];
    char cards[MAX_CARDS][LOCK_UID_SIZE];
    uint8_t failures[2];
    uint32_t face_ids[MAX_CARDS];
} lock_settings_t;

typedef struct {
    uint32_t version;
    uint32_t boot;
    uint32_t sequence;
    uint8_t next;
    uint8_t count;
    lock_record_t records[LOG_CAPACITY];
} lock_log_t;

static nvs_handle_t s_nvs;
static bool s_ready, s_admin_init_allowed;
static char s_admin_pin[LOCK_PIN_SIZE];
static lock_settings_t s_settings;
#if CONFIG_LOCK_USB_CAMERA
static uint32_t s_usb_faces[MAX_CARDS];
static bool s_usb_faces_ready;
static portMUX_TYPE s_face_lock = portMUX_INITIALIZER_UNLOCKED;
#endif
static lock_log_t s_log;
static portMUX_TYPE s_log_lock = portMUX_INITIALIZER_UNLOCKED;
static int64_t s_first_sync;

typedef struct {
    uint32_t version, boot, sequence;
    uint8_t next, count;
    struct { uint32_t sequence, boot, seconds; uint8_t method, result; } records[LEGACY_LOG_CAPACITY];
} legacy_log_t;
static const char *TAG = "lock_store";

static esp_err_t read_blob(const char *key, void *data, size_t size)
{
    size_t length = size;
    esp_err_t err = nvs_get_blob(s_nvs, key, data, &length);
    return err == ESP_OK && length != size ? ESP_ERR_INVALID_SIZE : err;
}

static esp_err_t save_blob(const char *key, const void *data, size_t size)
{
    esp_err_t err = nvs_set_blob(s_nvs, key, data, size);
    return err == ESP_OK ? nvs_commit(s_nvs) : err;
}

static bool valid_uid(const char *uid, size_t len)
{
    if (len != 8 && len != 14 && len != 20) return false;
    for (size_t i = 0; i < len; i++) {
        if (!isxdigit((unsigned char)uid[i])) return false;
    }
    return true;
}

static esp_err_t seed_settings(void)
{
    s_settings.version = STORE_VERSION;
    size_t len = strlen(CONFIG_LOCK_PASSWORD);
    if (len < sizeof(s_settings.pin) && strspn(CONFIG_LOCK_PASSWORD, "0123456789") == len) {
        memcpy(s_settings.pin, CONFIG_LOCK_PASSWORD, len + 1);
    }
    const char *entry = CONFIG_LOCK_RFID_ALLOWED_UIDS;
    for (unsigned i = 0; *entry && i < MAX_CARDS;) {
        len = strcspn(entry, ",");
        if (valid_uid(entry, len)) {
            for (size_t j = 0; j < len; j++) {
                s_settings.cards[i][j] = (char)toupper((unsigned char)entry[j]);
            }
            i++;
        }
        entry += len;
        if (*entry == ',') entry++;
    }
    return save_blob("settings", &s_settings, sizeof(s_settings));
}

esp_err_t lock_store_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_OK) err = nvs_open("smart_lock", NVS_READWRITE, &s_nvs);
    if (err != ESP_OK) return err;

    err = read_blob("settings", &s_settings, sizeof(s_settings));
    if (err == ESP_ERR_NVS_NOT_FOUND) err = seed_settings();
    if (err != ESP_OK || s_settings.version != STORE_VERSION) {
        return err == ESP_OK ? ESP_ERR_INVALID_VERSION : err;
    }
    err = read_blob("audit_v2", &s_log, sizeof(s_log));
    if (err != ESP_OK || s_log.version != LOG_VERSION ||
        s_log.next >= LOG_CAPACITY || s_log.count > LOG_CAPACITY) {
        memset(&s_log, 0, sizeof(s_log));
        s_log.version = LOG_VERSION;
        legacy_log_t old;
        if (read_blob("audit", &old, sizeof(old)) == ESP_OK && old.version == STORE_VERSION &&
                old.next < LEGACY_LOG_CAPACITY && old.count <= LEGACY_LOG_CAPACITY) {
            s_log.boot = old.boot;
            s_log.sequence = old.sequence;
            for (unsigned i = 0; i < old.count; ++i) {
                unsigned pos = (old.next + LEGACY_LOG_CAPACITY - old.count + i) % LEGACY_LOG_CAPACITY;
                s_log.records[i] = (lock_record_t){old.records[pos].sequence, old.records[pos].boot,
                    old.records[pos].seconds, old.records[pos].method, old.records[pos].result, 0};
            }
            s_log.next = s_log.count = old.count;
        }
    }
    s_log.boot++;
    err = save_blob("audit_v2", &s_log, sizeof(s_log));
    if (err != ESP_OK) return err;
    size_t admin_size = sizeof(s_admin_pin);
    esp_err_t admin_err = nvs_get_str(s_nvs, "admin_pin", s_admin_pin, &admin_size);
    if (admin_err != ESP_OK) memset(s_admin_pin, 0, sizeof(s_admin_pin));
    s_admin_init_allowed = admin_err == ESP_ERR_NVS_NOT_FOUND && !CONFIG_LOCK_ADMIN_PIN[0];
#if CONFIG_LOCK_USB_CAMERA
    uint32_t ids[MAX_CARDS] = {0};
    err = read_blob("usb_face_ids", ids, sizeof(ids));
    s_usb_faces_ready = err == ESP_OK || err == ESP_ERR_NVS_NOT_FOUND;
    if (err == ESP_OK) memcpy(s_usb_faces, ids, sizeof(ids));
    if (!s_usb_faces_ready) ESP_LOGE(TAG, "USB face authorization list unavailable");
#endif
    s_ready = true;
    return ESP_OK;
}

static const char *admin_pin(void)
{
    return s_admin_pin[0] ? s_admin_pin : CONFIG_LOCK_ADMIN_PIN;
}

bool lock_admin_can_initialize(void)
{
    return s_ready && s_admin_init_allowed;
}

esp_err_t lock_admin_initialize(const char *pin)
{
    size_t length = strlen(pin);
    if (!lock_admin_can_initialize()) return ESP_ERR_INVALID_STATE;
    if (length < 6 || length >= LOCK_PIN_SIZE || strspn(pin, "0123456789") != length ||
        strcmp(pin, s_settings.pin) == 0) return ESP_ERR_INVALID_ARG;
    esp_err_t err = nvs_set_str(s_nvs, "admin_pin", pin);
    if (err == ESP_OK) err = nvs_commit(s_nvs);
    if (err == ESP_OK) {
        memcpy(s_admin_pin, pin, length + 1);
        s_admin_init_allowed = false;
    }
    return err;
}

bool lock_pin_configured(bool admin)
{
    const char *expected = admin ? admin_pin() : s_settings.pin;
    if (!admin && strcmp(expected, admin_pin()) == 0) return false;
    size_t len = strnlen(expected, LOCK_PIN_SIZE);
    return s_ready && len >= (admin ? 6 : 1) && len < LOCK_PIN_SIZE &&
           strspn(expected, "0123456789") == len;
}

bool lock_pin_matches(const char *pin, bool admin)
{
    return lock_pin_configured(admin) && strcmp(pin, admin ? admin_pin() : s_settings.pin) == 0;
}

esp_err_t lock_pin_set(const char *pin)
{
    size_t len = strlen(pin);
    if (!s_ready) return ESP_ERR_INVALID_STATE;
    if (len < 6 || len >= LOCK_PIN_SIZE || strspn(pin, "0123456789") != len ||
        strcmp(pin, admin_pin()) == 0) return ESP_ERR_INVALID_ARG;
    lock_settings_t next = s_settings;
    memset(next.pin, 0, sizeof(next.pin));
    memcpy(next.pin, pin, len);
    esp_err_t err = save_blob("settings", &next, sizeof(next));
    if (err == ESP_OK) s_settings = next;
    return err;
}

bool lock_card_allowed(const char *uid)
{
    if (!s_ready || !valid_uid(uid, strlen(uid))) return false;
    for (unsigned i = 0; i < MAX_CARDS; i++) {
        if (strcmp(s_settings.cards[i], uid) == 0) return true;
    }
    return false;
}

esp_err_t lock_card_set(const char *uid, bool add)
{
    size_t len = strlen(uid);
    if (!s_ready) return ESP_ERR_INVALID_STATE;
    if (!valid_uid(uid, len)) return ESP_ERR_INVALID_ARG;
    int free_slot = -1;
    int existing = -1;
    for (int i = 0; i < MAX_CARDS; i++) {
        if (s_settings.cards[i][0] == '\0' && free_slot < 0) free_slot = i;
        if (strcmp(s_settings.cards[i], uid) == 0) existing = i;
    }
    if (add && existing >= 0) return ESP_OK;
    if (add && free_slot < 0) return ESP_ERR_NO_MEM;
    if (!add && existing < 0) return ESP_ERR_NOT_FOUND;

    lock_settings_t next = s_settings;
    char *slot = next.cards[add ? free_slot : existing];
    memset(slot, 0, LOCK_UID_SIZE);
    if (add) memcpy(slot, uid, len);
    esp_err_t err = save_blob("settings", &next, sizeof(next));
    if (err == ESP_OK) s_settings = next;
    return err;
}

unsigned lock_card_list(const char **cards)
{
    unsigned count = 0;
    if (!s_ready) return 0;
    for (unsigned i = 0; i < MAX_CARDS; i++) {
        if (s_settings.cards[i][0]) cards[count++] = s_settings.cards[i];
    }
    return count;
}

bool lock_face_allowed(uint16_t id)
{
    if (!s_ready) return false;
#if CONFIG_LOCK_USB_CAMERA
    if (!s_usb_faces_ready) return false;
    bool found = false;
    portENTER_CRITICAL(&s_face_lock);
    for (unsigned i = 0; i < MAX_CARDS; i++)
        if (s_usb_faces[i] == (uint32_t)id + 1) { found = true; break; }
    portEXIT_CRITICAL(&s_face_lock);
    return found;
#else
    for (unsigned i = 0; i < MAX_CARDS; i++) {
        if (s_settings.face_ids[i] == (uint32_t)id + 1) return true;
    }
    return false;
#endif
}

esp_err_t lock_face_set(uint16_t id, bool add)
{
    if (!s_ready) return ESP_ERR_INVALID_STATE;
#if CONFIG_LOCK_USB_CAMERA
    if (!s_usb_faces_ready) return ESP_ERR_INVALID_STATE;
    const uint32_t *ids = s_usb_faces;
#else
    const uint32_t *ids = s_settings.face_ids;
#endif
    uint32_t value = (uint32_t)id + 1;
    int existing = -1, free_slot = -1;
    for (int i = 0; i < MAX_CARDS; i++) {
        if (ids[i] == value) existing = i;
        if (ids[i] == 0 && free_slot < 0) free_slot = i;
    }
    if ((add && existing >= 0) || (!add && existing < 0)) return ESP_OK;
    if (add && free_slot < 0) return ESP_ERR_NO_MEM;
#if CONFIG_LOCK_USB_CAMERA
    uint32_t next[MAX_CARDS];
    memcpy(next, ids, sizeof(next));
    next[add ? free_slot : existing] = add ? value : 0;
    esp_err_t err = save_blob("usb_face_ids", next, sizeof(next));
    if (err == ESP_OK) {
        portENTER_CRITICAL(&s_face_lock);
        memcpy(s_usb_faces, next, sizeof(next));
        portEXIT_CRITICAL(&s_face_lock);
    }
#else
    lock_settings_t next = s_settings;
    next.face_ids[add ? free_slot : existing] = add ? value : 0;
    esp_err_t err = save_blob("settings", &next, sizeof(next));
    if (err == ESP_OK) s_settings = next;
#endif
    return err;
}

unsigned lock_failures(bool admin)
{
    return s_ready ? s_settings.failures[admin] : 0;
}

esp_err_t lock_failures_set(bool admin, unsigned count)
{
    if (!s_ready || count > UINT8_MAX) return ESP_ERR_INVALID_STATE;
    if (s_settings.failures[admin] == count) return ESP_OK;
    lock_settings_t next = s_settings;
    next.failures[admin] = count;
    esp_err_t err = save_blob("settings", &next, sizeof(next));
    if (err == ESP_OK) s_settings = next;
    return err;
}

void lock_clock_synchronized(void)
{
    if (time(NULL) < 1704067200) return;
    portENTER_CRITICAL(&s_log_lock);
    if (!s_first_sync) s_first_sync = esp_timer_get_time();
    portEXIT_CRITICAL(&s_log_lock);
}

static uint32_t epoch_at(int64_t monotonic_us)
{
    portENTER_CRITICAL(&s_log_lock);
    bool synchronized = s_first_sync && monotonic_us >= s_first_sync;
    portEXIT_CRITICAL(&s_log_lock);
    if (!synchronized) return 0;
    struct timeval now;
    gettimeofday(&now, NULL);
    int64_t age = esp_timer_get_time() - monotonic_us;
    int64_t seconds = ((int64_t)now.tv_sec * 1000000 + now.tv_usec - age) / 1000000;
    return seconds >= 1704067200 && (uint64_t)seconds <= UINT32_MAX ? (uint32_t)seconds : 0;
}

uint32_t lock_clock_epoch(void)
{
    return epoch_at(esp_timer_get_time());
}

uint32_t lock_boot_count(void)
{
    return s_log.boot;
}

void lock_log_append_at(lock_method_t method, unsigned result, int64_t monotonic_us)
{
    if (!s_ready) return;
    uint32_t epoch = epoch_at(monotonic_us);
    portENTER_CRITICAL(&s_log_lock);
    s_log.records[s_log.next] = (lock_record_t) {
        .sequence = ++s_log.sequence, .boot = s_log.boot,
        .seconds = (uint32_t)(monotonic_us / 1000000),
        .method = method, .result = result, .epoch = epoch,
    };
    s_log.next = (s_log.next + 1) % LOG_CAPACITY;
    if (s_log.count < LOG_CAPACITY) s_log.count++;
    portEXIT_CRITICAL(&s_log_lock);
    if (save_blob("audit_v2", &s_log, sizeof(s_log)) != ESP_OK) {
        ESP_LOGW(TAG, "Unable to persist event log");
    }
}

void lock_log_append(lock_method_t method, unsigned result)
{
    lock_log_append_at(method, result, esp_timer_get_time());
}

bool lock_log_read(unsigned newest_index, lock_record_t *record)
{
    portENTER_CRITICAL(&s_log_lock);
    bool found = s_ready && newest_index < s_log.count;
    if (found) *record = s_log.records[(s_log.next + LOG_CAPACITY - 1 - newest_index) % LOG_CAPACITY];
    portEXIT_CRITICAL(&s_log_lock);
    return found;
}

bool lock_log_after(uint32_t sequence, lock_record_t *record)
{
    portENTER_CRITICAL(&s_log_lock);
    bool found = false;
    for (unsigned i = 0; i < s_log.count; i++) {
        const lock_record_t *current = &s_log.records[(s_log.next + LOG_CAPACITY - s_log.count + i) % LOG_CAPACITY];
        if (current->sequence > sequence) {
            *record = *current;
            found = true;
            break;
        }
    }
    portEXIT_CRITICAL(&s_log_lock);
    return found;
}
