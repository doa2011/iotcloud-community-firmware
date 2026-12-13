# G3 BLE integration: phase 1 / G3 BLE 接入：第一阶段

Target: BRY88BBA15G, branch `feature/g3-mi-home-ble`.
Base: `c28c469a127da750f04237d29264883351478b84`.
Reviewed upstream: [phicomm-io/iotcloud-community-firmware, 2cb80e6](https://github.com/phicomm-io/iotcloud-community-firmware/tree/2cb80e6f27338a02646c72d48267c718be03e6d3).
The upstream Mi Home certificate handler acknowledges the certificate without
validating its signature. Its third-party SDK is non-commercial and contains
a separate notice. Neither that SDK nor its registration implementation is
included here. Mi Home identity, binding, vendor credentials and cloud
registration are intentionally not implemented in this phase. A verified
registration path and appropriate permissions are prerequisites for phase 2.

目标：先测试原有 G3 功能与 NimBLE 的内存、Wi-Fi 和 UART 共存。仅在自有设备上测试；
蓝牙启用时，附近设备可读取传感器数据。不开启米家配对，不仿冒在售产品。
实验版仅编译 ESP32，沿用现有 MCU、分区及锁定前端，默认关闭 BLE、重启关闭。
不改正常固件 OTA 签名校验。

## Build / 编译

Use the existing shared toolchain policy. `PHICOMM_FIRMWARE_VARIANT=g3-mi-home DAIKIN/build.sh`.
The separate CI artifact is `daikin-g3-ble-lab`; it is not submitted to
the production release matrix or OTA distribution. Its image variant is
`mi-home` and is deliberately incompatible with the stable `full` OTA.
Before USB testing, save the entire 8 MiB flash and export settings.
Verify correct model, image checksum and stock budget. Do not flash MCU.
Recover via the previous known-good G3 factory image or verified full flash
backup. Do not erase flash to install. Configuration backups check the variant;
a normal full backup is not automatically accepted by the experimental version.

## Device test / 实机验证

1. Boot the experimental ESP32 and check existing WebUI, HA, weather, album,
   MCU link and serial speed. Check free heap and largest free block before BLE.
2. In Settings > Device, enable BLE lab. The Wi-Fi station must be connected
   for >10 seconds, with at least 64 KiB internal free heap and a 32 KiB largest
   block for initial BLE startup. During transfers, OTA, weather TLS or low RAM,
   advertising and connections are paused. After initialization the controller
   may retain RAM until reboot. If initialization fails, disable and reboot.
3. In nRF Connect scan for `G3 Sensor Lab` (not a Mi Home device), connect and
   read service `ce9d3001-782a-4599-b86e-7c178cf35502`, characteristic
   `ce9d3002-782a-4599-b86e-7c178cf35502`. No writable characteristic.
4. Payload (9 bytes, little-endian): version=1; validity bits T/RH/CO2/battery
   (bits 0..3); signed temperature x100; humidity x100; CO2 ppm; battery
   percent. A cleared bit means unavailable, never display as zero.
5. Re-check baseline features, Wi-Fi reconnect, photos at original transfer
   speed, Sense animations, MCU OTA only if baseline is stable, and idle power/
   heap. Disable BLE; restart; confirm BLE remains off.

本阶段只做本地广播和只读 GATT 数据验证，不能在米家 APP 添加设备。

## Memory scheduling experiment / 内存调度实验

The next experimental build adds an asynchronous BLE lifecycle worker. On
manual disable, sustained busy/low-memory conditions or a due weather request,
the host and controller are stopped/deinitialized when possible. The permanent
BTDM memory segment is not released; BLE must remain restartable in this boot.
The main UART owner does not wait for controller init/deinit. After a quiet
five-second interval BLE can restart, subject to the original DRAM thresholds.
Weather waits up to eight seconds for a BLE lifecycle transition, then backs
off on timeout. Original weather allocation thresholds remain unchanged.
A failed lifecycle stays failed until reboot. The normal G3 variant is unchanged.

设备设置中的 BLE 与内存调度实验卡片新增：当前及历史最低可用 DRAM、最大
连续块、可执行字地址内存、启动/回收次数、启停前后堆内存、Host 栈余量及天气
等待状态。启停差值是异步任务内采样，不等于整个系统的净回收量；任务栈在
Idle 回收后可能继续释放。关闭 BLE 或天气更新后应核实可用内存恢复、BLE
可重新广播、相册速率及 HA/MQTT 连接，反复测试启停至少 20 次。生命周期
失败后需重启（保留原有配置）；不可认为释放了不可逆的整段 BTDM 内存。
