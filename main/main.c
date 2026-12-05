// main/main.c —— Vibe Key 产品应用入口（独立 UI，不复用基线 demo 菜单外壳；
// demo 源文件保留在仓库中作为 BSP 参考实现）。
#include "esp_log.h"
#include "vibe_app.h"

void app_main(void)
{
    // USB-Serial-JTAG 同时承载 console 与线协议数据。运行期全局静默日志，
    // 避免日志字节混进协议流触发 Mac 端“损坏帧→断连”。复位瞬间的 ROM
    // banner 是一次性噪声，Mac 端帧头重同步可以吸收。
    esp_log_level_set("*", ESP_LOG_NONE);
    vibe_app_start();
}
