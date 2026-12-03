# Administration

## Where things are

| What | Where |
|---|---|
| Device | ESP32-CAM `lifepo_island-1` (MAC `4C:EB:D6:77:F7:60`), in the island network behind nat2; built with env `mhetesp32minikit_ota` (the MH-ET MiniKit is the test board) |
| Access | only through the range extender `nat2` (192.168.1.239): `http://nat2:8080/` |
| nat2 | since 2026-11-02 a Seeed XIAO ESP32-C3 (MAC `84:FC:E6:00:A5:EC`, external antenna, USB power) running a custom Tasmota 16 build; no serial access at its position (see below). Sources and settings: `~/git/range-extender/` |
| Data | InfluxDB `influx:8086`, database `LiFePO_Island`; MQTT `mqtt`, `LiFePO_Island/1/#`; syslog `syslog`, host `lifepo_island-1`, app `Joba1` |
| Dashboard | Grafana `LiFePO_Island` (uid `mYiP89N4z`) |
| Test bench | MH-ET MiniKit (env `mhetesp32minikit_bench`, instance 8) or XIAO ESP32-C6 (`xiao_esp32c6_bench`, instance 7) on job6 USB; the Atom Echos (`atom_echo`, 9) are used for speech tests |
| Docs | Trac `LiFePoIsland`; this directory |

## Build and flash

Prerequisite: PlatformIO, `secrets.ini` from `secrets.ini.template`
(`chmod 600`; never committed). Keep a copy of the admin password in the
password manager: without it neither OTA nor the admin pages work.

```bash
pio test -e native                         # unit tests, always first
pio run -e mhetesp32minikit_ota -t upload  # island via nat2:8080 (OTA, admin login)
pio run -e mhetesp32minikit_ser -t upload  # island via USB (on site)
pio run -e mhetesp32minikit_bench -t upload --upload-port /dev/serial/by-id/<board>   # test bench
```

OTA with the admin password needs an `Origin: http://<host>` header: the
ESP32 `HTTPUpdateServer` (core 3.x) checks it against `Host` as CSRF
protection and answers 401 without it, even with a correct login.
`upload_script.py` sends it (fixed 2026-10-13; protected OTA had never worked
before). An upload that is cut off can leave the web server hanging until the
next reset.

The island is an **ESP32-CAM** but has been built with `mhetesp32minikit_ota` since 4.1 (`default_envs` in
`platformio.ini` still names `esp32cam_ota`; pass `-e` explicitly). That works because the RS485 pins (14/13) and
the load LED (GPIO 33, the ESP32-CAM's red LED) are not board specific; only the health LED lands on GPIO 2,
where nothing is attached. Wiring and photos: `docs/wiring-test-plan.md`. The OTA
upload goes to `[ota] host` (`nat2:8080`); 4.1 and older used the host name,
which never resolved from the house network.

## Runtime configuration

Server hosts (syslog, MQTT, InfluxDB, NTP) are changed without a rebuild, see
`Readme.md` "Server hosts at runtime". Example after a server move:

```bash
curl -u admin:$PW -X POST http://nat2:8080/api/netconfig -d influxHost=influx
```

## BMS under voltage protection (5.2.0)

Read, check, write (admin password; the ESP answers only while awake, see Deep sleep in
[spec-protection.md](spec-protection.md): write within the 3 minute window, the BMS needs 30 s between accesses):

```bash
curl -u admin:$PW -H 'Origin: http://nat2:8080' -X POST http://nat2:8080/api/bmsparam            # read first
sleep 31
curl -u admin:$PW -H 'Origin: http://nat2:8080' -X POST http://nat2:8080/api/bmsset \
     -d cellUvp=2.95 -d cellUvpRelease=3.2 -d cellUvpHigh=2.8 -d packUvp=11.6 -d packUvpRelease=12.6 -d dryRun=1
# same without dryRun=1 writes it; add -d confirm=1 if the lowest cell is below the new cellUvp
```

Do it with the pack above the new cut-off, otherwise the BMS cuts the discharge FET at once. The charger's own
supply and the ESP are not behind that FET (observed 2026-12-02: the ESP stayed up with the FET off).
**First use on the real BMS (done 2026-12-03 on the island):** the save command (`0x2828`) and the RAM semantics of register writes come from the
bms-tools register map. On the island all six values were written at once (dry run first) and the fresh read after the save showed them; surviving a BMS reset (pack disconnected
for a minute) is not yet seen. On another BMS try `dryRun=1`, then a small change (the
delay, `cellUvpDelay=3`), read again with `POST /api/bmsparam` and once more after a BMS reset (pack disconnected
for a minute) before relying on it.

## Monitoring and troubleshooting

### No data in Grafana

1. `ping nat2` / `curl http://nat2:8080/api/live`.
   * nat2 does not answer: **check its power first** (a hung board only recovers
     when its power is cycled).
     On 2026-10-10 job4 was shut down and the island was dark for days. Then
     check that nat2 is associated with ax3 (`job.fritz.ssid`, 2.4 GHz).
   * nat2 answers on port 80 but 8080 does not: the island is down or has
     lost the nat2 WLAN. It restarts itself after ~10 min without Wi-Fi.
2. `/api/live`: `charger.ageS` / `bms.ageS` large or `null` → RS485 problem
   (wiring, 5 V supply of the MAX485, device off). Syslog shows
   `charger ChgSts error` once at the start of the problem and
   `... ok again after N failed reads` at the end.
3. `link.influx.code` not 2xx, `queued` growing → InfluxDB unreachable. Up
   to ~8 KiB (~25 s of data) is kept and re-sent; beyond that the oldest lines
   are dropped (`dropped`).
4. Syslog: `{host="lifepo_island-1"}` in Loki (Grafana Explore).

### nat2 (XIAO ESP32-C3, since 2026-11-02)

Earlier boards: the ESP32-D0 (Tasmota 13.2.0.2, MAC `34:86:5D:3A:53:24`) is
retired; the XIAO ESP32-C6 (MAC `58:E6:C5:19:38:60`, 2026-10-23 to 2026-11-02) is
unplugged and meant to return as a fan controller.

The C3 runs `tasmota32c3-rangeextender` (Tasmota `e1325dd`, NAPT + port map
compiled in; the official builds have no `Rgx*` commands). It has no serial
access at its position, so everything goes over the network.

* Repository: `~/git/range-extender` (build config, `config/nat2-settings.txt`,
  `nat2-fw.sh`). The AP key is in `config/nat2-secrets.txt`, outside git.
* Source: `~/git/Tasmota`, branch `nat2`, follows `arendst/development`.
* Update: `nat2-fw.sh update` pulls, builds, publishes and uploads directly.
  `nat2-fw.sh ota` makes the board fetch the published image from its `OtaUrl`,
  `https://banzhaf.chickenkiller.com/tasmota/tasmota32c3-rangeextender.bin`.
* The ax3 DHCP reservation `nat2` -> 192.168.1.239 belongs to the C3 (backups
  `/root/dhcp.bak-nat2-c3` and `/root/dhcp.leases.bak-nat2-c3` on ax3).

Traps:

* In Tasmota 16 `RgxNAPT OFF` **restarts** the chip. The old `Rule1` toggle
  (`RgxNAPT OFF; delay 10; RgxNAPT ON` on `Wifi#Connected`) therefore loops:
  reboot every 20-60 s. The cold-boot workaround of 13.2 is neither needed nor
  allowed. Current rules:

```
Rule1: on Time#Minute|5 do RgxPort tcp,8080,4CEBD677F760,80 endon
Rule2: on System#Boot do CpuFrequency 80 endon
```

* `RgxPort tcp,8080,<MAC>,80` resolves the MAC through nat2's **DHCP leases**
  when the command runs (MQTT `stat/nat2/RESULT` shows the target). A client
  with a static IP, or one that connects later, maps to `0.0.0.0`. Hence the
  5-minute rule.
* Power, measured on the C6 on a fan board: its AMS1117-5.0 drops 12 V to 5 V and
  gets hot. Above 20 dBm `WifiPower` the chip hangs until the 12 V is unplugged.
  Use `WifiPower 18.5` (steps 17 / 18.5 / 19 / 19.5) from such a supply. The C3 runs
  from a USB plug without that regulator, at `WifiPower 20`, the allowed limit. The
  firmware accepts 20.5, so do not set it by "maximum".
  `WifiPower 30` was stored as 4.4 dBm.
* `/cm` web commands need `SetOption128 1` in v16.
* Antenna: on the C6, `/autoexec.be` selects the external antenna with GPIO3 low
  and GPIO14 high. Never load that file on the C3, where GPIO14 belongs to the
  embedded flash: its `/autoexec.be` is `config/autoexec-c3.be`.
* A Tasmota settings dump cannot move between chip types: set a new board from
  `config/nat2-settings.txt`.
* All boards that were nat2 keep the MQTT topic `nat2`. A second one online shares
  `tele/nat2/LWT`, and its last will marks the running board offline in HA.

Link logging: `/rgxlog.be` writes once a minute to InfluxDB `LiFePO_Island`,
measurement `Nat2Link` (`host=nat2`): `island_rssi` (nat2 hears the island),
`up_rssi`, `up_bssid` (nat2 hears ax3), `clients`, `heap`. The island's own
reading of nat2 is `Wifi.RSSI`. Live view: `config/rssi.sh`.

Levels at the swap, C6 over its last 24 h against the C3's first 20 minutes: island
hears nat2 -84.2 / -85.2 dBm, nat2 hears the island -80.3 / -79.2 dBm, nat2 hears
ax3 -66.0 / -64.1 dBm.

Check: `curl 'http://nat2/cm?cmnd=RgxClients'` (the island `4CEBD677F760`
needs an IP there) and `mosquitto_sub -h mqtt -t stat/nat2/RESULT` while
sending `RgxPort ...`.

Diagnosis from inside nat2's network: build the bench into it
(`BENCH_WIFI_SSID=job.nat2.ssid BENCH_WIFI_PASS=... pio run -e atom_echo -t upload`),
forward a port to its MAC, and use its `GET /api/probe?url=http://192.168.5.x/...`
(simulator builds only) to read any device there.

### After a long WLAN outage

Nothing to do: the island reconnects, restarts after ~10 min of failed
reconnects, and on boot only writes the charger parameters if they differ
(`BatParam already set` in syslog).

### Config portal

If the stored WLAN is not reachable at boot, WiFiManager opens an access
point `lifepo_island-1` for 180 s. Its password is the admin password (4.2+,
if ≥ 8 characters), otherwise the host name.

## Home Assistant migration (YAML → MQTT discovery)

**Done 2026-10-13** (stamp `20261013-204404`; InfluxDB rescale, step 6, done the same evening: 24,453,698 points in 40 s). Once only, when the island first runs firmware ≥ 4.2. Background and the
entity table: [spec-homeassistant.md](spec-homeassistant.md). The tool is
`tools/ha_migrate.py` (job6, uses `ssh qnap`).

**Behaviour change:** afterwards the cell sensors are in real volts, so the
automation "LiFePO_Island aus wenn Akku leer" (< 2.8 V for 5 min) works for
the first time, and the "an wenn Akku ok" automations only switch on when
every cell is above 3.25 V. Before, they compared millivolts with volts.

1. Preconditions: nat2 has power, the island answers on `http://nat2:8080/`.
2. Dry run, read-only:

   ```bash
   tools/ha_migrate.py plan --rescale-recorder
   ```

   Must list the 12 entities, "12 LiFePO_Island items to remove" and "Ready".
3. Migrate. HA is stopped for about one to two minutes:

   ```bash
   tools/ha_migrate.py run --rescale-recorder
   ```

   Backs up `core.entity_registry`, `configuration.yaml` and the recorder
   DB (`*.bak-ha-migrate-<stamp>`, 2 GB), gives the 12 registry entries the
   discovery unique IDs, removes the 12 YAML items, rescales the last 10 days
   of cell history in the recorder (mV → V) and starts HA again. Until step 4
   the 12 entities show "unavailable".
4. Flash the island: `pio run -e mhetesp32minikit_ota -t upload`. Within
   seconds HA shows the device **LiFePO_Island 1** with 26 entities; the 12
   old ones keep their entity IDs, history and statistics.
5. Check in HA: `sensor.lifepo_island_cell_1` shows ~3.3 V, the energy
   dashboard still has the island's history,
   `switch.lifepo_island_load` switches, and the read-only system test passes
   (docs/test.md, section 3).
6. Optional, any time later, HA may keep running: rescale the long-term cell
   history in the `homeassistant` InfluxDB (≈ 24.5 million points since
   2024-05, server-side `SELECT … INTO`, month by month):

   ```bash
   tools/ha_migrate.py rescale-influx --dry-run   # counts only
   tools/ha_migrate.py rescale-influx
   ```

   Only points above 100 are touched, so a second run changes nothing.

If 4.2 was flashed *before* step 3, discovery has already created duplicate
entities (`sensor.lifepo_island_1_*`); `run` removes them before the rename
(`plan` lists them).

Rollback: `tools/ha_migrate.py rollback <stamp>` restores the three files and
restarts HA. Then flash 4.1 again, or let 4.2 run; its entities then appear
next to the YAML ones under new IDs. An InfluxDB rescale is not undone by the
rollback (that would be `value * 1000` for the cell points before the
migration time).

## Backup and restore

Nothing on the device needs a backup: firmware from git, settings are
compile-time defaults plus NVS host overrides (documented by
`GET /api/netconfig`). Data lives in InfluxDB (backed up with the server).

Restore on new hardware:

1. Flash via USB: `pio run -e mhetesp32minikit_ser -t upload`.
2. Join `job.nat2.ssid` in the WiFiManager portal.
3. If hosts were overridden: replay them with `POST /api/netconfig`.
4. Verify with the read-only system test (docs/test.md, section 3).
