# Chinese Speech Commands Recognition with TTS Feedback

A wake-word-activated voice command system built on **ESP32-S3** with **ESP-Skainet** (WakeNet9 + MultiNet7), featuring real-time **Chinese TTS voice feedback** for all recognized commands.

---

## Features

| Feature | Description |
|---------|-------------|
| **Wake Word** | "你好小智" (WakeNet9) |
| **Command Recognition** | 11 Chinese commands (MultiNet7) — lights, fans, speeds, swing |
| **TTS Voice Feedback** | Pre-synthesized responses played with zero latency via I2S |
| **Startup Voice** | "小智准备就绪" on boot |
| **Hardware** | INMP441 MEMS mic + MAX98357A Class-D amplifier on shared I2S bus |

---

## Command List

| # | Command | Pinyin | Voice Response |
|---|---------|--------|----------------|
| — | (Wake word) | nǐ hǎo xiǎo zhì | "我在" (I'm here) |
| 1 | 打开电灯 | dǎ kāi diàn dēng | "电灯已打开" |
| 2 | 关闭电灯 | guān bì diàn dēng | "电灯已关闭" |
| 3 | 打开风机 | dǎ kāi fēng jī | "风机已打开" |
| 4 | 关闭风机 | guān bì fēng jī | "风机已关闭" |
| 5 | 风速一档 | fēng sù yī dàng | "风速一档" |
| 6 | 风速二档 | fēng sù èr dàng | "风速二档" |
| 7 | 风速三档 | fēng sù sān dàng | "风速三档" |
| 8 | 打开左右摆风 | dǎ kāi zuǒ yòu bǎi fēng | "左右摆风已打开" |
| 9 | 关闭左右摆风 | guān bì zuǒ yòu bǎi fēng | "左右摆风已关闭" |
| 10 | 停止摆风 | tíng zhǐ bǎi fēng | "摆风已停止" |

After wake word detected, say a command within the active window. The system responds with both LED action and spoken TTS feedback.

---

## Hardware Requirements

### Bill of Materials

| Component | Quantity | Notes |
|-----------|:--------:|-------|
| **ESP32-S3** development board | 1 | Must have PSRAM (≥ 8 MB octal recommended) |
| **INMP441** MEMS I2S microphone | 1 | Omnidirectional, low noise |
| **MAX98357A** I2S Class-D amplifier | 1 | 3W mono, with speaker |
| 4Ω 3W speaker | 1 | |
| LED (any color) + 220Ω resistor | 1 | GPIO-controlled status indicator |
| Breadboard + jumper wires | — | |

> **Important**: The ESP32-S3 board **must** have PSRAM. The voice data and TTS models require ~3 MB of external RAM. Typical ESP32-S3 dev boards with octal PSRAM (e.g., ESP32-S3-DevKitC-1 with WROOM-1-N16R8) work well.

---

## Wiring Diagram

```
                         ┌─────────────────────────────────┐
                         │          ESP32-S3               │
                         │                                 │
                         │  GPIO16 ──── BCLK (shared)      │
                         │  GPIO17 ──── LRCLK / WS (shared)│
                         │  GPIO13 ──── DATA IN (from mic) │
                         │  GPIO18 ──── DATA OUT (to amp)  │
                         │  GPIO19 ──── LED (open-drain)   │
                         │  3.3V   ──── VDD (mic + amp)    │
                         │  GND    ──── GND (mic + amp)    │
                         └─────────────────────────────────┘
                                 │         │         │
                              BCLK      LRCK      DATA
                              shared   shared     split
                          ┌─────┼─────────┼───────┐
                          │     │         │       │
                    ┌─────┴──┐  │    ┌────┴─────┐ │
                    │ INMP441│  │    │MAX98357A │ │
                    │        │  │    │          │ │
                    │ VDD ───┼──┼────┤ VIN      │ │
                    │ GND ───┼──┼────┤ GND      │ │
                    │ BCLK───┼──┼────┤ BCLK     │ │
                    │ LRCLK──┼──┼────┤ LRCLK    │ │
                    │ DOUT────┼──┼────┤ DIN    │ │  ←─ GPIO13 (DIN from mic)
                    │ L/R ── GND│     │ SD ── VIN │
                    └─────────┘     │ ┌─┴──────┐ │
                                    │ │ Speaker │ │
                                    │ │  4Ω 3W  │ │
                                    │ └─────────┘ │
                                    └─────────────┘
                                              ↑
                                         GPIO18 (DOUT to amp)
```

### Pin Reference

| Signal | GPIO | Direction | Description |
|--------|:----:|:---------:|-------------|
| **I2S BCLK** | **GPIO16** | Shared | Bit clock |
| **I2S WS (LRCK)** | **GPIO17** | Shared | Word select / frame clock |
| **I2S DIN** | **GPIO13** | Input | Data from INMP441 microphone |
| **I2S DOUT** | **GPIO18** | Output | Data to MAX98357A amplifier |
| **LED** | **GPIO19** | Output | Status LED (open-drain, active-low) |

> **I2S Format**: Shared bus — BCLK and WS are common to both mic and amp. DIN (input) and DOUT (output) use separate data lines. Both devices operate in slave mode, clocked by the ESP32-S3 I2S master.

---

## Software Requirements

| Tool / Library | Version | Notes |
|----------------|---------|-------|
| **ESP-IDF** | 5.5.4 | [Download](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/get-started/index.html) |
| **Python** | 3.11+ | Required by ESP-IDF |
| **ESP-SR** | 2.4.7 | via Component Manager (auto-downloaded) |
| **ESP-Skainet** | — | WakeNet9 + MultiNet7 models |

---

## Quick Start

### 1. Clone and setup ESP-IDF

```bash
# Clone this repository
git clone https://github.com/249263431/esp32s3-skainet-examples.git
cd cn_speech_commands_recognition

# Set ESP-IDF target
idf.py set-target esp32s3
```

### 2. Configure voice model and wake word (optional)

```bash
idf.py menuconfig
```

Navigate to:
```
Espressif Speech Recognition →
  TTS →
    [*] Enable Chinese TTS
    Select voice: xiaole
  Wake word detection →
    [*] Load Multiple Wake Words (WakeNet9) →
      [*] wn9_nihaoxiaozhi    ← default wake word "你好小智"
  Command recognition →
    [*] Chinese Speech Command Recognition →
      [*] MultiNet7 model
```

> **Default configuration** already works out-of-the-box. Only change if you need a different wake word or model.

### 3. Build and Flash

```bash
idf.py build flash monitor
```

The build system automatically:
- Downloads `esp-sr` component from the Espressif Component Registry
- Builds the speech recognition models (WakeNet9 + MultiNet7)
- Flashes `factory` partition (2048K), `model` partition (5168K), and `voice_data` partition (3890K)
- Includes the TTS voice data (`xiaoxin_small`) in the `voice_data` partition

### 4. First Boot

On first boot you will see output like:

```
[TTS] Found partition 'voice_data' at 0x71c000, 3890 KB
[TTS] Initialized OK
[TTS] Pre-synthesizing phrases...
[TTS] '我在' -> 8500 samples (0.53 s, 17000 bytes)
[TTS] '电灯已打开' -> 12500 samples (0.78 s, 25000 bytes)
[TTS] '电灯已关闭' -> 12500 samples (0.78 s, 25000 bytes)
...
[TTS] Startup voice '小智准备就绪'...
[TTS] Startup voice played (1.25 s)
[AFE] WakeNet9 + MultiNet7 initialized
[AFE] Waiting for wake word: "你好小智"...
```

The speaker will say **"小智准备就绪"** (XiaoZhi is ready) — then the system is listening for the wake word.

---

## Project Structure

```
cn_speech_commands_recognition/
├── CMakeLists.txt              # Top-level project config
├── partitions.csv              # Custom partition table
├── sdkconfig                   # ESP-IDF configuration (do not modify manually)
├── README.md                   # This file
├── main/
│   ├── CMakeLists.txt          # Component build + voice_data flash logic
│   ├── main.c                  # I2S init, TTS init, feed_Task, main loop
│   ├── speech_commands_action.c # Command dispatch + LED control
│   └── include/
│       └── speech_commands_action.h  # Extern declarations
├── voice/
│   └── voice_data.h            # Voice ID enum + entry struct
├── components/
│   └── hardware_driver/        # Board-level abstractions (reference only)
└── managed_components/
    └── espressif__esp-sr/      # Auto-downloaded ESP-SR (WakeNet, MultiNet, TTS)
```

---

## How It Works

### Architecture

```
┌─────────────┐    16 kHz PCM    ┌──────────────┐
│  INMP441    │ ───────────────→ │  I2S RX      │
│  Mic        │                  │  (GPIO16/17  │
└─────────────┘                  │   /13)       │
                                 └──────┬───────┘
                                        │
                                        ▼
                                 ┌──────────────┐
                                 │  feed_Task   │
                                 │  • Read DMA  │
                                 │  • Feed AFE  │
                                 │  • Play voice│
                                 └──────┬───────┘
                                        │
                                        ▼
                                 ┌──────────────┐
                                 │  AFE Pipeline│
                                 │  WakeNet9    │── "你好小智" → wakeup
                                 │  MultiNet7   │── commands → ID
                                 └──────┬───────┘
                                        │
                          ┌─────────────┴──────────────┐
                          ▼                            ▼
                  ┌──────────────┐            ┌──────────────┐
                  │ LED Control  │            │ TTS Feedback │
                  │ (GPIO19)     │            │ (voice_table)│
                  └──────────────┘            └──────┬───────┘
                                                     │
                                                     ▼
                                              ┌──────────────┐
                                              │  I2S TX      │
                                              │  (GPIO16/17  │
                                              │   /18)       │
                                              └──────┬───────┘
                                                     │
                                              ┌──────┴───────┐
                                              │  MAX98357A   │──→ Speaker
                                              └──────────────┘
```

### Key Design Decisions

**1. Pre-synthesized TTS (zero latency)**
All 11 response phrases are synthesized at boot using the `esp_tts` engine, and the resulting PCM data is stored in PSRAM. When a command is recognized, `voice_request` is set atomically, and `feed_Task` picks it up in the next I2S read cycle. Because the PCM buffer is already in RAM, playback starts with zero synthesis delay.

```
Boot:  TTS synthesize "我在"       → PCM → voice_table[0]
       TTS synthesize "电灯已打开"  → PCM → voice_table[1]
       ...
       TTS synthesize "摆风已停止"   → PCM → voice_table[10]
       TTS synthesize "小智准备就绪" → play immediately → free
       Destroy TTS handle (no longer needed)
```

**2. Shared I2S bus, single controller**
Because ESP32-S3 has only two I2S controllers and one is dedicated to RX (for AFE), we use a **single shared bus** where TX and RX share the same BCLK and WS lines but use separate data lines. This works because both devices operate at the same 16 kHz sample rate.

**3. DSP flush for pop-free audio**
After any audio playback, `sound_flush()` writes 6 blocks of silence (~100 ms) through the DMA pipeline to cover all pending descriptor slots. This prevents the "popping" sound caused by stale PCM data cycling through the DMA buffer.

**4. Open-drain LED (active-low)**
The LED is configured as open-drain with an external pull-up resistor. Writing `0` lights the LED (sinks current), writing `1` turns it off (high-impedance). This is compatible with most 3.3V LEDs on ESP32 GPIOs.

---

## Troubleshooting

### No audio output / silence

1. Check that the MAX98357A **SD pin** is pulled HIGH (connect to VIN/3.3V). If SD is LOW, the amp is in shutdown mode.
2. Verify the speaker is connected to `+` and `-` terminals correctly.
3. Check the serial log for `[TTS]` errors during boot — note which phrases failed synthesis.

### Wake word not recognized

1. Ensure the microphone orientation is correct — INMP441 has L/R selector to set channel output. Tie the L/R pin to GND for left-channel output.
2. Check the serial monitor for I2S read errors.
3. Speak clearly, ~0.5–1 meter from the mic, in a quiet environment.

### Build errors

```bash
# If cmake fails due to stale build state:
idf.py fullclean
idf.py build

# Ensure ESP-IDF is properly exported:
. $IDF_PATH/export.sh    # Linux/macOS
C:\Espressif\frameworks\esp-idf-v5.5.4\export.ps1  # Windows PowerShell
```

### "voice_data partition not found"

The custom partition table (`partitions.csv`) must include a `voice_data` partition. The build system reads it automatically. If you modified `partitions.csv`, ensure the voice_data line is present:

```
voice_data, data, fat, , 3890K
```

---

## Customization

### Changing the wake word

Run `idf.py menuconfig` and navigate to:
```
Espressif Speech Recognition → Wake word detection →
  Load Multiple Wake Words (WakeNet9) →
```

Select a different wake word (e.g., `wn9_hilexin` for "嗨乐鑫", `wn9_nihaoxiaoxin` for "你好小新"), then rebuild.

### Adding new commands

1. **Add voice ID** in `voice/voice_data.h`
2. **Add TTS phrase** in `main/main.c` (the `phrases[]` array) and update `VOICE_TABLE_SIZE`
3. **Add command handler** in `main/speech_commands_action.c`

### Using different hardware pins

Edit the `i2s_init()` function in `main/main.c`:

```c
#define I2S_BCLK_IO  16   // Change to your BCLK GPIO
#define I2S_WS_IO    17   // Change to your WS GPIO
#define I2S_DIN_IO   13   // Change to your mic data input GPIO
#define I2S_DOUT_IO  18   // Change to your amp data output GPIO
#define LED_GPIO     19   // Change to your LED GPIO
```

---

## License

This project inherits the license and copyright terms of the [ESP-Skainet](https://github.com/espressif/esp-skainet) examples it is based on. The original example code is in the Public Domain (or CC0 licensed).

---

## References

- [ESP-IDF Programming Guide](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/index.html)
- [ESP-Skainet GitHub](https://github.com/espressif/esp-skainet)
- [ESP-SR Component](https://components.espressif.com/components/espressif/esp-sr)
- [INMP441 Datasheet](https://invensense.tdk.com/download-pdf/inmp441-datasheet/)
- [MAX98357A Datasheet](https://www.analog.com/en/products/max98357a.html)
