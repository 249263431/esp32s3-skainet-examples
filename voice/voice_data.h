/*
   voice_data.h — 语音播放表（TTS 动态合成）

   语音数据在 app_main 中通过 TTS 引擎预合成后填入 heap/PSRAM，
   不再使用 ROM 中硬编码的 PCM 数组。
*/
#pragma once
#include <stdint.h>

// 语音 ID 枚举（保持旧名称兼容已有代码）
typedef enum {
    VOICE_HAODE = 0,              // TTS "我在" — 唤醒响应
    VOICE_DAKAI_DIANDENG = 1,     // TTS "电灯已打开"
    VOICE_GUANBI_DIANDENG = 2,    // TTS "电灯已关闭"
    VOICE_DAKAI_FENGJI = 3,       // TTS "风机已打开"
    VOICE_GUANBI_FENGJI = 4,      // TTS "风机已关闭"
    VOICE_FENGSU_1 = 5,           // TTS "风速一档"
    VOICE_FENGSU_2 = 6,           // TTS "风速二档"
    VOICE_FENGSU_3 = 7,           // TTS "风速三档"
    VOICE_BAIFENG_OPEN = 8,       // TTS "左右摆风已打开"
    VOICE_BAIFENG_CLOSE = 9,      // TTS "左右摆风已关闭"
    VOICE_BAIFENG_STOP = 10,      // TTS "摆风已停止"
    VOICE_NONE = -1,
} voice_id_t;

// 语音条目：数据指针 + 样本数（16kHz 16-bit mono）
typedef struct {
    int16_t *data;       // 非 const：TTS 合成后在 heap/PSRAM 中分配
    int length;          // 采样数
} voice_entry_t;

// 语音查找表（在 main.c 中定义和初始化）
extern voice_entry_t voice_table[];
