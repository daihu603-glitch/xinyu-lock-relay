#include "app_fsm.h"
#include "sdkconfig.h"
#include <stdio.h>
#include <string.h>
#include "biometric.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "door_sensor.h"
#include "lock_diag.h"
#include "lock_ota.h"
#include "lock_action.h"
#include "lock_store.h"
#include "phone_service.h"
#include "ui.h"
#if CONFIG_LOCK_USB_CAMERA
#include "usb_face.h"
#endif

typedef enum {
    PAGE_HOME, PAGE_DOOR_PIN, PAGE_ADMIN_PIN, PAGE_ADMIN_MENU, PAGE_NEW_PIN, PAGE_CONFIRM_PIN,
    PAGE_CARD_ADD, PAGE_CARD_LIST, PAGE_CARD_DELETE, PAGE_TEMPLATE_ID, PAGE_TEMPLATE_CONFIRM,
    PAGE_VERIFY, PAGE_BIO_ADMIN, PAGE_AUDIT, PAGE_NOTICE,
    PAGE_PHONE_CARD, PAGE_PHONE_BIOMETRIC, PAGE_INIT_ADMIN, PAGE_INIT_CONFIRM,
    PAGE_WIFI_SETUP, PAGE_CARD_VERIFY, PAGE_DIAGNOSTICS, PAGE_DOOR_SETUP,
} screen_t;

typedef enum { RESULT_FAIL, RESULT_OK, RESULT_TIMEOUT, RESULT_BLOCKED, RESULT_ACTUATOR_ERROR } result_t;

#define HOME_COUNT 5
#define MAX_PIN_FAILURES 5
#define LOCKOUT_US 30000000LL
#define ADMIN_IDLE_US 60000000LL
#define NOTICE_US 1500000LL
#define C_DOUBLE_PRESS_US 600000LL

static const char *const admin_items[] = {
    "Change door PIN", "Add card", "Remove card", "Add fingerprint", "Remove fingerprint",
    "Add face", "Remove face", "Access log", "Wi-Fi setup", "Device diagnostics", "Door contact",
};

static screen_t s_screen;
static screen_t s_notice_target;
static unsigned s_home, s_menu, s_card_index, s_log_index;
static int64_t s_entered, s_admin_deadline, s_notice_until, s_locked_until[2];
static unsigned s_failures[2], s_display_seconds;
static bool s_pin_storage_fault[2];
static char s_input[LOCK_PIN_SIZE], s_new_pin[LOCK_PIN_SIZE], s_uid[LOCK_UID_SIZE];
static size_t s_input_length;
static biometric_op_t s_op;
static uint16_t s_template_id;
static uint32_t s_bio_token;
static bool s_bio_busy;
static uint32_t s_phone_admin;
static int64_t s_phone_admin_until, s_phone_deadline;
static phone_request_t s_phone_job;
static bool s_phone_active;
static uint8_t s_tamper_level;
static bool s_ota_reboot;
static bool s_wifi_code_shown;
static bool s_c_pending;
static int64_t s_c_deadline;
static int64_t s_diag_sample_at;
static uint32_t s_diag_previous;
static const char *s_diag_finger, *s_diag_card;

static void phone_biometric_result(const app_event_t *event);

static void enter(screen_t screen)
{
    s_c_pending = false;
    s_screen = screen;
    s_entered = esp_timer_get_time();
    s_display_seconds = UINT32_MAX;
}

static void reset_input(void)
{
    memset(s_input, 0, sizeof(s_input));
    s_input_length = 0;
}

static void home(void)
{
    enter(PAGE_HOME);
    reset_input();
    memset(s_new_pin, 0, sizeof(s_new_pin));
    s_admin_deadline = 0;
    UI_Menu(s_home);
}

static void admin_menu(void)
{
    enter(PAGE_ADMIN_MENU);
    reset_input();
    memset(s_new_pin, 0, sizeof(s_new_pin));
    UI_List("SETTINGS", admin_items, sizeof(admin_items) / sizeof(admin_items[0]), s_menu);
}

static void notice(const char *title, const char *message, screen_t target)
{
    enter(PAGE_NOTICE);
    s_notice_target = target;
    s_notice_until = s_entered + NOTICE_US;
    UI_Message(title, message);
}

static unsigned remaining(bool admin)
{
    int64_t left = s_locked_until[admin] - esp_timer_get_time();
    return left > 0 ? (unsigned)((left + 999999) / 1000000) : 0;
}

static void draw_input(void)
{
    bool admin = s_screen == PAGE_ADMIN_PIN;
    const char *title = "DOOR PIN";
    switch (s_screen) {
        case PAGE_ADMIN_PIN: title = "ADMIN PIN"; break;
        case PAGE_NEW_PIN: title = "NEW PIN (6-15)"; break;
        case PAGE_CONFIRM_PIN: title = "REPEAT NEW PIN"; break;
        case PAGE_INIT_ADMIN: title = "NEW ADMIN PIN (6-15)"; break;
        case PAGE_INIT_CONFIRM: title = "REPEAT ADMIN PIN"; break;
        case PAGE_TEMPLATE_ID: title = "TEMPLATE ID"; break;
        default: break;
    }

    if (s_screen == PAGE_ADMIN_PIN || s_screen == PAGE_DOOR_PIN) {
        if (s_pin_storage_fault[admin]) {
            UI_Message("PIN STORAGE ERROR", "Restart or CC back");
            return;
        }
        unsigned seconds = remaining(admin);
        s_display_seconds = seconds;
        if (seconds != 0) {
            char text[40];
            snprintf(text, sizeof(text), "Retry in %u s / CC back", seconds);
            UI_Message("TOO MANY ATTEMPTS", text);
            return;
        }
    }

    char masked[LOCK_PIN_SIZE] = {0};
    memset(masked, '*', s_input_length);
    UI_Input(title, s_screen == PAGE_TEMPLATE_ID ? s_input : masked);
}

static void begin_input(screen_t screen)
{
    enter(screen);
    reset_input();
    draw_input();
}

static phone_status_t actuate_lock(lock_method_t method)
{
    int64_t started = esp_timer_get_time();
    bool ok = Lock_Open() == ESP_OK;
    lock_log_append_at(method, ok ? RESULT_OK : RESULT_ACTUATOR_ERROR, started);
    return ok ? PHONE_OK : PHONE_ERROR;
}

static phone_status_t open_lock(lock_method_t method)
{
    phone_status_t status = actuate_lock(method);
    if (status == PHONE_OK) home();
    else notice("LOCK ACTUATOR ERROR", "Check lock position", PAGE_HOME);
    return status;
}

static phone_status_t check_pin(const char *pin, lock_method_t method)
{
    bool admin = method == LOG_ADMIN;
    if (!lock_pin_configured(admin)) return PHONE_NOT_CONFIGURED;
    if (s_pin_storage_fault[admin]) return PHONE_ERROR;
    if (remaining(admin)) return PHONE_LOCKOUT;
    bool ok = lock_pin_matches(pin, admin);
    unsigned count = ok ? 0 : s_failures[admin] + 1;
    s_failures[admin] = count;
    if (lock_failures_set(admin, count) != ESP_OK) {
        s_pin_storage_fault[admin] = true;
        return PHONE_ERROR;
    }
    if (ok) {
        if (admin) lock_log_append(LOG_ADMIN, RESULT_OK);
        return PHONE_OK;
    }

    lock_log_append(method, count >= MAX_PIN_FAILURES ? RESULT_BLOCKED : RESULT_FAIL);
    if (count >= MAX_PIN_FAILURES) {
        s_locked_until[admin] = esp_timer_get_time() + LOCKOUT_US;
        return PHONE_LOCKOUT;
    }
    return PHONE_DENIED;
}

static void submit_pin(bool admin)
{
    phone_status_t status = check_pin(s_input, admin ? LOG_ADMIN : LOG_PIN);
    reset_input();
    if (status == PHONE_OK && admin) {
        s_admin_deadline = esp_timer_get_time() + ADMIN_IDLE_US;
        s_menu = 0;
        admin_menu();
    } else if (status == PHONE_OK) {
        open_lock(LOG_PIN);
    } else if (status == PHONE_DENIED) {
        if (!admin) Lock_WrongPassword();
        notice(admin ? "ADMIN PIN INCORRECT" : "WRONG PASSWORD", "Try again",
               admin ? PAGE_ADMIN_PIN : PAGE_DOOR_PIN);
    } else {
        draw_input();
    }
}

static void draw_audit(void)
{
    static const char *const methods[] = {"PIN", "Finger", "Face", "Card", "Remote", "Admin", "Tamper", "Wi-Fi", "Door", "BLE"};
    static const char *const results[] = {"Denied", "OK", "Timeout", "Locked", "Actuator error"};
    lock_record_t record;
    if (!lock_log_read(s_log_index, &record)) {
        UI_Message("ACCESS LOG", "No records / CC back");
        return;
    }
    const char *method = record.method <= LOG_BLE ? methods[record.method] : "?";
    const char *result = record.result <= RESULT_ACTUATOR_ERROR ? results[record.result] : "?";
    if (record.method == LOG_TAMPER) result = record.result == 3 ? "Severe" : "Medium";
    if (record.method == LOG_DOOR)
        result = record.result == DOOR_OPEN_TOO_LONG ? "Ajar" : record.result == 2 ? "Open" : "Closed";
    char title[28], body[64];
    snprintf(title, sizeof(title), "#%lu %s %s", (unsigned long)record.sequence, method, result);
    snprintf(body, sizeof(body), "Boot %lu  +%lu s\nA newer  B older  CC back",
             (unsigned long)record.boot, (unsigned long)record.seconds);
    UI_Message(title, body);
}

static void draw_cards(void)
{
    const char *cards[LOCK_CARD_CAPACITY];
    unsigned count = lock_card_list(cards);
    if (count == 0) {
        UI_Message("NO CARDS", "CC back");
        return;
    }
    if (s_card_index >= count) s_card_index = count - 1;
    UI_List("REMOVE CARD", cards, count, s_card_index);
}

static void start_biometric(biometric_op_t op, uint16_t id, bool admin)
{
    screen_t target = admin ? PAGE_ADMIN_MENU : PAGE_HOME;
    if (s_bio_busy || !biometric_request(op, id, ++s_bio_token)) {
        notice("MODULE BUSY", "Try again", target);
        return;
    }
    s_bio_busy = true;
    s_op = op;
    enter(admin ? PAGE_BIO_ADMIN : PAGE_VERIFY);
    switch (op) {
        case BIO_FINGER_VERIFY: UI_Message("PLACE FINGER", "CC back"); break;
        case BIO_FACE_VERIFY: UI_Message("LOOK AT CAMERA", "CC back"); break;
        case BIO_FINGER_ENROLL: UI_Message("ADD FINGERPRINT", "Press and lift 3x"); break;
        case BIO_FACE_ENROLL: UI_Message("ADD FACE", "Look straight ahead"); break;
        default: UI_Message("REMOVING TEMPLATE", "Please wait"); break;
    }
}

static void discard_enrollment(biometric_op_t enrolled, uint16_t id)
{
    biometric_op_t remove = enrolled == BIO_FINGER_ENROLL ? BIO_FINGER_DELETE : BIO_FACE_DELETE;
    if (biometric_request(remove, id, ++s_bio_token)) {
        s_bio_busy = true;
        s_op = remove;
    }
}

static void draw_diagnostics(uint32_t flags)
{
    const char *finger = flags & (1U << DIAG_FINGER_LINK) ? s_diag_finger : "No UART reply";
    const char *card = flags & (1U << DIAG_RFID_READER) ? s_diag_card : "Not started";
    const char *camera = flags & (1U << DIAG_CAMERA_FRAME) ? "Frames OK" : "No frames";
    char text[100];
    snprintf(text, sizeof(text), "Finger: %s\nRFID: %s\nCamera: %s\nD / CC back", finger, card, camera);
    UI_Message("DEVICE DIAGNOSTICS", text);
    s_diag_previous = flags;
}

static void draw_door_setup(void)
{
    UI_Message("DOOR CONTACT", door_sensor_enabled() ?
               "Enabled\nC disable  D / CC back" : "Disabled\nWire sensor first\nC enable  D / CC back");
}

static void start_admin_action(void)
{
    switch (s_menu) {
        case 0: begin_input(PAGE_NEW_PIN); break;
        case 1: enter(PAGE_CARD_ADD); UI_Message("ADD CARD", "Tap card / CC back"); break;
        case 2: enter(PAGE_CARD_LIST); s_card_index = 0; draw_cards(); break;
        case 3: start_biometric(BIO_FINGER_ENROLL, 0, true); break;
        case 4:
        case 6:
            begin_input(PAGE_TEMPLATE_ID);
            break;
        case 5: start_biometric(BIO_FACE_ENROLL, 0, true); break;
        case 7: enter(PAGE_AUDIT); s_log_index = 0; draw_audit(); break;
        case 8:
            lock_wifi_open_setup();
            enter(PAGE_WIFI_SETUP);
            s_admin_deadline = 0;
            s_wifi_code_shown = false;
            UI_Message("WI-FI SETUP", "Starting hotspot...");
            break;
        case 9:
            enter(PAGE_DIAGNOSTICS);
            s_diag_finger = "Touch sensor";
            s_diag_card = "Present card";
            s_diag_sample_at = s_entered;
            draw_diagnostics(lock_diag_snapshot());
            break;
        case 10:
            enter(PAGE_DOOR_SETUP);
            draw_door_setup();
            break;
    }
}

static void submit_input(void)
{
    switch (s_screen) {
        case PAGE_INIT_ADMIN:
            if (s_input_length < 6) {
                notice("INVALID ADMIN PIN", "Use 6-15 digits", PAGE_INIT_ADMIN);
                return;
            }
            memcpy(s_new_pin, s_input, sizeof(s_new_pin));
            begin_input(PAGE_INIT_CONFIRM);
            break;
        case PAGE_INIT_CONFIRM: {
            esp_err_t err = strcmp(s_new_pin, s_input) == 0
                ? lock_admin_initialize(s_input) : ESP_ERR_INVALID_ARG;
            memset(s_new_pin, 0, sizeof(s_new_pin));
            reset_input();
            if (err == ESP_OK) {
                notice("ADMIN PIN SAVED", "Use PIN in app", PAGE_HOME);
            } else {
                notice("PIN NOT SAVED", "Match and use unique PIN", PAGE_INIT_ADMIN);
            }
            break;
        }

        case PAGE_DOOR_PIN: submit_pin(false); break;
        case PAGE_ADMIN_PIN: submit_pin(true); break;
        case PAGE_NEW_PIN:
            if (s_input_length < 6) {
                reset_input();
                notice("PIN TOO SHORT", "Use 6 to 15 digits", PAGE_NEW_PIN);
                break;
            }
            memcpy(s_new_pin, s_input, sizeof(s_new_pin));
            begin_input(PAGE_CONFIRM_PIN);
            break;
        case PAGE_CONFIRM_PIN: {
            bool same = strcmp(s_new_pin, s_input) == 0;
            esp_err_t status = same ? lock_pin_set(s_input) : ESP_ERR_INVALID_ARG;
            reset_input();
            memset(s_new_pin, 0, sizeof(s_new_pin));
            if (status == ESP_OK) notice("PIN SAVED", "Door password changed", PAGE_ADMIN_MENU);
            else if (!same) notice("PINS DIFFER", "Enter new PIN again", PAGE_NEW_PIN);
            else notice("PIN NOT SAVED", status == ESP_ERR_INVALID_ARG ? "Use distinct door PIN" : "Storage error", PAGE_NEW_PIN);
            break;
        }
        case PAGE_TEMPLATE_ID: {
            unsigned value = 0;
            for (size_t i = 0; i < s_input_length; i++) value = value * 10 + (s_input[i] - '0');
            if (s_input_length == 0 || value > UINT16_MAX) {
                notice("INVALID ID", "Use 0 to 65535", PAGE_TEMPLATE_ID);
                return;
            }
            char message[32];
            s_template_id = (uint16_t)value;
            enter(PAGE_TEMPLATE_CONFIRM);
            snprintf(message, sizeof(message), "ID %u\nC delete  CC back", s_template_id);
            UI_Message(s_menu == 4 ? "REMOVE FINGER" : "REMOVE FACE", message);
            break;
        }
        default: break;
    }
}

static void input_key(char key)
{
    bool login = s_screen == PAGE_DOOR_PIN || s_screen == PAGE_ADMIN_PIN;
    bool initializing = s_screen == PAGE_INIT_ADMIN || s_screen == PAGE_INIT_CONFIRM;
    bool admin = s_screen == PAGE_ADMIN_PIN;
    if (key == '#' || (key == 'D' && s_input_length == 0)) {
        if (login || initializing) home();
        else admin_menu();
        return;
    }
    if (login && (remaining(admin) || s_pin_storage_fault[admin])) return;
    if (key >= '0' && key <= '9' && s_input_length < (s_screen == PAGE_TEMPLATE_ID ? 5 : LOCK_PIN_SIZE - 1)) {
        s_input[s_input_length++] = key;
        s_input[s_input_length] = '\0';
        draw_input();
    } else if (key == 'D' && s_input_length != 0) {
        s_input[--s_input_length] = '\0';
        draw_input();
    } else if (key == 'C' && s_input_length != 0) {
        submit_input();
    }
}

static unsigned move_selection(unsigned value, unsigned count, char key)
{
    if (key == 'A') return (value + count - 1) % count;
    if (key == 'B') return (value + 1) % count;
    return value;
}

static void handle_key_immediate(char key)
{
    if (s_admin_deadline) s_admin_deadline = esp_timer_get_time() + ADMIN_IDLE_US;
    switch (s_screen) {
        case PAGE_HOME:
            if (key == 'A' || key == 'B') {
                s_home = move_selection(s_home, HOME_COUNT, key);
                UI_Menu(s_home);
            } else if (key == 'C') {
                switch (s_home) {
                    case 0:
                        if (lock_pin_configured(false)) begin_input(PAGE_DOOR_PIN);
                        else notice("DOOR PIN UNSET", "Use settings", PAGE_HOME);
                        break;
                    case 1: start_biometric(BIO_FINGER_VERIFY, 0, false); break;
                    case 2: start_biometric(BIO_FACE_VERIFY, 0, false); break;
                    case 3: enter(PAGE_CARD_VERIFY); UI_RFID(); break;
                    case 4:
                        if (lock_pin_configured(true)) begin_input(PAGE_ADMIN_PIN);
                        else if (lock_admin_can_initialize()) begin_input(PAGE_INIT_ADMIN);
                        else notice("ADMIN PIN UNAVAILABLE", "Check credential storage", PAGE_HOME);
                        break;
                }
            }
            break;
        case PAGE_DOOR_PIN:
        case PAGE_ADMIN_PIN:
        case PAGE_NEW_PIN:
        case PAGE_CONFIRM_PIN:
        case PAGE_TEMPLATE_ID:
        case PAGE_INIT_ADMIN:
        case PAGE_INIT_CONFIRM:
            input_key(key);
            break;
        case PAGE_ADMIN_MENU:
            if (key == 'D') home();
            else if (key == 'C') start_admin_action();
            else if (key == 'A' || key == 'B') {
                s_menu = move_selection(s_menu, sizeof(admin_items) / sizeof(admin_items[0]), key);
                admin_menu();
            }
            break;
        case PAGE_DIAGNOSTICS:
            if (key == 'D') admin_menu();
            break;
        case PAGE_DOOR_SETUP:
            if (key == 'D') admin_menu();
            else if (key == 'C') {
                if (door_sensor_set_enabled(!door_sensor_enabled()) == ESP_OK) draw_door_setup();
                else UI_Message("DOOR CONTACT", "Unavailable\nD / CC back");
            }
            break;
        case PAGE_CARD_ADD:
            if (key == 'D') admin_menu();
            break;
        case PAGE_CARD_LIST: {
            const char *cards[LOCK_CARD_CAPACITY];
            unsigned count = lock_card_list(cards);
            if (key == 'D') admin_menu();
            else if (count && key == 'C') {
                memcpy(s_uid, cards[s_card_index], sizeof(s_uid));
                char message[48];
                snprintf(message, sizeof(message), "%s\nC delete  CC back", s_uid);
                enter(PAGE_CARD_DELETE);
                UI_Message("REMOVE CARD?", message);
            } else if (count && (key == 'A' || key == 'B')) {
                s_card_index = move_selection(s_card_index, count, key);
                draw_cards();
            }
            break;
        }
        case PAGE_CARD_DELETE:
            if (key == 'D') { enter(PAGE_CARD_LIST); draw_cards(); }
            else if (key == 'C') {
                esp_err_t err = lock_card_set(s_uid, false);
                notice(err == ESP_OK ? "CARD REMOVED" : "DELETE FAILED", "", PAGE_ADMIN_MENU);
            }
            break;
        case PAGE_TEMPLATE_CONFIRM:
            if (key == 'D') admin_menu();
            else if (key == 'C') {
                if (s_bio_busy) {
                    notice("MODULE BUSY", "Try again", PAGE_ADMIN_MENU);
                } else if (s_menu == 6 && lock_face_set(s_template_id, false) != ESP_OK) {
                    notice("DELETE FAILED", "Storage error", PAGE_ADMIN_MENU);
                } else {
                    start_biometric(s_menu == 4 ? BIO_FINGER_DELETE : BIO_FACE_DELETE, s_template_id, true);
                }
            }
            break;
        case PAGE_CARD_VERIFY:
        case PAGE_VERIFY:
            if (key == 'D') home();
            break;
        case PAGE_AUDIT: {
            lock_record_t next;
            if (key == 'D') admin_menu();
            else if (key == 'A' && s_log_index > 0) { s_log_index--; draw_audit(); }
            else if (key == 'B' && lock_log_read(s_log_index + 1, &next)) { s_log_index++; draw_audit(); }
            break;
        }
        case PAGE_PHONE_CARD:
        case PAGE_PHONE_BIOMETRIC:
            if (key == 'D' && s_phone_active &&
                (s_screen == PAGE_PHONE_CARD || s_op == BIO_FINGER_VERIFY || s_op == BIO_FACE_VERIFY)) {
                phone_reply(&s_phone_job, PHONE_CANCELLED, NULL, 0);
                s_phone_active = false;
                home();
            }
            break;
        case PAGE_BIO_ADMIN:
        case PAGE_NOTICE:
            break;
        case PAGE_WIFI_SETUP:
            if (key == 'D' || key == '#') home();
            break;
    }
}

static void handle_back(void)
{
    if (s_admin_deadline) s_admin_deadline = esp_timer_get_time() + ADMIN_IDLE_US;
    switch (s_screen) {
        case PAGE_NEW_PIN:
        case PAGE_DIAGNOSTICS:
        case PAGE_DOOR_SETUP:
        case PAGE_CONFIRM_PIN:
        case PAGE_TEMPLATE_ID:
        case PAGE_TEMPLATE_CONFIRM:
        case PAGE_CARD_ADD:
        case PAGE_CARD_LIST:
        case PAGE_BIO_ADMIN:
        case PAGE_AUDIT:
            // A running module request stays busy until its response arrives.
            admin_menu();
            break;
        case PAGE_CARD_DELETE:
            enter(PAGE_CARD_LIST);
            draw_cards();
            break;
        case PAGE_NOTICE:
            if (s_notice_target == PAGE_HOME) home();
            else if (s_notice_target == PAGE_ADMIN_MENU) admin_menu();
            else begin_input(s_notice_target);
            break;
        case PAGE_DOOR_PIN:
        case PAGE_ADMIN_PIN:
        case PAGE_INIT_ADMIN:
        case PAGE_INIT_CONFIRM:
            home();
            break;
        default:
            handle_key_immediate('D');
            break;
    }
}

static void flush_pending_c(void)
{
    if (s_c_pending) {
        s_c_pending = false;
        handle_key_immediate('C');
    }
}

static void handle_key(char key)
{
    if (key == 'C') {
        int64_t now = esp_timer_get_time();
        if (s_c_pending && now <= s_c_deadline) {
            s_c_pending = false;
            handle_back();
        } else {
            flush_pending_c();
            s_c_pending = true;
            s_c_deadline = esp_timer_get_time() + C_DOUBLE_PRESS_US;
        }
        return;
    }
    flush_pending_c();
    handle_key_immediate(key);
}

static void handle_biometric(const app_event_t *event)
{
    if (!s_bio_busy || event->token != s_bio_token) return;
    s_bio_busy = false;
    if (s_screen == PAGE_DIAGNOSTICS) {
        s_diag_finger = event->status == ESP_OK ? "Template matched" :
                        event->status == ESP_ERR_TIMEOUT ? "Read timed out" : "No confirmed match";
        draw_diagnostics(lock_diag_snapshot());
        return;
    }
    if (s_screen == PAGE_PHONE_BIOMETRIC && s_phone_active) {
        phone_biometric_result(event);
        return;
    }
    bool ok = event->status == ESP_OK;
    if (ok && s_screen != PAGE_BIO_ADMIN &&
        (s_op == BIO_FINGER_ENROLL || s_op == BIO_FACE_ENROLL)) {
        discard_enrollment(s_op, event->id);
        return;
    }
    if (s_screen == PAGE_VERIFY) {
        lock_method_t method = s_op == BIO_FACE_VERIFY ? LOG_FACE : LOG_FINGER;
        if (ok && (method != LOG_FACE || lock_face_allowed(event->id))) {
            open_lock(method);
        } else {
            bool timeout = event->status == ESP_ERR_TIMEOUT;
            lock_log_append(method, timeout ? RESULT_TIMEOUT : RESULT_FAIL);
            notice(method == LOG_FACE ? "FACE DENIED" : "FINGER DENIED",
                   timeout ? "Module/input timeout" : "No authorized match", PAGE_HOME);
        }
    } else if (s_screen == PAGE_BIO_ADMIN) {
        char message[28];
        snprintf(message, sizeof(message), "Template ID %u", event->id);
        s_admin_deadline = esp_timer_get_time() + ADMIN_IDLE_US;
        if (s_op == BIO_FACE_ENROLL && ok && lock_face_set(event->id, true) != ESP_OK) {
            notice("FACE NOT AUTHORIZED", message, PAGE_ADMIN_MENU);
            discard_enrollment(BIO_FACE_ENROLL, event->id);
        } else if (ok) {
            bool enrolled = s_op == BIO_FACE_ENROLL || s_op == BIO_FINGER_ENROLL;
            notice(enrolled ? "ENROLL SUCCESS" : "TEMPLATE REMOVED", message, PAGE_ADMIN_MENU);
        } else {
            notice("MODULE ACTION FAILED", event->status == ESP_ERR_TIMEOUT ? "Timeout" : "Check module", PAGE_ADMIN_MENU);
        }
    }
}


static bool phone_admin(const phone_request_t *request)
{
    return s_phone_admin == request->connection && esp_timer_get_time() < s_phone_admin_until;
}

static phone_status_t result_from_error(esp_err_t err)
{
    switch (err) {
        case ESP_OK: return PHONE_OK;
        case ESP_ERR_TIMEOUT: return PHONE_TIMEOUT;
        case ESP_ERR_NOT_FOUND: return PHONE_NOT_FOUND;
        case ESP_ERR_INVALID_ARG: return PHONE_INVALID;
        default: return PHONE_ERROR;
    }
}

static void put_u32(uint8_t *out, uint32_t value)
{
    for (unsigned i = 0; i < 4; i++) out[i] = (uint8_t)(value >> (8 * i));
}

static void finish_phone(phone_status_t status, const uint8_t *data, uint8_t length)
{
    phone_reply(&s_phone_job, status, data, length);
    s_phone_active = false;
    home();
}

static void phone_biometric_result(const app_event_t *event)
{
    bool verification = s_op == BIO_FINGER_VERIFY || s_op == BIO_FACE_VERIFY;
    bool ok = event->status == ESP_OK;
    if (verification) {
        lock_method_t method = s_op == BIO_FACE_VERIFY ? LOG_FACE : LOG_FINGER;
        if (!phone_request_active(&s_phone_job)) {
            s_phone_active = false;
            home();
            return;
        }
        if (ok && (s_op != BIO_FACE_VERIFY || lock_face_allowed(event->id))) {
            finish_phone(actuate_lock(method), NULL, 0);
        } else {
            bool timeout = event->status == ESP_ERR_TIMEOUT;
            lock_log_append(method, timeout ? RESULT_TIMEOUT : RESULT_FAIL);
            finish_phone(timeout ? PHONE_TIMEOUT : PHONE_DENIED, NULL, 0);
        }
        return;
    }
    esp_err_t err = event->status;
    if (ok && (s_op == BIO_FACE_ENROLL || s_op == BIO_FINGER_ENROLL) &&
        !phone_request_active(&s_phone_job)) {
        finish_phone(PHONE_CANCELLED, NULL, 0);
        discard_enrollment(s_op, event->id);
        return;
    }
    if (ok && s_op == BIO_FACE_ENROLL) {
        err = lock_face_set(event->id, true);
        if (err != ESP_OK) {
            const uint8_t id[] = {(uint8_t)event->id, (uint8_t)(event->id >> 8)};
            finish_phone(result_from_error(err), id, sizeof(id));
            discard_enrollment(BIO_FACE_ENROLL, event->id);
            return;
        }
    }
    const uint8_t id[] = {(uint8_t)event->id, (uint8_t)(event->id >> 8)};
    finish_phone(result_from_error(err), id, sizeof(id));
}

static void start_phone_biometric(const phone_request_t *request, biometric_op_t op, uint16_t id)
{
    if (s_bio_busy || !biometric_request(op, id, ++s_bio_token)) {
        phone_reply(request, PHONE_BUSY, NULL, 0);
        return;
    }
    s_bio_busy = true;
    s_op = op;
    s_phone_job = *request;
    s_phone_active = true;
    enter(PAGE_PHONE_BIOMETRIC);
    switch (op) {
        case BIO_FINGER_VERIFY: UI_Message("PLACE FINGER", "Phone / CC back"); break;
        case BIO_FACE_VERIFY: UI_Message("LOOK AT CAMERA", "Phone / CC back"); break;
        case BIO_FINGER_ENROLL: UI_Message("ADD FINGERPRINT", "Press and lift 3x"); break;
        case BIO_FACE_ENROLL: UI_Message("ADD FACE", "Look straight ahead"); break;
        default: UI_Message("REMOVING TEMPLATE", "Please wait"); break;
    }
}

static bool phone_pin(const phone_request_t *req, char pin[LOCK_PIN_SIZE])
{
    if (req->size == 0 || req->size >= LOCK_PIN_SIZE) return false;
    for (uint8_t i = 0; i < req->size; i++) {
        if (req->data[i] < '0' || req->data[i] > '9') return false;
    }
    memcpy(pin, req->data, req->size);
    pin[req->size] = '\0';
    return true;
}

static void phone_card_request(const phone_request_t *req)
{
    if (req->command == PHONE_CARD_AT) {
        const char *cards[LOCK_CARD_CAPACITY];
        unsigned count = lock_card_list(cards);
        if (req->size != 1 || req->data[0] >= count) {
            phone_reply(req, req->size != 1 ? PHONE_INVALID : PHONE_NOT_FOUND, NULL, 0);
            return;
        }
        const char *uid = cards[req->data[0]];
        uint8_t data[10];
        uint8_t length = (uint8_t)(strlen(uid) / 2);
        for (uint8_t i = 0; i < length; i++) {
            unsigned value;
            if (sscanf(uid + 2 * i, "%2x", &value) != 1) {
                phone_reply(req, PHONE_ERROR, NULL, 0);
                return;
            }
            data[i] = (uint8_t)value;
        }
        phone_reply(req, PHONE_OK, data, length);
        return;
    }

    if (req->size != 4 && req->size != 7 && req->size != 10) {
        phone_reply(req, PHONE_INVALID, NULL, 0);
        return;
    }
    static const char hex[] = "0123456789ABCDEF";
    char uid[LOCK_UID_SIZE] = {0};
    for (uint8_t i = 0; i < req->size; i++) {
        uid[2 * i] = hex[req->data[i] >> 4];
        uid[2 * i + 1] = hex[req->data[i] & 15];
    }
    phone_reply(req, result_from_error(lock_card_set(uid, false)), NULL, 0);
}

static void handle_phone(const phone_request_t *req)
{
    if (!phone_request_active(req)) return;
    if (req->command == PHONE_STATE && req->size == 0) {
        uint8_t door = door_sensor_state();
        uint8_t state[8] = {
            (phone_admin(req) ? 1 : 0) | (lock_pin_configured(false) ? 2 : 0) |
            (lock_pin_configured(true) ? 4 : 0) | (door ? 8 : 0) |
            (door == 2 ? 16 : 0) | PHONE_STATE_CAN_CHECK_PIN |
            (door == 2 && door_sensor_ajar() ? PHONE_STATE_DOOR_AJAR : 0),
            (uint8_t)remaining(false), (uint8_t)remaining(true), s_tamper_level,
        };
        put_u32(state + 4, (uint32_t)(esp_timer_get_time() / 1000000));
        phone_reply(req, PHONE_OK, state, sizeof(state));
        return;
    }
    if (req->command == PHONE_LAST_OPEN && req->size == 0) {
        lock_record_t record;
        for (unsigned i = 0; lock_log_read(i, &record); ++i) {
            if (record.method != LOG_DOOR || record.result != 2) continue;
            uint8_t data[12];
            put_u32(data, record.boot);
            put_u32(data + 4, record.seconds);
            put_u32(data + 8, record.epoch);
            phone_reply(req, PHONE_OK, data, sizeof(data));
            return;
        }
        phone_reply(req, PHONE_NOT_FOUND, NULL, 0);
        return;
    }
    if (req->command == PHONE_ADMIN_LOGOUT && req->size == 0) {
        if (phone_admin(req)) s_phone_admin_until = 0;
        phone_reply(req, PHONE_OK, NULL, 0);
        return;
    }
    if (req->command >= PHONE_SET_PIN && req->command <= PHONE_LOG_V2) {
        if (!phone_admin(req)) {
            phone_reply(req, PHONE_ADMIN_REQUIRED, NULL, 0);
            return;
        }
        s_phone_admin_until = esp_timer_get_time() + ADMIN_IDLE_US;
    }
    if ((req->command == PHONE_LOG_AT || req->command == PHONE_LOG_V2) && req->size == 1) {
        lock_record_t record;
        if (!lock_log_read(req->data[0], &record)) {
            phone_reply(req, PHONE_NOT_FOUND, NULL, 0);
            return;
        }
        uint8_t data[17];
        put_u32(data, record.sequence);
        put_u32(data + 4, record.boot);
        put_u32(data + 8, record.seconds);
        if (req->command == PHONE_LOG_V2) {
            put_u32(data + 12, record.epoch);
            data[16] = (record.method << 4) | (record.result & 15);
            phone_reply(req, PHONE_OK, data, sizeof(data));
        } else {
            data[12] = record.method;
            data[13] = record.result;
            phone_reply(req, PHONE_OK, data, 14);
        }
        return;
    }
    if (s_screen != PAGE_HOME || s_phone_active) {
        phone_reply(req, PHONE_BUSY, NULL, 0);
        return;
    }
    switch (req->command) {
        case PHONE_UNLOCK_PIN:
        case PHONE_CHECK_PIN:
        case PHONE_ADMIN_LOGIN:
        case PHONE_SET_PIN: {
            char pin[LOCK_PIN_SIZE];
            if (!phone_pin(req, pin)) break;
            if (req->command == PHONE_SET_PIN) {
                phone_reply(req, result_from_error(lock_pin_set(pin)), NULL, 0);
                return;
            }
            bool admin = req->command == PHONE_ADMIN_LOGIN;
            if (admin) s_phone_admin_until = 0;
            lock_method_t method = admin ? LOG_ADMIN : req->bluetooth ? LOG_BLE : LOG_LAN;
            phone_status_t status = check_pin(pin, method);
            if (status == PHONE_OK && admin) {
                s_phone_admin = req->connection;
                s_phone_admin_until = esp_timer_get_time() + ADMIN_IDLE_US;
            } else if (status == PHONE_OK && req->command == PHONE_UNLOCK_PIN) {
                status = phone_request_active(req) ? open_lock(method) : PHONE_CANCELLED;
            } else if (status == PHONE_DENIED && req->command == PHONE_UNLOCK_PIN) {
                Lock_WrongPassword();
            }
            uint8_t seconds = (uint8_t)remaining(admin);
            phone_reply(req, status, &seconds, 1);
            return;
        }
        case PHONE_VERIFY_CARD:
        case PHONE_ADD_CARD:
            if (req->size != 0) break;
            s_phone_job = *req;
            s_phone_active = true;
            s_phone_deadline = esp_timer_get_time() + 15000000LL;
            enter(PAGE_PHONE_CARD);
            UI_Message(req->command == PHONE_ADD_CARD ? "ADD CARD" : "VERIFY CARD", "Tap card / CC back");
            return;
        case PHONE_CARD_AT:
        case PHONE_REMOVE_CARD:
            phone_card_request(req);
            return;
        case PHONE_VERIFY_FINGER:
        case PHONE_VERIFY_FACE:
        case PHONE_ENROLL_FINGER:
        case PHONE_ENROLL_FACE: {
            if (req->size != 0) break;
            biometric_op_t op = req->command == PHONE_VERIFY_FINGER ? BIO_FINGER_VERIFY :
                req->command == PHONE_VERIFY_FACE ? BIO_FACE_VERIFY :
                req->command == PHONE_ENROLL_FINGER ? BIO_FINGER_ENROLL : BIO_FACE_ENROLL;
            start_phone_biometric(req, op, 0);
            return;
        }
        case PHONE_DELETE_FINGER:
        case PHONE_DELETE_FACE: {
            if (req->size != 2) break;
            uint16_t id = (uint16_t)(req->data[0] | (req->data[1] << 8));
            if (s_bio_busy) {
                phone_reply(req, PHONE_BUSY, NULL, 0);
            } else if (req->command == PHONE_DELETE_FACE && lock_face_set(id, false) != ESP_OK) {
                phone_reply(req, PHONE_ERROR, NULL, 0);
            } else {
                start_phone_biometric(req, req->command == PHONE_DELETE_FACE ? BIO_FACE_DELETE : BIO_FINGER_DELETE, id);
            }
            return;
        }
        default: break;
    }
    phone_reply(req, PHONE_INVALID, NULL, 0);
}

void FSM_Init(void)
{
    for (int i = 0; i < 2; i++) {
        s_failures[i] = lock_failures(i);
        if (s_failures[i] >= MAX_PIN_FAILURES) s_locked_until[i] = esp_timer_get_time() + LOCKOUT_US;
    }
    home();
}

void FSM_Tick(void)
{
    if (s_c_pending && esp_timer_get_time() >= s_c_deadline) flush_pending_c();
    if (s_ota_reboot && s_screen == PAGE_HOME && !s_phone_active && door_sensor_state() != 2) {
        esp_restart();
    }
    int64_t now = esp_timer_get_time();
    if (s_screen == PAGE_DIAGNOSTICS && now >= s_diag_sample_at) {
        s_diag_sample_at = now + 500000;
        uint32_t flags = lock_diag_snapshot();
        if (flags != s_diag_previous) draw_diagnostics(flags);
    }
    if (s_screen == PAGE_WIFI_SETUP) {
        char code[LOCK_SETUP_CODE_SIZE];
        if (lock_wifi_setup_code(code)) {
            if (!s_wifi_code_shown) {
                UI_WifiSetup(code);
                s_wifi_code_shown = true;
            }
        } else if (s_wifi_code_shown || now - s_entered >= 10000000LL) {
            if (s_wifi_code_shown) home();
            else notice("WI-FI SETUP", "Hotspot unavailable", PAGE_HOME);
        }
    }
    if ((s_screen == PAGE_INIT_ADMIN || s_screen == PAGE_INIT_CONFIRM) &&
        now - s_entered >= ADMIN_IDLE_US) {
        home();
    } else if (s_screen == PAGE_PHONE_CARD && s_phone_active &&
               (now >= s_phone_deadline || !phone_request_active(&s_phone_job))) {
        if (s_phone_job.command == PHONE_VERIFY_CARD) lock_log_append(LOG_CARD, RESULT_TIMEOUT);
        finish_phone(PHONE_TIMEOUT, NULL, 0);
    } else if (s_screen == PAGE_PHONE_BIOMETRIC && s_phone_active &&
               (s_op == BIO_FINGER_VERIFY || s_op == BIO_FACE_VERIFY) &&
               !phone_request_active(&s_phone_job)) {
        s_phone_active = false;
        home();
    }
    for (int i = 0; i < 2; i++) {
        if (s_locked_until[i] && now >= s_locked_until[i]) {
            s_locked_until[i] = 0;
            s_failures[i] = 0;
            if (lock_failures_set(i, 0) != ESP_OK) s_pin_storage_fault[i] = true;
        }
    }
    if (s_admin_deadline && now >= s_admin_deadline && s_screen != PAGE_BIO_ADMIN) {
        home();
    } else if (s_screen == PAGE_NOTICE && now >= s_notice_until) {
        if (s_notice_target == PAGE_HOME) home();
        else if (s_notice_target == PAGE_ADMIN_MENU) admin_menu();
        else begin_input(s_notice_target);
    } else if ((s_screen == PAGE_DOOR_PIN || s_screen == PAGE_ADMIN_PIN) &&
               remaining(s_screen == PAGE_ADMIN_PIN) != s_display_seconds &&
               !s_pin_storage_fault[s_screen == PAGE_ADMIN_PIN]) {
        draw_input();
    }
}

static void handle_network_unlock(const net_unlock_t *request)
{
    phone_status_t status;
    if (esp_timer_get_time() >= request->expires_at) {
        status = PHONE_CANCELLED;
    } else if (s_screen != PAGE_HOME || s_phone_active) {
        status = PHONE_BUSY;
    } else if (request->maintenance) {
        status = lock_ota_supported() ? check_pin(request->pin, LOG_ADMIN) : PHONE_NOT_CONFIGURED;
        if (status == PHONE_OK && esp_timer_get_time() >= request->expires_at) status = PHONE_CANCELLED;
    } else {
        lock_method_t method = request->source == NET_LAN ? LOG_LAN : LOG_REMOTE;
        status = check_pin(request->pin, method);
        if (status == PHONE_OK) {
            if (esp_timer_get_time() < request->expires_at) status = open_lock(method);
            else status = PHONE_CANCELLED;
        }
    }
    net_unlock_reply(request, status, (uint8_t)remaining(request->maintenance));
}

void FSM_HandleEvent(const app_event_t *event)
{
    if (event->type == EVT_OTA_REBOOT) {
        s_ota_reboot = true;
        return;
    }
    if (event->type == EVT_DOOR) {
        lock_log_append_at(LOG_DOOR, event->level, event->timestamp);
        return;
    }
    if (event->type == EVT_NET_UNLOCK) {
        handle_network_unlock(&event->net);
        return;
    }
    if (event->type == EVT_PHONE) {
        handle_phone(&event->phone);
        return;
    }
    if (event->type == EVT_VIBRATION) {
        s_tamper_level = event->level;
        lock_log_append_at(LOG_TAMPER, event->level, event->timestamp);
        return;
    }
    if (event->type == EVT_BIOMETRIC) {
        handle_biometric(event);
        return;
    }
    if (event->timestamp < s_entered) return;
    bool idle = s_screen == PAGE_HOME && !s_phone_active && !s_bio_busy && !s_c_pending &&
                !s_ota_reboot;
    switch (event->type) {
        case EVT_KEY: handle_key(event->key); break;
        case EVT_FINGER_TOUCH:
            if (idle) start_biometric(BIO_FINGER_VERIFY, 0, false);
            else if (s_screen == PAGE_DIAGNOSTICS && !s_bio_busy &&
                     biometric_request(BIO_FINGER_VERIFY, 0, ++s_bio_token)) {
                s_op = BIO_FINGER_VERIFY;
                s_bio_busy = true;
                s_diag_finger = "Reading...";
                draw_diagnostics(lock_diag_snapshot());
            }
            break;
        case EVT_FACE_MATCH:
#if CONFIG_LOCK_USB_CAMERA
            if (event->token != usb_face_stream_generation()) break;
#endif
            if (idle && event->status == ESP_OK && event->observed_at >= s_entered &&
                event->observed_at <= event->timestamp &&
                esp_timer_get_time() - event->observed_at <= 2000000LL && lock_face_allowed(event->id))
                open_lock(LOG_FACE);
            break;
        case EVT_CARD:
            if (s_screen == PAGE_DIAGNOSTICS) {
                s_diag_card = lock_card_allowed(event->uid) ? "Read, authorized" : "Read, not authorized";
                draw_diagnostics(lock_diag_snapshot());
            } else if (s_screen == PAGE_PHONE_CARD && s_phone_active && phone_request_active(&s_phone_job)) {
                if (s_phone_job.command == PHONE_ADD_CARD) {
                    finish_phone(result_from_error(lock_card_set(event->uid, true)), NULL, 0);
                } else if (lock_card_allowed(event->uid)) {
                    finish_phone(actuate_lock(LOG_CARD), NULL, 0);
                } else {
                    lock_log_append(LOG_CARD, RESULT_FAIL);
                    finish_phone(PHONE_DENIED, NULL, 0);
                }
            } else if (s_screen == PAGE_CARD_ADD) {
                esp_err_t err = lock_card_set(event->uid, true);
                notice(err == ESP_OK ? "CARD SAVED" : "CARD NOT SAVED",
                       err == ESP_OK ? event->uid : "List full or I/O error", PAGE_ADMIN_MENU);
            } else if (idle || s_screen == PAGE_CARD_VERIFY) {
                if (lock_card_allowed(event->uid)) open_lock(LOG_CARD);
                else {
                    lock_log_append(LOG_CARD, RESULT_FAIL);
                    notice("CARD DENIED", "Card not authorized", PAGE_HOME);
                }
            }
            break;
        default: break;
    }
}


