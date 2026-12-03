#define main original_fsm_main
#include "test_app_fsm.c"
#undef main

uint32_t usb_face_stream_generation(void) { return 0; }

static int test_idle_credentials(void)
{
    reset_case();
    app_event_t card = {.type = EVT_CARD, .timestamp = now_us, .uid = "AABBCCDD"};
    FSM_HandleEvent(&card);
    CHECK(open_count == 0 && s_screen == PAGE_NOTICE);
    dismiss_notice();
    card_allowed = true;
    card.timestamp = now_us;
    FSM_HandleEvent(&card);
    CHECK(open_count == 1 && logs[log_count - 1].method == LOG_CARD);

    s_home = 3;  // The cursor can point to RFID while a finger is presented.
    app_event_t touch = {.type = EVT_FINGER_TOUCH, .timestamp = now_us};
    FSM_HandleEvent(&touch);
    CHECK(s_screen == PAGE_VERIFY && bio_calls[0].op == BIO_FINGER_VERIFY);
    FSM_HandleEvent(&card);
    CHECK(open_count == 1);
    latest_biometric_result(7, ESP_OK);
    CHECK(open_count == 2 && logs[log_count - 1].method == LOG_FINGER);
    FSM_HandleEvent(&touch);
    latest_biometric_result(7, ESP_FAIL);
    CHECK(open_count == 2);

    reset_case();
    app_event_t face = {.type = EVT_FACE_MATCH, .status = ESP_OK, .id = 42,
                        .timestamp = now_us, .observed_at = now_us};
    FSM_HandleEvent(&face);
    CHECK(open_count == 0);
    faces[42] = true;
    enter(PAGE_ADMIN_MENU);
    FSM_HandleEvent(&face);
    FSM_HandleEvent(&touch);
    FSM_HandleEvent(&card);
    CHECK(open_count == 0 && !s_bio_busy);
    now_us++;
    home();
    face.timestamp = now_us;
    FSM_HandleEvent(&face);
    CHECK(open_count == 0);  // Stale inference completed after returning home.
    face.observed_at = now_us;
    FSM_HandleEvent(&face);
    CHECK(open_count == 1 && logs[0].method == LOG_FACE);
    return 0;
}

static int test_camera_fingerprint_and_phone_unlock(void)
{
    reset_case();
    phone_request(PHONE_VERIFY_FINGER, NULL, 0);
    CHECK(bio_count == 1 && s_bio_busy && s_phone_active);
    latest_biometric_result(7, ESP_OK);
    CHECK(phone_status == PHONE_OK && open_count == 1);

    reset_case();
    CHECK(login_admin() == 0);
    s_menu = 3;
    key('C');
    CHECK(s_screen == PAGE_BIO_ADMIN && bio_calls[0].op == BIO_FINGER_ENROLL);
    latest_biometric_result(7, ESP_ERR_TIMEOUT);
    CHECK(!s_bio_busy && open_count == 0);
    return 0;
}

static int test_bluetooth_pin_uses_existing_authorization(void)
{
    reset_case();
    phone_request_t req = {.command = PHONE_UNLOCK_PIN, .size = 6, .bluetooth = true};
    memcpy(req.data, "111111", 6);
    handle_phone(&req);
    CHECK(open_count == 0 && phone_status == PHONE_DENIED);
    memcpy(req.data, "123456", 6);
    phone_active = false;
    handle_phone(&req);
    CHECK(open_count == 0);
    phone_active = true;
    handle_phone(&req);
    CHECK(open_count == 1 && phone_status == PHONE_OK && logs[log_count - 1].method == LOG_BLE);
    return 0;
}

static int test_diagnostics_never_actuates_and_door_status_is_separate(void)
{
    reset_case();
    CHECK(login_admin() == 0);
    s_menu = 9;
    key('C');
    CHECK(s_screen == PAGE_DIAGNOSTICS && strstr(ui_message, "No frames"));
    app_event_t card = {.type = EVT_CARD, .timestamp = now_us, .uid = "AABBCCDD"};
    FSM_HandleEvent(&card);
    CHECK(strstr(ui_message, "Read, not authorized"));
    card_allowed = true;
    FSM_HandleEvent(&card);
    CHECK(strstr(ui_message, "Read, authorized"));

    app_event_t finger = {.type = EVT_FINGER_TOUCH, .timestamp = now_us};
    FSM_HandleEvent(&finger);
    CHECK(s_bio_busy && bio_calls[0].op == BIO_FINGER_VERIFY);
    latest_biometric_result(1, ESP_OK);
    CHECK(strstr(ui_message, "Template matched") && open_count == 0);
    key('D');
    CHECK(s_screen == PAGE_ADMIN_MENU);

    contact_ajar = true;
    phone_request(PHONE_STATE, NULL, 0);
    CHECK(phone_status == PHONE_OK && phone_reply_size == 8);
    CHECK((phone_reply_data[0] & (8 | 16 | PHONE_STATE_DOOR_AJAR)) ==
          (8 | 16 | PHONE_STATE_DOOR_AJAR));
    CHECK(open_count == 0);
    return 0;
}

int main(void)
{
    int (*tests[])(void) = {
        test_idle_credentials,
        test_face_authorization_and_timeout,
        test_cancel_and_stale_token,
        test_local_enroll_storage_failure_compensates,
        test_phone_enroll_storage_failure_compensates,
        test_delete_failure_stays_revoked,
        test_camera_fingerprint_and_phone_unlock,
        test_bluetooth_pin_uses_existing_authorization,
        test_diagnostics_never_actuates_and_door_status_is_separate,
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
    for (size_t i = 0; i < sizeof(tests) / sizeof(tests[0]); ++i)
        if (tests[i]()) return 1;
    printf("camera_fsm: %zu tests passed\n", sizeof(tests) / sizeof(tests[0]));
    return 0;
}
