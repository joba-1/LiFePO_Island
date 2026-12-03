# Battery reserve policy

Status: implemented in 5.0.0 (`include/Protection.h`, glue in `src/main.cpp`), tested on the bench only.
Not yet deployed to the island; wiring review pending (see [wiring-check.md](wiring-check.md)).

## Goal

When the sun stays dark (holiday), the battery must keep **charger and ESP alive for at least 2 weeks, better a
month**, and the cells must never get near damaging voltages. Observed: charger + ESP draw about 1 W, which the
BMS does not see (0.00 A); 14 days are 340-540 Wh (10-15 %), 30 days 720-1150 Wh (21-33 %) of 3.48 kWh.

## Ladder

Charger and BMS act first. This software follows with a margin, and it alone decides when things come back.

| Level | Enter when (debounced: 6 evaluations of 10 s in a row) | Does |
|---|---|---|
| `normal` | | everything allowed |
| `load-cut` | BMS SoC <= **13 %** (15 % target of charger/BMS minus 2), **or** the lowest cell, lifted by its sag (below), < **3.19 V** | forces the charger load off if it is still on (the charger or BMS did not cut it), refuses any "load on" (web, MQTT, button, old forms), logs |
| `sleep` | SoC <= 10 % or lowest cell (lifted by its sag) < 3.15 V, **and** at least 30 min after the load was cut | ESP deep sleep schedule: awake 3 min, asleep 30 min |
| `critical` | SoC <= 3 % or lowest cell < 2.95 V (any current) | as sleep but 6 h asleep; discharge FET off (only if enabled), charge FET stays on |

Leaving: `load-cut` needs **SoC >= 30 % and lowest cell (lifted by its sag) >= 3.20 V**; `sleep` needs SoC >= 15 % and cell >= 3.25 V;
`critical` needs SoC >= 8 % and cell >= 3.05 V. Without a known SoC (BMS data stale) a level is **held**, never released.
"SoC" is the BMS counter minus its known offset (see "The BMS counter").
When the cut ends the load is switched on again only if the user last wanted it on. A "load on" that was refused
during the cut counts as wanting it on: the answer says so ("it comes back on by itself at 30 %"), and switching
it off again cancels that.

The charger's own cut (its `BatUvp`, see below) and the BMS's discharge cutoff are expected to act at about 15 %.
They are not relied upon: a load that is on while the level is `load-cut` is switched off, with the log line
saying the charger and the BMS did not cut it.

## Why both SoC and cell voltage (data: InfluxDB `Status`, 2023-2026, resting samples)

Average cell voltage at rest per BMS SoC: 5-10 % 3.14 V, 10-15 % 3.215 V, 15-20 % 3.230 V, 20-25 % 3.257 V,
25-30 % 3.285 V, 40-50 % 3.295 V, 60-70 % 3.277 V.

* **Below about 12 %** the curve is steep (about 15 mV per point): the voltage tells the SoC to 1-2 points.
* **12-20 %** about 4 mV per point, scatter +/- 15 mV: +/- 4 points. Good enough for the cut level.
* **Above 20 %** it is flat (1-2 mV per point, plateau 3.26-3.30 V up to 90 %): the voltage cannot tell 25 % from
  40 %. The 30 % "back on" **cannot** be derived from the voltage.
* At the same reported SoC (20-30 %) the median voltage differed by 36 mV between two dark periods (3.235 V and
  3.271 V): counter drift, temperature and hysteresis together. In the flat region that is about 10 points.

So the cut has an independent witness (the weakest cell on the knee). The release uses the BMS counter: **the
resume level only has to be right to about +/- 5 points** (user decision 2026-10-23: back on at a real 25 % or 35 %
is precise enough), so the plateau does not matter for it, and no second witness is needed.

## Cell voltage under load: sag compensation

Under discharge the cells read lower than at rest, by I x R. Measured from 13,900 current steps (>= 1 A within 15 s)
in the island history, per cell, from the BMS pack voltage / 4:

| Cell temperature (battery box probe) | R per cell, p25 | median |
|---|---|---|
| >= 22 C | 1.04 mOhm | 1.42 mOhm |
| 15-22 C | 1.09 | 1.45 |
| 8-15 C | 1.28 | 1.63 |
| < 8 C | 1.56 | 2.01 |

At 35 A that is 40-70 mV, as much as the whole span between 15 % and 30 % on the flat curve, so the voltage
trigger cannot ignore the load. Rule: **effective cell voltage = lowest cell + discharge current x 1.0 mOhm**
(capped at +100 mV), compared with the cut, sleep and release levels. 1.0 mOhm is below the p25 of every temperature,
so the correction errs towards cutting early and releasing late, also in the cold (2.0 mOhm). While charging the
cell reads high, so a low value is really low: no correction. The critical level uses the **raw** voltage at any
current. The event text shows the correction: `lowest cell 3150 mV + 35 mV sag at 35.0 A < 3190 mV`.
(The current is the one the BMS measures: consumers wired past the BMS shunt are not in it, see
[wiring-check.md](wiring-check.md).)

## The BMS counter

In normal cycling the counter re-syncs when the pack is full: it reached "100 %" 1474 times in the history and read
98-99 % just before in 1465 of them. The risk is a long dark period without a full charge: the BMS does not see the
charger's and the ESP's current (about 1 W, 0.7 % of the capacity per day), so the counter reads too high by roughly
**10 points after 14 days and 20 after a month**.

**Counter offset (implemented):** when the cell voltage triggers a level while the counter still says more than
that level's SoC (for example the cut at the knee while the counter says 40 %), the difference (40 - 13 = 27
points) is remembered and subtracted from the counter until it reads 100 % again (a full charge re-syncs it). So
the release waits for real charge (counter 57 % = 30 %) and the load does not flap around the knee in the morning
sun; the next cut comes earlier as well. A cut by the counter itself learns nothing. The offset only grows until it
is cleared, is kept across deep sleep and restarts, shows in the events (`counter 40 % reads 27 points high until
full`, `soc 30 % (counter 57 % - 27) >= 30 %`), in `/api/live` `protection.socOffset`, MQTT and InfluxDB
`SocOffset`. A cut caused by a cold or weak cell rather than drift also learns an offset: that errs towards
keeping the load off longer, until the next full charge.

Planned (not implemented): subtract the unmetered idle draw (about 1 W, 0.03 points per hour) from the counter for
as long as no full charge has happened, which keeps it within the +/- 5 points after about two weeks and is safe
when it is a little too large (cut earlier, resume later). An energy ledger from the charger's counters was
considered for the release and dropped: with the +/- 5 points tolerance it is not needed.

## Observability: who did what and why

Every action is one event, in four places:

* syslog (NOTICE): `PROTECTION [software] load off: <why> (level load-cut, soc 13 %, lowest cell 3190 mV, pack 12.81 V)`
* MQTT `LiFePO_Island/<n>/status/Protection` (retained JSON: level, source, action, why, soc, cellMv, packV, socOffset)
* InfluxDB measurement `Protection` (tag `Source`, fields `Action`, `Why`, `Level`, `SocOffset`, `Soc`, `CellMin`, `PackV`)
* `GET /api/live` `protection` (`level`, `loadInhibited`, `socOffset`, `enforce`, `lastEvent`) and the page (Protection card)

When the BMS data is stale the BMS values are not reported as if they were current: syslog says `BMS data stale`,
MQTT has `null` for soc and packV, and the Influx point has no `Soc`, `CellMin` and `PackV`.

Sources: `software` (this policy), `charger` (a load change this device did not command: its own protection, a
schedule or the switch on the charger; the line says if the charger reports battery low voltage), `web`, `mqtt`,
`button` (refused "load on" requests), `idle` (idle switch-off, below). Wake-ups: `PROTECTION woke from deep sleep after N min, level ...`.

## What is enforced (build flags)

| Flag | Island | Bench | Meaning |
|---|---|---|---|
| `PROT_ENFORCE_LOAD` | 1 | 1 | force the load off / on again |
| `PROT_ENFORCE_SLEEP` | 1 | 1 | deep sleep schedule |
| `PROT_ENFORCE_FET` | **0** | 1 | discharge FET off at critical: not before the wiring is verified (the FET may also cut the charger and the ESP) |

With a flag off the event is logged as `would ...`, once per episode. The bench uses short timers (`[bench_reserve]`
in `platformio.ini`) so every level runs in minutes.

State (level, debounce, time since the cut, counter offset, user intent, "discharge FET cut by us") is kept in
`RTC_NOINIT_ATTR` memory (`Protection::Persist`, with magic and checksum): it survives deep sleep **and software
resets** (restart, OTA, watchdog, crash), so a restart in `load-cut` still switches the load on again at the release,
and a restart in `critical` still switches the discharge FET on again. (`RTC_DATA_ATTR` would not do: the bootloader
re-initializes it on every boot that is not a deep sleep wake-up.) The page shows `restored level ... after a
restart`. A power cycle loses it: the device starts at `normal` and finds a low level again within a minute, but a
load cut by this software before the power cycle is not switched on again (depends on what the charger does at
power-up: not yet known).

At `critical` the discharge FET command is repeated (every 30 s) while the BMS reports the discharge FET on: after a
BMS reset, or when the BMS's own protection had it off at the time of the first command, so that no command was sent.

## Idle switch-off (5.1.0)

The inverter alone draws 10-11 W (Dec 2025 / Jan 2026, nothing plugged in) or pulses 0 / 11 W (about 6 W mean,
Oct 2026), about 250 Wh a day, while the island yields only 135-160 Wh a day in December and January. So the load
also goes off when nothing uses it: the mean load power (charger `LoadPower`) stays below `thresholdW` (15 W) for
`minutes` (30). The mean is taken over the window, so the inverter's pulses count as idle; while the mean is at or
above the threshold (checked from `settleS` = 120 s on) the window starts again, so the load goes off about
`minutes` after the last use (an e-bike or tool charger that has finished). Readings without fresh charger data
are not counted. Logic: `include/IdleOff.h` (unit tests `test_idleoff`).

The switch-off counts as the user's wish "off" (source `idle`): the reserve release does not switch the load on
again. Switching it on (page, MQTT, Home Assistant, button) starts a new window. The event is
`[idle] load off: nothing in use: mean 6.3 W, below 15 W for 30 min`, in the same four places as the others.

It covers only what hangs on the charger's load output: the old 600 W inverter. The new, larger inverter is tapped
from the pack before the DC switch (docs/wiring-test-plan.md) and is switched by hand only; the BMS discharge FET
might cut it, if its negative is behind the BMS (open).

Settings: build flags `IDLE_OFF_W`, `IDLE_OFF_MIN`, `IDLE_OFF_SETTLE_S` are the defaults; `POST /api/idleoff`
(admin) stores `thresholdW` (1-500) and `minutes` (0 = never, up to 1440) in NVS (namespace `idleoff`).

A winter simulation (Oct 2025 - Mar 2026, measured yield, 3.48 kWh, reserve policy as above) behind this: a
permanent 6 W load needs no cut at all (lowest 34 %), 12 W is cut for 48 days, 24 W for 94 days. A better
low-light MPPT would add only 4-8 days; the idle draw is the lever.

## Deep sleep

Awake `PROT_AWAKE_S` (180 s) after every wake-up, but `PROT_AWAKE_POWERON_S` (30 min) after power on or the reset button (reset reasons power-on and external; software resets, wake-ups from sleep and brown-outs keep the short time, so a flapping supply does not keep the ESP awake), regardless of the battery level, so there is time to look and change things at the device, then the sleep is announced (event, MQTT, InfluxDB), taken 15 s
later, and the timer wakes the ESP again. Over-the-air updates only work in the awake window. The charger and the
BMS keep running; the charger's load switch keeps its state. After a wake-up the restored level holds for one
debounce period (a minute) even if the sun has charged the pack meanwhile: the load may be forced off once and comes
back at the release (seen on the bench).

## Hardware layers (to be aligned, not yet done)

* **Charger:** its real load cutoff is probably `BatUvp` (10.8 V as set), not `LoadUvp` (12.0 V), see the eSmart
  manual: "low voltage output protection point default 10.5 V, recovery 11 V". Test in daylight by raising
  `BatUvp` above the present voltage; then set about 12.8 V (cut) / 13.2 V (recovery). The recovery is voltage
  based and will come early in the morning (charging voltage); this software keeps the load off until 30 %.
* **BMS:** its cell under-voltage level is about 2.5 V (December 2024 data), far too low for a **larger inverter
  that hangs directly behind the BMS and is cut only by the BMS**. Read the real values with *Read from BMS* and
  raise cell UVP to about 2.9-3.0 V (release about 3.1-3.2 V) with the BMS app, or since 5.2.0 with
  `POST /api/bmsset` (read first with `POST /api/bmsparam`; dry run with `dryRun=1`). The island's values read on
  2026-11-15 were 2.2 V cut-off / 2.6 V release; on 2026-12-01 the BMS cut the discharge FET (fault "cell block under
  voltage"), most likely at that level (cell 4 probably fell to ~2.2 V under the inverter's 1.1 A while the ESP slept, so
  the minimum was not recorded; at rest it recovered to 2.55 V, and the FET came back at 2.6 V). **Set on 2026-12-03** (5.3.0 on the island, pack 13.0 V, cells 3.25 V): cell cut-off 2.95 V, release 3.20 V, second level 2.80 V, pack cut-off 11.60 V, release 12.60 V, delay 3 s; the save (`0x2828`) went through and the fresh read afterwards showed the new values. Check the BMS rating (35 A = about
  450 W at 12.8 V) against the inverter.
* **Inverter:** this software switches only the charger's load output. An inverter behind the BMS is cut only by
  the BMS, or by this software's discharge FET action at `critical`, which is **off on the island**
  (`PROT_ENFORCE_FET=0`). The BMS cell UVP was raised to 2.95 V on 2026-12-03, so the BMS now cuts the inverter there (the wiring of the always-on
  path is still unverified).
* **Always-on consumers:** charger and ESP seem to be wired past the BMS discharge FET. They must stay powered so the
  sun can restart the charger. The long sleep at `critical` only saves the ESP's share; the charger's own draw goes
  on, so in a long enough dark period the cells still reach the damaging range (December 2024: 1.2-1.4 V). Only
  hardware can prevent that (open point 3).

## Open points

1. ESP sleep level: "a bit after the load cut, maybe at 18 %" cannot be above the 15 % cut when discharging.
   Implemented as 10 % and at least 30 minutes after the cut; adjust.
2. The idle-draw correction of the BMS counter: see "The BMS counter".
3. Whether `critical` should be able to isolate the pack completely (no automatic recovery): needs rewiring.
