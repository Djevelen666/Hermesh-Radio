# Hermesh gateway: 16 MB OTA partition plan

This sketch-local `partitions.csv` configures two 3 MiB application slots for ESP32 OTA updates and leaves the rest of the flash available to the existing LittleFS filesystem. The gateway now provides an administrator-only OTA upload on **Instellingen → Systeem en logs**.

| Partition | Offset | Size | Purpose |
| --- | ---: | ---: | --- |
| NVS | `0x9000` | 20 KiB | Persistent ESP32 settings |
| OTA data | `0xE000` | 8 KiB | Selects the active OTA slot |
| `app0` | `0x10000` | 3 MiB | Firmware slot A |
| `app1` | `0x310000` | 3 MiB | Firmware slot B |
| SPIFFS | `0x610000` | 9.875 MiB | Existing gateway files/data |
| coredump | `0xFF0000` | 64 KiB | Crash information |

The table occupies the full 16 MiB flash range and keeps the current SPIFFS filesystem type. Both application offsets are 64 KiB aligned.

## Build setting

For this gateway's ESP32-S3 board, select **Flash Size: 16MB**, **PSRAM: OPI PSRAM**, and **Partition Scheme: Custom** in Arduino IDE. The ESP32 Arduino build uses this `partitions.csv` from the sketch folder. The default board option checks a smaller application limit even when the sketch supplies its own partition table. Connexoon device lists can exceed internal RAM, so PSRAM must be enabled.

With Arduino CLI, set the exact application limit of the included partition table. Replace `<esp32-core>` with the installed Arduino ESP32 3.3.10 core directory and run from the Hermesh project root:

```text
arduino-cli compile --fqbn esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi --build-property upload.maximum_size=3145728 --libraries Hermesh_v0.1.1_Arduino_Project --library <esp32-core>/libraries/BLE --library <esp32-core>/libraries/ESPmDNS Hermesh_v0.1.1_Arduino_Project/BasicGateway
```

The explicit BLE and ESPmDNS library paths select the libraries supplied by the ESP32 core when separate libraries are installed in the sketchbook.

The OTA uploader accepts an ESP32 application `.bin`, writes it to the inactive slot, checks it with the ESP32 update API, then reboots. OTA boot validation is confirmed after LittleFS, the RFM95, the node registry, and HTTPS start; a failure during those checks asks the ESP32 bootloader to roll back to the previous slot.

## Before flashing this layout to a gateway

The current 4 MB layout puts the filesystem at `0x290000`; this layout puts it at `0x610000`. The filesystem contents are not moved automatically when a partition table changes. Back up the current gateway filesystem and persistent configuration, then restore/migrate them after repartitioning. Otherwise pairing, browser access, web, automation, and history data stored in the filesystem may appear missing. Do not select **Erase All Flash** unless that data has already been backed up and can be restored.

## First installation and normal updates

1. Make a backup of the gateway data before changing partitions.
2. Connect the gateway by USB, select the ESP32-S3 board with **Flash Size: 16MB**, and upload the project once. That upload installs the new partition table and firmware. OTA cannot install or move the partition table itself.
3. For later updates, compile the same gateway project and use the application firmware `.bin` from the build output (usually `BasicGateway.ino.bin`). Do not select the bootloader, partition-table, or merged `.bin` files.
4. Open **Instellingen → Systeem en logs** using the primary administrator browser, select the application `.bin`, and upload it. The page shows progress and the gateway restarts after the image passes validation.

System and logs shows the gateway and web UI versions, build timestamp, ESP32 model/revision, Arduino-ESP32 and ESP-IDF versions, active/target application slots, flash size, LittleFS usage, and NVS entry usage. The current node protocol does not report node firmware versions, so the page identifies those as unavailable.
