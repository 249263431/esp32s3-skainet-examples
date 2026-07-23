/* 
   This example code is in the Public Domain (or CC0 licensed, at your option.)

   Unless required by applicable law or agreed to in writing, this
   software is distributed on an "AS IS" BASIS, WITHOUT WARRANTIES OR
   CONDITIONS OF ANY KIND, either express or implied.
*/
#ifndef _SPEECH_COMMANDS_ACTION_H_
#define _SPEECH_COMMANDS_ACTION_H_

#include "voice_data.h"

void led_Task(void *arg);
void speech_commands_action(int command_id, const char *command_str);
void led_init(void);
void wake_up_action(void);

// 语音播放请求（非阻塞，feed_Task 处理实际播放）
extern volatile voice_id_t voice_request;
#endif
