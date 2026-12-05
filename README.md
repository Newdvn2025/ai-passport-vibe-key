# Vibe Key hardware app for AI Passport

[简体中文](README.zh_CN.md)

![AI Passport concept image](assets/cover.jpg)

This is the Vibe Key application firmware for FoloToy AI Passport (ESP32-C3). It connects to the [Vibe Key Mac client](https://github.com/Newdvn2025/vibe-key-mac) for voice input and button actions. It is derived from [FoloToy AI Passport](https://github.com/FoloToy/ai-passport) at commit `006c227` and retains the upstream [MIT license](LICENSE).

## Build

Activate ESP-IDF 5.5.3, then run `idf.py set-target esp32c3` and `idf.py build`. See the upstream-derived [build instructions](docs/development/engineering/build-and-test.md) and run `bash tools/validate.sh --static` for host checks. The repository provides application source. Building it does not validate the hardware in use.
