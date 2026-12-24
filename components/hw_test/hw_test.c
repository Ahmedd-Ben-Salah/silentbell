#include "esp_console.h"
#include "esp_log.h"
#include "hw_test.h"

static const char *TAG = "hw_test";

void hw_test_start(void)
{
    esp_console_repl_t *repl = NULL;
    esp_console_repl_config_t repl_cfg = ESP_CONSOLE_REPL_CONFIG_DEFAULT();
    repl_cfg.prompt = "hw_test>";
    repl_cfg.max_cmdline_length = 1024;
    esp_console_dev_uart_config_t uart_cfg = ESP_CONSOLE_DEV_UART_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_console_new_repl_uart(&uart_cfg, &repl_cfg, &repl));

    const esp_console_cmd_t cmds[] = {
        { .command = "led", .help = "RGB test: R, G, B 1 s each then fade. Args: [inv]", .func = hw_led_cmd },
        { .command = "pin", .help = "Identify wiring: each listed GPIO blinks 1, 2, 3... times. Args: [gpio...]", .func = hw_pin_cmd },
        { .command = "rgb", .help = "Set LED duty 0-255 and hold. Args: <r> <g> <b> [inv]", .func = hw_rgb_cmd },
        { .command = "motor", .help = "Motor test: 3 pulses 100%, 3 pulses 50%. Args: [duty ms]", .func = hw_motor_cmd },
        { .command = "mic", .help = "Sample MAX9814 on ADC1 at 8 kHz, print min/max/mean/RMS in mV. Args: [ms] [g1|g2|g3] [pu|pd]", .func = hw_mic_cmd },
        { .command = "wake", .help = "Watch blue sound sensor on GPIO 19 (pull-up on), one line per debounced event. Args: [seconds] [nopu] [volt] [g3|g14|g19|g42]", .func = hw_wake_cmd },
        { .command = "btn", .help = "Button on GPIO 21, pull-up, 30 ms debounce. Args: [seconds]", .func = hw_btn_cmd },
        { .command = "cam", .help = "Init OV3660, print PID, capture 3 QVGA JPEG frames. Args: [dump]", .func = hw_cam_cmd },
        { .command = "df", .help = "LittleFS usage", .func = hw_df_cmd },
        { .command = "cfg", .help = "Show config. Args: [all] | set <a.b.c> <value> | reset | reload | file", .func = hw_cfg_cmd },
        { .command = "hist", .help = "Show last history lines. Args: [n] | add <class> <detail> | fill <n> | clear", .func = hw_hist_cmd },
        { .command = "aud", .help = "Continuous ADC audio. Args: start | stop | rate [s] | stat [n] | fft [n] | live [s] | dump | mute [ms]", .func = hw_aud_cmd },
        { .command = "det", .help = "Detector + alerts. Args: start | stop | stat | run [s] [v] | alert <class> | quiet", .func = hw_det_cmd },
        { .command = "net", .help = "Network status. Args: [state]", .func = hw_net_cmd },
        { .command = "sign", .help = "Gesture images and YOLO. Args: list | put <name> <offset> <b64> | run <name> | do <name> | rm <name> | mem", .func = hw_sign_cmd },
        { .command = "pwr", .help = "Power. Args: cause | deep [s] | night [s]", .func = hw_pwr_cmd },
    };
    for (size_t i = 0; i < sizeof(cmds) / sizeof(cmds[0]); i++) {
        ESP_ERROR_CHECK(esp_console_cmd_register(&cmds[i]));
    }
    ESP_ERROR_CHECK(esp_console_register_help_command());
    ESP_LOGI(TAG, "ready");
    ESP_ERROR_CHECK(esp_console_start_repl(repl));
}
