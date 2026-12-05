# AI Passport · Vibe Key 硬件应用

[English](README.md)

![AI Passport concept image](assets/cover.jpg)

这是面向 FoloToy AI Passport（ESP32-C3）的 Vibe Key 应用固件，通过配套 [Mac 客户端](https://github.com/Newdvn2025/vibe-key-mac)实现语音输入与按键快捷操作。项目基于 [FoloToy AI Passport](https://github.com/FoloToy/ai-passport) 的 `006c227`，保留上游 [MIT 许可](LICENSE)。

启用 ESP-IDF 5.5.3 后执行 `idf.py set-target esp32c3` 和 `idf.py build`。使用 `bash tools/validate.sh --static` 执行主机检查，详细说明见[构建与测试](docs/development/engineering/build-and-test.zh_CN.md)。
