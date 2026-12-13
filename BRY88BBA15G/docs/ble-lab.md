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
   for >10 seconds, with at least 48 KiB internal free heap and a 16 KiB largest
   block for initial public GATT lab startup (the initial experimental build
   used 64/32 KiB; the authorized SDK path retains those original limits). During transfers, OTA, weather TLS or low RAM,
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
five-second interval BLE can restart, subject to the configured DRAM thresholds.
Weather waits up to eight seconds for a BLE lifecycle transition, then backs
off on timeout. Original weather allocation thresholds remain unchanged.
A failed lifecycle stays failed until reboot. A controller launch without Host sync/re-sync within eight seconds now reports a timeout and requests reclamation. The lifecycle host test compiles the actual BLE implementation against fake IDF/FreeRTOS APIs, exercises 24 starts/stops, connection/read/re-advertisement, weather/command reservation and fault paths, but does not transmit RF. After a low-memory reclaim,
automatic retry waits 30 seconds plus the five-second stable interval.
The 44 KiB field experiment admitted the radio but observed 24 starts/stops,
47,000 B before and 16,756 B after startup, and only 260 B historical minimum
DRAM. Do not lower the running reserve. IDF 4.4.7 IRAM_8BIT requires single-core
FreeRTOS; the public experiment preserves dual-core operation and internal DRAM
allocation. It uses a 4096-byte host stack (prior high-water margin 7188 B),
ATT MTU 64, one bond/CCCD slot and disables unused security/bond persistence
and local scan duplication/flow-control in the read-only public lab.
MQTT I/O buffers are 2048 B instead of 4608 B. Allocate the 4097 B command
inbox only when MQTT is configured; local HTTP-only setups reclaim that static
allocation. Arduino already uses four static Wi-Fi RX buffers by default;
leave Wi-Fi unchanged. The 48/16 KiB lab start gate, 18/8 KiB running reserve
and 64/32 KiB SDK gate protect byte-addressable DRAM.
After low-memory reclamation require 8 KiB more than the previous admission
sample before retrying automatically. Manual disable resets this learned floor.
Large queued HTTP/MQTT commands reserve BLE memory before their temporary
allocation if the available budget cannot leave an 8 KiB reserve;
the owner waits asynchronously and returns busy if reclaim times out.
Lightweight BLE diagnostics remain available. Host tests replay the field
data and a modeled workload; GitHub compile and host tests do not emulate
BLE radio or measure device memory.
The experimental ESP32 also suppresses new weather TLS work from a pending
album START/WAKE through the MCU-confirmed album mode. An active weather
worker observes a cancellation flag and unwinds at safe boundaries, not by
force-deleting its FreeRTOS task. Cached weather retains its original expiry;
after exit any due/canceled refresh resumes under the existing TLS limits.
The existing MCU already owns Sense/album cache exclusivity. The normal G3
variant does not change the weather admission behavior.

相册模式下延迟天气联网请求，不停止传感器、HA 或相册传输，不改 MCU。
退出相册自动恢复到期的天气请求。连接/握手已经开始时仍受原超时限制，
不强制中断任务；低内存回收后等待 30 秒及 5 秒空闲稳定期再试。

设备设置中的 BLE 与内存调度实验卡片新增：当前及历史最低可用 DRAM、最大
连续块、可执行字地址内存、启动/回收次数、启停前后堆内存、Host 栈余量及天气
等待状态。启停差值是异步任务内采样，不等于整个系统的净回收量；任务栈在
Idle 回收后可能继续释放。关闭 BLE 或天气更新后应核实可用内存恢复、BLE
可重新广播、相册速率及 HA/MQTT 连接，反复测试启停至少 20 次。生命周期
失败后需重启（保留原有配置）；不可认为释放了不可逆的整段 BTDM 内存。

## MIoT application adapter / 米家应用协议适配

This phase adds a read-only MIoT-Spec application layer to the experimental
G3 build, not a second BLE stack. The normal full build remains unchanged.
The MCU/UART owner is the sole reader of mutable G3 state; an eventual
authorized SDK port must exchange a copied six-float snapshot via bounded,
serialized owner-task messages. The existing memory policy must arbitrate
radio lifetime and reporting with weather, screen/media and OTA operations.

| G3 measurement | Adapter unit |
| --- | --- |
| Temperature | celsius |
| Relative humidity | percentage |
| CO2 | ppm |
| PM2.5 | ug/m3 |
| TVOC | ppb |
| Battery | percentage |

Only fresh, physically valid samples are mapped. Invalid or out-of-product-range
data returns unavailable, not zero. A read requires a verified registered
session. Notification-capable properties are sent on quantized value changes
or a 60-second heartbeat, at most one SDK submission per two seconds.
A failed submission retries the latest data, and registration loss resets
the report history. These behaviors are host-tested with synthetic instance IDs
and a fake SDK callback; they are not over-the-air binding tests.

The registered device's actual SIID/PIID, range, format and notify permission
come from the authorized product definition, not from an existing retail product.
Export that definition from the [Xiaomi IoT developer platform](https://iot.mi.com/).
Generate the local mapping (do not commit it or any credentials):

```bash
python3 DAIKIN/tools/g3_miot_profile.py authorized-spec.json --authorized-product
```

The script accepts compatible read-only numerical properties, rejects
ambiguous or incompatible metadata, and never generates credentials.
For example G3 TVOC in ppb must not be mislabeled as mg/m3.
The public CI build has no product profile and no Mi Home SDK.

SDK port contract:
- The authorized SDK owns device registration, authentication, encrypted
  transport, keys and advertising. Do not run the lab GATT and SDK radio
  simultaneously. The SDK must support ESP32 and cooperate with Wi-Fi.
- Use the actual SDK's MIoT-Spec get callback to call
  `g3miot::Application::read` with a copied current G3 snapshot and verified
  session. Return a numeric value with the mapped data type or an appropriate
  SDK error. Do not expose an authentication flag to callers.
- The serialized SDK owner uses its registered-state API and G3 resource
  permission to call `Application::report`. Translate the value to the SDK
  property value type and submit through the SDK property-change API
  (e.g. `miio_ble_property_changed` in the documented mible API);
  honour its actual return/ownership rules. Call `registrationLost` on unbind.
- Only after testing real bind, reads, notifications, gateway reconnect,
  unbind/rebind and memory recovery with an authorized SDK/product should
  the branch be considered for a full OTA-compatible integration.

设备设置 > BLE 与内存调度实验的刷新按钮，同时调用 `mi_home.get`。
显示六项真实传感器采样、是否具有产品属性配置，以及等待授权 SDK 的状态。
没有有效值时显示不可用。当前公开固件不能被米家发现或绑定；没有写属性、
伪造身份的广播或第三方产品密钥。适配层已具备属性读取、单位与范围校验、
变化上报、节流与解绑后状态清理的宿主测试，实际 SDK 的 BLE 注册和传输尚未接入。

## SDK worker and pairing lifecycle / SDK 后端与配对流程

The SDK-specific build target is now `bry88bba15g-miot-sdk`. It requires an
authorized SDK that can run on the existing ESP-IDF 4.4 / ESP32 NimBLE
configuration, and a generated product profile. Before enabling the target:

1. Generate the mapping as above. Check the SDK release, chipset/IDF support,
   permitted product definition and license. Do not use an unrelated product's
   identity.
2. In the ignored directory `DAIKIN/src/miot_private/`, implement `port.cpp`
   to provide `g3miot::authorizedPort()` returning a permanent SDK `Port`.
   An optional `sdk.cmake` can add authorized sources/includes/libraries
   to `${COMPONENT_LIB}`. Use the real SDK's registration and authenticated
   session APIs; never manufacture a success result. SDK storage and
   ownership of encrypted transport, GATT and advertising remain in the port.
   Neither the G3 lab GATT nor a second controller is started in SDK mode.
3. The port must marshal calls onto the serialized owner, including GATT
   property reads (`Runtime::read`). On SDK unbind call
   `Runtime::registrationLost()`. SDK poll and callback processing must be
   bounded; SDK start/stop must only return after the documented transition,
   and stop must not release callbacks prematurely or erase registration.
4. Build locally with the repository's existing toolchain and locked frontend:
   `cd DAIKIN && pio run -e bry88bba15g-miot-sdk`.
   CMake refuses the private target if the private port or product mapping is
   absent. Verify the SDK-linked image against the stock G3 budgets before
   considering USB testing. Keep all private build outputs private; the public
   workflow builds the separate lab target only, with no vendor SDK or identity.

The runtime starts only when G3's memory policy admits it. The SDK worker
runs independently from the main UART loop; it receives a fixed-size sensor
snapshot, with a three-second exchange freshness limit. An explicit
`mi_home.pair` command opens a two-minute registration window for an unbound
SDK device once the radio is ready. The SDK performs actual registration;
a successful command means only a window request was accepted. The window
closes on timeout, registration, disable, weather/media pressure or shutdown,
without automatically reopening. Registration is not erased by memory
reclamation. If shutdown fails, the runtime reports memory **not settled**,
blocks restart and requires recovery via reboot. A failed start also attempts
cleanup. The existing telemetry lab continues to use its own GATT only when
the private SDK target is not selected.

中文版：新增独立 SDK 任务、传感器快照、授权会话回调、两分钟配对窗口及
启停、注册和上报诊断。与原有 BLE 内存政策共用资源准入；Wi-Fi、天气、
相册及 OTA 压力暂停 SDK，解绑清除上报历史而不是由应用层伪造绑定状态。
SDK 端实际认证、密钥和广播仍必须由开发者获得的 SDK 实现。公开 CI 只运行
便携宿主测试（模拟 SDK 回调）和公开实验固件编译；私有 SDK 固件尚未编译，
不提供米家实际绑定。私有目标不能复用不具备合法授权的产品标识。

## Signed manual-update candidate / 签名手动升级测试版

In addition to the isolated `mi-home` lab, the branch CI builds
`bry88bba15g-mi-home-test` with the original G3 `full` image identity, existing
partition layout, configuration schema, manual and online OTA support.
BLE is still off until explicitly enabled and there is no authorized SDK in
the public build. This test candidate is intended to allow testing the radio
and memory changes without a USB flash or changing the user's saved variant.
It is not a production Release or OTA-feed publication.

Only after the isolated lab, full test candidate and baseline G3 all pass
CI, the dedicated sign job downloads the exact same-run full test artifact,
checks the manifest, commit and SHA256, then uses the pinned G3 signing tool
and existing G3-only key 2 environment to sign and independently verify the
envelope. It uploads only an Actions artifact, `daikin-g3-mi-home-signed-test`,
with the signed OTA file and checksum. No key is exposed or copied into the
repository. A missing key or protected-environment denial stops signing; do
not bypass verification or publish the unsigned image as a signed one.

刷写前备份原 G3 配置；仅在支持相同 G3 key 2 的现有 full 固件上，通过
“固件升级 → 安装更新”手动上传签名文件。若当前固件拒绝签名、版本或硬件
校验，不要选择跳过校验。先验证 HA/MQTT、屏幕、天气、相册，再开启 BLE，
检查长期内存及连接稳定性。此构建尚不支持米家实际绑定。

## BLE admission fix after hardware feedback / 实机内存准入修正

The signed manual-update test reported 31,996 free byte-addressable internal
heap and a largest block of 10,240 bytes while showing life=off, starts=0 and
error=0. This is blocked admission, not an advertising or scanner failure.
The old 64/32 KiB threshold cannot admit those values. The G3 main owner now
releases **Classic BT only** once at setup before Wi-Fi initializes, as in the
upstream native NimBLE backend. BLE/shared controller memory is retained for
restart, and the return code plus before/after heap and largest block are
exposed in the WebUI. The actual recovered amount must be measured on hardware.

For the small GATT lab, startup requires 48 KiB free and a single 16 KiB block,
followed by the existing quiet interval. In flight and while running it
requires 18 KiB free and an 8 KiB largest block. Resource pressure and weather
preemption still stop or reclaim BLE; the authorized SDK retains its more
conservative 64/32 and 24/16 KiB limits. No Wi-Fi buffer, weather TLS allocation
guard, partition, or normal G3 firmware setting is changed. A failed controller
shutdown is not reported as settled. The new admission sample is measured in
the loop independently of the allocations of the diagnostic command.

中文：实机生命状态 off、启动次数 0、错误 0，说明未获准启动，而非扫描问题。
开机释放不使用的经典蓝牙内存（不释放 BLE），显式显示释放结果、准入采样及
拦截原因；纯 GATT 实验启动门槛改为 48/16 KiB，启动后 18/8 KiB。实际启动
是否成功及天气和媒体共存仍需实测，米家私有 SDK 使用原保守门槛。


## Automated physical acceptance / 实机自动验收

The cloud runner only exercises the fake controller and builds the target.
For actual RF evidence, attach a Linux self-hosted runner labeled
`g3-ble-hil` to the G3 LAN with a working BlueZ Bluetooth adapter and
permissions to scan/connect. Configure the dedicated GitHub environment
`g3-ble-hil` with `G3_HIL_IP` and optional `G3_HIL_PASSWORD` secrets.
Run Build community firmware on `feature/g3-mi-home-memory-verify` using
workflow_dispatch with `g3_ble_hil=true`, explicit device ID, and the exact
installed firmware_version. The bench never flashes or pairs the device.
It rejects an ambiguous or wrong device before changes, verifies no RF
when disabled, external scanner evidence when enabled, GATT sample read
and re-advertisement after disconnect, plus three 60-second stability
windows under local HTTP status reads. The requested BLE state is restored
afterward; JSON evidence is retained in the run. No physical bench is
assumed to exist until configured and the hardware job actually succeeds.

也可在同一局域网拥有 BLE 适配器的 Linux/Windows 电脑运行：
`python tests/device/g3_ble_hil.py --ip <G3_IP> --device-id <DEVICE_ID> --expected-version <VERSION> --output g3-ble-hil.json`。
运行前安装 `msgpack`、`bleak`，如需认证则在本机环境中设置
`G3_HIL_PASSWORD`；不要把密码放入命令行或日志。此流程不刷机。
