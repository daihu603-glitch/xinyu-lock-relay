#include "rfid_app.h"
#include "pins.h"
#include "app_event.h"
#include "lock_diag.h"

#include "rc522.h"
#include "driver/rc522_spi.h"
#include "rc522_picc.h"
#include "esp_check.h"
#include "esp_log.h"

#define TAG "RFID"

// rc522 4.0.1 exports the driver destructor but omits it from the public header.
extern esp_err_t rc522_driver_destroy(rc522_driver_handle_t driver);

static void on_picc_state_changed(void *arg, esp_event_base_t base,
                                  int32_t event_id, void *data)
{
    (void)arg;
    (void)base;
    (void)event_id;
    const rc522_picc_state_changed_event_t *change = data;
    const rc522_picc_t *picc = change->picc;
    if (picc->state != RC522_PICC_STATE_ACTIVE) return;

    const rc522_picc_uid_t *uid = &picc->uid;
    if (uid->length != 4 && uid->length != 7 && uid->length != 10) return;
    static const char hex[] = "0123456789ABCDEF";
    app_event_t event = {.type = EVT_CARD};
    for (size_t i = 0; i < uid->length; i++) {
        event.uid[2 * i] = hex[uid->value[i] >> 4];
        event.uid[2 * i + 1] = hex[uid->value[i] & 0x0F];
    }
    AppEvent_Send(&event);
}

void Rfid_Start(void)
{
    rc522_driver_handle_t driver = NULL;
    rc522_handle_t scanner = NULL;
    esp_err_t ret;
    const rc522_spi_config_t driver_cfg = {
        // Reuse the LCD's SPI2 bus with a separate chip select.
        .host_id = SPI2_HOST,
        .dev_config = {.spics_io_num = RFID_CS},
        .rst_io_num = RFID_RST,
    };

    ESP_GOTO_ON_ERROR(rc522_spi_create(&driver_cfg, &driver), failed, TAG, "create SPI driver");
    // The SPI driver rolls back its own installation on failure.
    ESP_GOTO_ON_ERROR(rc522_driver_install(driver), destroy_driver, TAG, "install SPI device");

    const rc522_config_t scanner_cfg = {.driver = driver};
    ESP_GOTO_ON_ERROR(rc522_create(&scanner_cfg, &scanner), uninstall_driver, TAG, "create scanner");
    ESP_GOTO_ON_ERROR(rc522_register_events(scanner, RC522_EVENT_PICC_STATE_CHANGED,
                                           on_picc_state_changed, NULL),
                      destroy_scanner, TAG, "register card events");
    ESP_GOTO_ON_ERROR(rc522_start(scanner), destroy_scanner, TAG, "start scanner");
    lock_diag_mark(DIAG_RFID_READER, true);
    ESP_LOGI(TAG, "started on SPI2 (CS=GPIO%d RST=GPIO%d)", RFID_CS, RFID_RST);
    return;

destroy_scanner:
    ESP_RETURN_VOID_ON_ERROR(rc522_destroy(scanner), TAG, "destroy scanner");
uninstall_driver:
    ESP_RETURN_VOID_ON_ERROR(rc522_driver_uninstall(driver), TAG, "uninstall SPI device");
destroy_driver:
    ESP_RETURN_VOID_ON_ERROR(rc522_driver_destroy(driver), TAG, "destroy SPI driver");
failed:
    ESP_LOGW(TAG, "Reader unavailable: %s", esp_err_to_name(ret));
}
