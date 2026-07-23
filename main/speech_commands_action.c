/*
   speech_commands_action.c - 命令词执行动作

   针对简单的 IO 控制（如 GPIO 19 驱动 LED）

   硬件接线：LED正极→5V（内置电阻），负极→GPIO 19
   使用开漏输出，GPIO输出0=拉低亮灯，输出1=高阻灭灯
   注意：切勿将 GPIO 19 设为浮空输入模式，否则 5V 可能损坏引脚！
*/

#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "speech_commands_action.h"

#define LED_GPIO    19          // LED负极接GPIO 19，正极接5V（有内置电阻）

void led_init(void)
{
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << LED_GPIO),
        .mode         = GPIO_MODE_OUTPUT_OD,   // 开漏输出：安全驱动共阳极LED
        .pull_up_en   = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    gpio_config(&io_conf);
    gpio_set_level(LED_GPIO, 1);   // 初始高阻态 → LED 灭
    printf("[LED_INIT] GPIO %d open-drain mode, initial OFF\n", LED_GPIO);
}

void speech_commands_action(int command_id, const char *command_str)
{
    printf("[ACTION] id=%d str='%s'\n", command_id, command_str);

    switch (command_id) {
    // ============ 灯控（原有）============
    case 310:   // "da kai dian deng" 或 "bang wo kai deng"
        gpio_set_level(LED_GPIO, 0);          // 拉低 → LED 亮
        printf("[LED] ON\n");
        voice_request = VOICE_DAKAI_DIANDENG; // 语音反馈"电灯已打开"
        printf("[ACTION] set voice_request=%d (DAKAI_DIANDENG)\n", (int)voice_request);
        break;
    case 311:   // "guan bi dian deng" 或 "bang wo guan deng"
        gpio_set_level(LED_GPIO, 1);          // 高阻 → LED 灭
        printf("[LED] OFF\n");
        voice_request = VOICE_GUANBI_DIANDENG; // 语音反馈"电灯已关闭"
        printf("[ACTION] set voice_request=%d (GUANBI_DIANDENG)\n", (int)voice_request);
        break;

    // ============ 风扇控制 ============
    case 18:    // "da kai feng ji"（打开风机）→ LED 亮表示风扇开
        gpio_set_level(LED_GPIO, 0);
        printf("[FAN] ON (LED on)\n");
        voice_request = VOICE_DAKAI_FENGJI;  // 语音反馈"风机已打开"
        printf("[ACTION] set voice_request=%d (DAKAI_FENGJI)\n", (int)voice_request);
        break;
    case 135:   // "guan bi feng ji"（关闭风机）→ LED 灭表示风扇关
        gpio_set_level(LED_GPIO, 1);
        printf("[FAN] OFF (LED off)\n");
        voice_request = VOICE_GUANBI_FENGJI;  // 语音反馈"风机已关闭"
        printf("[ACTION] set voice_request=%d (GUANBI_FENGJI)\n", (int)voice_request);
        break;
    case 114:   // "feng su yi dang"（风速一档）
        printf("[FAN] speed: 1\n");
        voice_request = VOICE_FENGSU_1;          // 语音反馈"风速一档"
        printf("[ACTION] set voice_request=%d (FENGSU_1)\n", (int)voice_request);
        break;
    case 111:   // "feng su er dang"（风速二档）
        printf("[FAN] speed: 2\n");
        voice_request = VOICE_FENGSU_2;          // 语音反馈"风速二档"
        printf("[ACTION] set voice_request=%d (FENGSU_2)\n", (int)voice_request);
        break;
    case 112:   // "feng su san dang"（风速三档）
        printf("[FAN] speed: 3\n");
        voice_request = VOICE_FENGSU_3;          // 语音反馈"风速三档"
        printf("[ACTION] set voice_request=%d (FENGSU_3)\n", (int)voice_request);
        break;
    case 64:    // "da kai zuo you bai feng"（打开左右摆风）
        printf("[FAN] swing: ON\n");
        voice_request = VOICE_BAIFENG_OPEN;      // 语音反馈"左右摆风已打开"
        printf("[ACTION] set voice_request=%d (BAIFENG_OPEN)\n", (int)voice_request);
        break;
    case 168:   // "guan bi zuo you bai feng"（关闭左右摆风）
        printf("[FAN] swing: OFF\n");
        voice_request = VOICE_BAIFENG_CLOSE;     // 语音反馈"左右摆风已关闭"
        printf("[ACTION] set voice_request=%d (BAIFENG_CLOSE)\n", (int)voice_request);
        break;
    case 264:   // "ting zhi bai feng"（停止摆风）
        printf("[FAN] swing: OFF\n");
        voice_request = VOICE_BAIFENG_STOP;      // 语音反馈"摆风已停止"
        printf("[ACTION] set voice_request=%d (BAIFENG_STOP)\n", (int)voice_request);
        break;
    }
}
