#include <stdio.h>
#include <string.h>

#include "../../main/src/app_fsm.c"

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: check failed: %s\n", __func__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

typedef struct {
    biometric_op_t op;
    uint16_t id;
    uint32_t token;
} bio_call_t;

static int64_t now_us;
static bio_call_t bio_calls[16];
static unsigned bio_count;
static bool bio_accept = true;
static bool faces[65536];
static esp_err_t face_set_result;
static unsigned face_set_count;
static uint16_t face_set_id;
static bool face_set_add;
static unsigned open_count, wrong_pin_count, restart_count;
static esp_err_t open_result;
static lock_record_t logs[128];
static unsigned log_count;
static bool card_allowed, contact_ajar;
static bool phone_active = true;
static phone_status_t phone_status;
static uint8_t phone_reply_data[32];
static uint8_t phone_reply_size;
static unsigned phone_reply_count;
static phone_status_t net_status;
static unsigned net_reply_count;
static char ui_title[64], ui_message[96];
static bool wifi_code_available;
static unsigned wifi_requests, wifi_codes_drawn;
static const char wifi_code[] =
    "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef."
    "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210";

int64_t esp_timer_get_time(void) { return now_us; }
void esp_restart(void) { restart_count++; }

bool biometric_request(biometric_op_t op, uint16_t id, uint32_t token)
{
    if (!bio_accept || bio_count >= sizeof(bio_calls) / sizeof(bio_calls[0])) return false;
    bio_calls[bio_count++] = (bio_call_t){op, id, token};
    return true;
}

void biometric_start(void) {}

bool lock_face_allowed(uint16_t id) { return faces[id]; }

esp_err_t lock_face_set(uint16_t id, bool add)
{
    face_set_count++;
    face_set_id = id;
    face_set_add = add;
    if (face_set_result != ESP_OK) return face_set_result;
    faces[id] = add;
    return ESP_OK;
}

bool lock_pin_matches(const char *pin, bool admin)
{
    return strcmp(pin, admin ? "654321" : "123456") == 0;
}

bool lock_pin_configured(bool admin) { return true; }
esp_err_t lock_pin_set(const char *pin) { return ESP_OK; }
bool lock_admin_can_initialize(void) { return false; }
esp_err_t lock_admin_initialize(const char *pin) { return ESP_OK; }
bool lock_card_allowed(const char *uid) { return card_allowed; }
esp_err_t lock_card_set(const char *uid, bool add) { return ESP_OK; }
unsigned lock_card_list(const char **cards) { return 0; }
unsigned lock_failures(bool admin) { return 0; }
esp_err_t lock_failures_set(bool admin, unsigned count) { return ESP_OK; }

void lock_log_append_at(lock_method_t method, unsigned result, int64_t monotonic_us)
{
    if (log_count < sizeof(logs) / sizeof(logs[0])) {
        logs[log_count++] = (lock_record_t){.sequence = log_count, .method = method, .result = result};
    }
}

void lock_log_append(lock_method_t method, unsigned result)
{
    lock_log_append_at(method, result, now_us);
}

bool lock_log_read(unsigned newest_index, lock_record_t *record) { return false; }
bool lock_log_after(uint32_t sequence, lock_record_t *record) { return false; }
uint32_t lock_boot_count(void) { return 1; }
uint32_t lock_clock_epoch(void) { return 0; }
void lock_clock_synchronized(void) {}
esp_err_t lock_store_init(void) { return ESP_OK; }

esp_err_t Lock_Open(void)
{
    open_count++;
    return open_result;
}

void Lock_WrongPassword(void) { wrong_pin_count++; }
uint8_t door_sensor_state(void) { return contact_ajar ? 2 : 1; }
bool door_sensor_ajar(void) { return contact_ajar; }
bool door_sensor_enabled(void) { return false; }
esp_err_t door_sensor_set_enabled(bool enabled) { return ESP_OK; }
uint32_t lock_diag_snapshot(void) { return (1U << DIAG_FINGER_LINK) | (1U << DIAG_RFID_READER); }
void door_sensor_start(void) {}
bool lock_ota_supported(void) { return false; }
void lock_wifi_open_setup(void) { ++wifi_requests; }
bool lock_wifi_setup_code(char code[LOCK_SETUP_CODE_SIZE])
{
    if (!wifi_code_available) return false;
    memcpy(code, wifi_code, sizeof(wifi_code));
    return true;
}
void UI_WifiSetup(const char *code) { if (strcmp(code, wifi_code) == 0) ++wifi_codes_drawn; }

bool phone_request_active(const phone_request_t *request) { return phone_active; }

void phone_reply(const phone_request_t *request, phone_status_t status, const uint8_t *data, uint8_t size)
{
    phone_status = status;
    phone_reply_size = size;
    if (size) memcpy(phone_reply_data, data, size);
    phone_reply_count++;
}

void net_unlock_reply(const net_unlock_t *request, phone_status_t status, uint8_t seconds)
{
    (void)request; (void)seconds;
    net_status = status;
    ++net_reply_count;
}

void UI_Menu(int sel) {}
void UI_Password(int entered_len) {}
void UI_Unlock(void) {}
void UI_Finger(void) {}
void UI_Face(void) {}
void UI_RFID(void) {}
void UI_Distance(void) {}
void UI_Remote(void) {}
void UI_List(const char *title, const char *const *items, unsigned count, unsigned selected) {}

void UI_Message(const char *l1, const char *l2)
{
    snprintf(ui_title, sizeof(ui_title), "%s", l1);
    snprintf(ui_message, sizeof(ui_message), "%s", l2);
}

void UI_Input(const char *title, const char *value) {}

static void reset_case(void)
{
    now_us = 1000000;
    bio_count = 0;
    bio_accept = true;
    memset(faces, 0, sizeof(faces));
    face_set_result = ESP_OK;
    face_set_count = 0;
    open_count = wrong_pin_count = restart_count = 0;
    open_result = ESP_OK;
    log_count = 0;
    card_allowed = false;
    contact_ajar = false;
    phone_active = true;
    phone_reply_count = 0;
    phone_reply_size = 0;
    phone_status = PHONE_INVALID;
    net_status = PHONE_INVALID;
    net_reply_count = 0;
    ui_title[0] = ui_message[0] = 0;
    wifi_code_available = false;
    wifi_requests = wifi_codes_drawn = 0;

    s_screen = PAGE_HOME;
    s_notice_target = PAGE_HOME;
    s_home = s_menu = s_card_index = s_log_index = 0;
    s_entered = s_admin_deadline = s_notice_until = 0;
    memset(s_locked_until, 0, sizeof(s_locked_until));
    memset(s_failures, 0, sizeof(s_failures));
    memset(s_pin_storage_fault, 0, sizeof(s_pin_storage_fault));
    memset(s_input, 0, sizeof(s_input));
    memset(s_new_pin, 0, sizeof(s_new_pin));
    memset(s_uid, 0, sizeof(s_uid));
    s_display_seconds = 0;
    s_input_length = 0;
    s_op = BIO_FINGER_VERIFY;
    s_template_id = 0;
    s_bio_token = 0;
    s_bio_busy = false;
    s_phone_admin = 0;
    s_phone_admin_until = s_phone_deadline = 0;
    memset(&s_phone_job, 0, sizeof(s_phone_job));
    s_phone_active = false;
    s_tamper_level = 0;
    s_ota_reboot = false;
    FSM_Init();
}

static void raw_key(char value)
{
    app_event_t event = {.type = EVT_KEY, .timestamp = now_us, .key = value};
    FSM_HandleEvent(&event);
}

static void key(char value)
{
    raw_key(value);
    if (value == 'C') {
        now_us += C_DOUBLE_PRESS_US + 1;
        FSM_Tick();
    }
}

static void keys(const char *values)
{
    while (*values) key(*values++);
}

static void select_home(unsigned selection)
{
    while (s_home != selection) key('B');
    key('C');
}

static void biometric_result(uint32_t token, uint16_t id, esp_err_t status)
{
    app_event_t event = {.type = EVT_BIOMETRIC, .timestamp = now_us, .token = token, .id = id, .status = status};
    FSM_HandleEvent(&event);
}

static void latest_biometric_result(uint16_t id, esp_err_t status)
{
    biometric_result(bio_calls[bio_count - 1].token, id, status);
}

static void dismiss_notice(void)
{
    now_us += NOTICE_US;
    FSM_Tick();
}

static int login_admin(void)
{
    select_home(4);
    keys("654321C");
    CHECK(s_screen == PAGE_ADMIN_MENU);
    return 0;
}

static void phone_request(uint8_t command, const void *data, uint8_t size)
{
    app_event_t event = {.type = EVT_PHONE, .timestamp = now_us};
    event.phone.connection = 77;
    event.phone.operation = 1000 + phone_reply_count;
    event.phone.command = command;
    event.phone.size = size;
    if (size) memcpy(event.phone.data, data, size);
    FSM_HandleEvent(&event);
}

static int test_face_authorization_and_timeout(void)
{
    reset_case();
    faces[42] = true;
    select_home(2);
    CHECK(bio_count == 1 && bio_calls[0].op == BIO_FACE_VERIFY);
    latest_biometric_result(42, ESP_OK);
    CHECK(open_count == 1);
    CHECK(log_count == 1 && logs[0].method == LOG_FACE && logs[0].result == RESULT_OK);

    reset_case();
    select_home(2);
    latest_biometric_result(42, ESP_OK);
    CHECK(open_count == 0);
    CHECK(log_count == 1 && logs[0].result == RESULT_FAIL);
    CHECK(strcmp(ui_title, "FACE DENIED") == 0);

    reset_case();
    select_home(2);
    latest_biometric_result(0, ESP_ERR_TIMEOUT);
    CHECK(open_count == 0);
    CHECK(log_count == 1 && logs[0].result == RESULT_TIMEOUT);
    return 0;
}

static int test_cancel_and_stale_token(void)
{
    reset_case();
    faces[42] = true;
    select_home(2);
    uint32_t token = bio_calls[0].token;
    key('D');
    biometric_result(token, 42, ESP_OK);
    CHECK(open_count == 0);
    CHECK(!s_bio_busy);

    select_home(2);
    token = bio_calls[bio_count - 1].token;
    biometric_result(token + 1, 42, ESP_OK);
    CHECK(open_count == 0 && s_bio_busy);
    biometric_result(token, 42, ESP_OK);
    CHECK(open_count == 1 && !s_bio_busy);
    return 0;
}

static int test_local_enroll_storage_failure_compensates(void)
{
    reset_case();
    CHECK(login_admin() == 0);
    s_menu = 5;
    key('C');
    CHECK(bio_count == 1 && bio_calls[0].op == BIO_FACE_ENROLL);
    face_set_result = ESP_FAIL;
    latest_biometric_result(42, ESP_OK);
    CHECK(open_count == 0);
    CHECK(face_set_count == 1 && face_set_add && face_set_id == 42);
    CHECK(bio_count == 2 && bio_calls[1].op == BIO_FACE_DELETE && bio_calls[1].id == 42);
    CHECK(s_bio_busy);
    CHECK(!faces[42]);
    latest_biometric_result(42, ESP_OK);
    CHECK(!s_bio_busy && open_count == 0);
    return 0;
}

static int test_phone_enroll_storage_failure_compensates(void)
{
    reset_case();
    phone_request(PHONE_ADMIN_LOGIN, "654321", 6);
    CHECK(phone_status == PHONE_OK);
    phone_request(PHONE_ENROLL_FACE, NULL, 0);
    CHECK(bio_count == 1 && bio_calls[0].op == BIO_FACE_ENROLL);
    face_set_result = ESP_FAIL;
    latest_biometric_result(9, ESP_OK);
    CHECK(phone_status == PHONE_ERROR);
    CHECK(phone_reply_size == 2 && phone_reply_data[0] == 9 && phone_reply_data[1] == 0);
    CHECK(bio_count == 2 && bio_calls[1].op == BIO_FACE_DELETE && bio_calls[1].id == 9);
    CHECK(!faces[9] && open_count == 0);
    latest_biometric_result(9, ESP_OK);
    CHECK(!s_bio_busy);
    return 0;
}

static int test_delete_failure_stays_revoked(void)
{
    reset_case();
    faces[42] = true;
    CHECK(login_admin() == 0);
    s_menu = 6;
    key('C');
    keys("42C");
    key('C');
    CHECK(!faces[42]);
    CHECK(bio_count == 1 && bio_calls[0].op == BIO_FACE_DELETE);
    latest_biometric_result(42, ESP_FAIL);
    CHECK(!faces[42]);
    CHECK(open_count == 0);
    CHECK(strcmp(ui_title, "MODULE ACTION FAILED") == 0);
    return 0;
}

static int test_busy_delete_does_not_revoke(void)
{
    reset_case();
    faces[42] = true;
    select_home(2);
    uint32_t token = bio_calls[0].token;
    key('D');
    CHECK(login_admin() == 0);
    s_menu = 6;
    key('C');
    keys("42C");
    key('C');
    CHECK(faces[42]);
    CHECK(face_set_count == 0);
    CHECK(bio_count == 1);
    CHECK(strcmp(ui_title, "MODULE BUSY") == 0);
    biometric_result(token, 42, ESP_OK);
    CHECK(open_count == 0 && !s_bio_busy);
    return 0;
}

static int test_other_modalities_do_not_cross_talk(void)
{
    reset_case();
    faces[42] = true;
    select_home(2);
    app_event_t card = {.type = EVT_CARD, .timestamp = now_us, .uid = "AABBCCDD"};
    card_allowed = true;
    FSM_HandleEvent(&card);
    CHECK(open_count == 0);
    phone_request(PHONE_VERIFY_FINGER, NULL, 0);
    CHECK(phone_status == PHONE_BUSY);
    CHECK(bio_count == 1);
    latest_biometric_result(42, ESP_OK);
    CHECK(open_count == 1);

    reset_case();
    card_allowed = true;
    select_home(3);
    FSM_HandleEvent(&card);
    CHECK(open_count == 1);
    CHECK(log_count == 1 && logs[0].method == LOG_CARD && logs[0].result == RESULT_OK);

    reset_case();
    select_home(1);
    CHECK(bio_calls[0].op == BIO_FINGER_VERIFY);
    latest_biometric_result(0, ESP_OK);
    CHECK(open_count == 1);
    CHECK(logs[0].method == LOG_FINGER);
    return 0;
}

static int test_pin_lockout_and_admin_independence(void)
{
    reset_case();
    select_home(0);
    for (unsigned i = 0; i < 5; ++i) {
        keys("000000C");
        if (i != 4) dismiss_notice();
    }
    CHECK(open_count == 0);
    CHECK(remaining(false) > 0);
    CHECK(log_count == 5 && logs[4].result == RESULT_BLOCKED);
    keys("123456C");
    CHECK(open_count == 0);
    key('D');
    CHECK(login_admin() == 0);
    CHECK(open_count == 0);
    return 0;
}

static int test_phone_pin_check_does_not_actuate(void)
{
    reset_case();
    phone_request(PHONE_CHECK_PIN, "123456", 6);
    CHECK(phone_status == PHONE_OK && open_count == 0 && log_count == 0);
    phone_request(PHONE_CHECK_PIN, "654321", 6);
    CHECK(phone_status == PHONE_DENIED && open_count == 0 && wrong_pin_count == 0);
    phone_request(PHONE_UNLOCK_PIN, "123456", 6);
    CHECK(phone_status == PHONE_OK && open_count == 1);

    reset_case();
    for (unsigned i = 0; i < MAX_PIN_FAILURES; ++i) {
        phone_request(PHONE_CHECK_PIN, "000000", 6);
    }
    CHECK(phone_status == PHONE_LOCKOUT);
    phone_request(PHONE_UNLOCK_PIN, "123456", 6);
    CHECK(phone_status == PHONE_LOCKOUT && open_count == 0);
    return 0;
}

static int test_wifi_setup_screen(void)
{
    reset_case();
    CHECK(login_admin() == 0);
    keys("BBBBBBBBC");
    CHECK(wifi_requests == 1 && s_screen == PAGE_WIFI_SETUP);
    FSM_Tick();
    CHECK(wifi_codes_drawn == 0);
    wifi_code_available = true;
    FSM_Tick();
    now_us += ADMIN_IDLE_US + 1;
    FSM_Tick();
    CHECK(wifi_codes_drawn == 1 && s_screen == PAGE_WIFI_SETUP);
    wifi_code_available = false;
    FSM_Tick();
    CHECK(s_screen == PAGE_HOME);
    return 0;
}

static void double_c(void)
{
    raw_key('C');
    now_us += C_DOUBLE_PRESS_US / 2;
    raw_key('C');
}

static int test_double_c_does_not_confirm_pin(void)
{
    reset_case();
    select_home(0);
    keys("123456");
    double_c();
    CHECK(s_screen == PAGE_HOME && s_input_length == 0);
    CHECK(open_count == 0);
    now_us += C_DOUBLE_PRESS_US + 1;
    FSM_Tick();
    CHECK(open_count == 0 && s_screen == PAGE_HOME);
    return 0;
}

static int test_single_c_waits_before_confirming(void)
{
    reset_case();
    select_home(0);
    keys("123456");
    raw_key('C');
    now_us += C_DOUBLE_PRESS_US - 1;
    FSM_Tick();
    CHECK(open_count == 0);
    now_us += 2;
    FSM_Tick();
    CHECK(open_count == 1);
    return 0;
}

static int test_double_c_returns_from_admin_pages(void)
{
    const screen_t pages[] = {PAGE_NEW_PIN, PAGE_CONFIRM_PIN, PAGE_TEMPLATE_ID,
        PAGE_TEMPLATE_CONFIRM, PAGE_CARD_ADD, PAGE_CARD_LIST, PAGE_AUDIT};
    for (size_t i = 0; i < sizeof(pages) / sizeof(pages[0]); ++i) {
        reset_case();
        CHECK(login_admin() == 0);
        enter(pages[i]);
        double_c();
        CHECK(s_screen == PAGE_ADMIN_MENU && bio_count == 0);
    }
    reset_case();
    CHECK(login_admin() == 0);
    double_c();
    CHECK(s_screen == PAGE_HOME);
    return 0;
}

static int test_double_c_exits_busy_enroll_without_restarting(void)
{
    reset_case();
    CHECK(login_admin() == 0);
    s_menu = 3;
    key('C');
    CHECK(s_screen == PAGE_BIO_ADMIN && bio_count == 1 && s_bio_busy);
    double_c();
    CHECK(s_screen == PAGE_ADMIN_MENU && s_bio_busy && bio_count == 1);
    latest_biometric_result(0, ESP_ERR_TIMEOUT);
    CHECK(s_screen == PAGE_ADMIN_MENU && !s_bio_busy && open_count == 0);
    return 0;
}

static int test_screen_change_cancels_pending_confirm(void)
{
    reset_case();
    raw_key('C');
    CHECK(s_c_pending);
    enter(PAGE_ADMIN_MENU);
    CHECK(!s_c_pending);
    now_us += C_DOUBLE_PRESS_US + 1;
    FSM_Tick();
    CHECK(s_screen == PAGE_ADMIN_MENU && bio_count == 0 && open_count == 0);
    return 0;
}

static int test_network_unlock_authorization_and_expiry(void)
{
    for (int source = NET_LAN; source < NET_SOURCE_COUNT; ++source) {
        reset_case();
        app_event_t request = {.type = EVT_NET_UNLOCK, .timestamp = now_us,
            .net = {.expires_at = now_us + 1000000, .source = source, .pin = "000000"}};
        FSM_HandleEvent(&request);
        CHECK(net_status == PHONE_DENIED && net_reply_count == 1 && open_count == 0);
        memcpy(request.net.pin, "123456", 7);
        request.net.expires_at = now_us;
        FSM_HandleEvent(&request);
        CHECK(net_status == PHONE_CANCELLED && net_reply_count == 2 && open_count == 0);
        request.net.expires_at = now_us + 1000000;
        FSM_HandleEvent(&request);
        CHECK(net_status == PHONE_OK && net_reply_count == 3 && open_count == 1);
        CHECK(logs[log_count - 1].method == (source == NET_LAN ? LOG_LAN : LOG_REMOTE));
    }
    return 0;
}

int main(void)
{
    int (*tests[])(void) = {
        test_face_authorization_and_timeout,
        test_cancel_and_stale_token,
        test_local_enroll_storage_failure_compensates,
        test_phone_enroll_storage_failure_compensates,
        test_delete_failure_stays_revoked,
        test_busy_delete_does_not_revoke,
        test_other_modalities_do_not_cross_talk,
        test_pin_lockout_and_admin_independence,
        test_phone_pin_check_does_not_actuate,
        test_wifi_setup_screen,
        test_double_c_does_not_confirm_pin,
        test_single_c_waits_before_confirming,
        test_double_c_returns_from_admin_pages,
        test_double_c_exits_busy_enroll_without_restarting,
        test_screen_change_cancels_pending_confirm,
        test_network_unlock_authorization_and_expiry,
    };
    for (size_t i = 0; i < sizeof(tests) / sizeof(tests[0]); ++i) {
        if (tests[i]()) return 1;
    }
    printf("app_fsm: %zu tests passed\n", sizeof(tests) / sizeof(tests[0]));
    return 0;
}
