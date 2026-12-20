vzlogger
=========
  * is a part of the volkszaehler.org smart meter
  * is a tool to read and log measurements of a wide variety of smart meters and sensors to the volkszaehler.org middleware
  * can run as a daemon or via cron
  * includes a tiny onboard http daemon to serve realtime readings
  * is written in C++ and should run on most embedded devices which conform to the POSIX standard

Feel free to implement support your own hardware ;)

About this fork
---------------

This is [isarrider/vzlogger](https://github.com/isarrider/vzlogger), a fork of [volkszaehler/vzlogger](https://github.com/volkszaehler/vzlogger). It follows upstream `master` and adds the changes below. This fork's `master` contains all of them, and the [prebuilt Docker image](#prebuilt-image) is built from it. Each change goes through a PR into this fork first, and fixes are then proposed upstream from a branch of their own that is based on upstream `master`. Once upstream merges a change, its row is removed from the table, and the [upstream PR history](#upstream-pr-history) shows it as merged.

| Change | Configuration | In this fork | Upstream |
|---|---|---|---|
| **InfluxDB: no data loss during database outages, and the outage is visible in the log.** Previously, readings were lost while InfluxDB was unreachable, and the data had a gap for the outage. Readings are now kept in a send queue and only removed once InfluxDB has accepted them, so the gap is filled in once the database is back. The oldest readings are dropped first when the queue is full. **Log:** Each outage logs one line when it starts and one when it ends, both warnings, so they show up at `verbosity` 3 or higher: `InfluxDB insert failed, keeping the readings queued for retry until the database is back` at the first failed insert, and at the first successful insert afterwards the outage duration and what happened to the queued readings, e.g. `InfluxDB insert succeeded again after an outage of 10.0 min: sent 50 queued readings, 250 still queued, 301 dropped`. If the queue overflows, `Send queue full (max_buffer_size 300), dropping the oldest readings until the database is back.` is logged once; the number of dropped readings is in the "succeeded again" line. The CURL and HTTP error lines of every failed attempt are logged as before. A remaining backlog is delivered with the next requests (`max_batch_inserts` readings each, about one per second), so even the backlog of a one-day outage at one reading per second is gone after about 20 seconds. Once per full local hour, each channel with at least 180 readings waiting to be sent also logs how many there are and about how much memory they use, e.g. `481 readings waiting to be sent (channel buffer and send queue, about 30.1 KiB)`. It is a warning, so it shows up at `verbosity` 3 or higher. Below 180 readings nothing is logged, so the log stays quiet when everything works. It works for the Volkszaehler API as well. | `max_buffer_size` on the InfluxDB channel limits the queue, `max_batch_inserts` sets the readings per request | [#1](https://github.com/isarrider/vzlogger/pull/1), [#2](https://github.com/isarrider/vzlogger/pull/2), [#21](https://github.com/isarrider/vzlogger/pull/21), [#17](https://github.com/isarrider/vzlogger/pull/17), [#28](https://github.com/isarrider/vzlogger/pull/28) | pending: [#716](https://github.com/volkszaehler/vzlogger/pull/716), branch [`upstream/influxdb-keep-readings-on-outage`](https://github.com/isarrider/vzlogger/tree/upstream/influxdb-keep-readings-on-outage) |
| **Docker: builder on `alpine:latest` again.** The builder stage was pinned to `alpine:3.20` to get the build working. With current Alpine (GCC 15.2, CMake 4.2) it builds again on all five platforms, and the builder and runtime stage use the same Alpine release again, so the binary runs against the library versions it was built with. | – | [#10](https://github.com/isarrider/vzlogger/pull/10) | pending: [#718](https://github.com/volkszaehler/vzlogger/pull/718), branch [`fix/dockerfile-alpine-latest`](https://github.com/isarrider/vzlogger/tree/fix/dockerfile-alpine-latest) |
| **SML: known meter bugs are fixed, with one log line per month instead of one per error.** Some meters send a wrong byte in the transaction ID of a message while both CRCs were calculated over the correct ID (EasyMeter Q3A: about every 10 minutes, see [the finding](#finding-easymeter-q3a-sends-a-wrong-transaction-id-every-10-minutes)). libsml dropped that message and logged `crc mismatch, dropping message` each time, although the readings are not affected. vzlogger now knows this bug: a frame with a CRC error that matches it exactly is fixed before parsing, and once a month one line says how many frames were fixed, e.g. `SML: 4464 frames fixed since 2026-12-01 00:00: EasyMeter Q3A sent the transaction ID of SML_PublicOpen.Res 3 too low (readings intact, no data lost)`. Other CRC errors are counted in a second monthly line. More meters can be added to the table, see [known meter bugs](#known-meter-bugs). | none, always on; the monthly line needs `verbosity` 3 or higher | [#25](https://github.com/isarrider/vzlogger/pull/25), [#26](https://github.com/isarrider/vzlogger/pull/26), [#27](https://github.com/isarrider/vzlogger/pull/27) (earlier versions with a `repair_crc_errors` option, replaced), [#29](https://github.com/isarrider/vzlogger/pull/29), [#30](https://github.com/isarrider/vzlogger/pull/30), [#31](https://github.com/isarrider/vzlogger/pull/31), [#32](https://github.com/isarrider/vzlogger/pull/32) | fork only |
| **SML: `dump_crc_errors` keeps parsing frames with a bad CRC.** Upstream drops the whole frame once its transport CRC is wrong. On an EasyMeter Q3A, the bad CRC comes from a wrong byte in the open message while the readings are intact, so that lost a valid reading about every 10 minutes, see [the finding](#finding-easymeter-q3a-sends-a-wrong-transaction-id-every-10-minutes). Here the frame is logged and then parsed, and libsml drops only the corrupted message(s). | `"dump_crc_errors": true` on an SML meter | [#20](https://github.com/isarrider/vzlogger/pull/20) | pending: [#720](https://github.com/volkszaehler/vzlogger/pull/720), branch [`upstream/sml-dump-keep-parsing`](https://github.com/isarrider/vzlogger/tree/upstream/sml-dump-keep-parsing) |
| **Config: no read past a short channel UUID in the log.** When a channel is set up, vzlogger logs `New channel initialized (uuid=...%s …)` with the last 6 characters of the UUID, taken as `uuid + 30`. `config_validate_uuid()` checks the characters but not the length, so a shorter UUID passes, e.g. a placeholder like `"1234"` with the InfluxDB or MQTT API, and `printf` read past the end of the string. Now the whole UUID is printed if it is 30 characters or shorter; full UUIDs are logged as before. Found with AddressSanitizer during the tests of [#32](https://github.com/isarrider/vzlogger/pull/32). | – | [#34](https://github.com/isarrider/vzlogger/pull/34) | pending: [#721](https://github.com/volkszaehler/vzlogger/pull/721), branch [`upstream/channel-log-short-uuid`](https://github.com/isarrider/vzlogger/tree/upstream/channel-log-short-uuid) |
| **Prebuilt multi-arch Docker image.** GitHub Actions builds the image for amd64, arm64, arm/v7, arm/v6 and riscv64 and publishes it as `ghcr.io/isarrider/vzlogger`, see [Docker](#docker) below. | – | [#4](https://github.com/isarrider/vzlogger/pull/4) | fork only |

### Upstream PR history

| PR | What | State |
|---|---|---|
| [#517](https://github.com/volkszaehler/vzlogger/pull/517) | Docker: smaller image (`buster-slim` base, no `VOLUME`). The image has since moved to Alpine. | merged (April 2022) |
| [#574](https://github.com/volkszaehler/vzlogger/pull/574) | Docker: parallel build, `make -j $(nproc)` | merged (February 2023) |
| [#703](https://github.com/volkszaehler/vzlogger/pull/703) | InfluxDB: log how many readings are still undelivered in the buffer | closed, superseded by [#716](https://github.com/volkszaehler/vzlogger/pull/716) |
| [#711](https://github.com/volkszaehler/vzlogger/pull/711) | OBIS identifiers in the local HTTP server's JSON output, first version | closed, superseded by [#713](https://github.com/volkszaehler/vzlogger/pull/713) |
| [#712](https://github.com/volkszaehler/vzlogger/pull/712) | OBIS identifiers in the local HTTP server's JSON output, second version | closed, superseded by [#713](https://github.com/volkszaehler/vzlogger/pull/713) |
| [#713](https://github.com/volkszaehler/vzlogger/pull/713) | OBIS identifiers in the local HTTP server's JSON output: an `obis` field per channel, e.g. `"obis": "1-0:1.8.0"` | merged (June 2026, in 0.8.10) |
| [#716](https://github.com/volkszaehler/vzlogger/pull/716) | InfluxDB: no data loss during database outages, with outage logging | open |
| [#718](https://github.com/volkszaehler/vzlogger/pull/718) | Docker: builder on `alpine:latest` again | open |
| [#719](https://github.com/volkszaehler/vzlogger/pull/719) | SML: `dump_crc_errors` option to log raw frames with a bad CRC, see [below](#sml-dumping-frames-with-a-bad-crc) | merged (November 2026, after 0.8.10) |
| [#720](https://github.com/volkszaehler/vzlogger/pull/720) | MeterSML: keep parsing SML frames with a bad transport CRC, so `dump_crc_errors` no longer drops readings, see [below](#sml-dumping-frames-with-a-bad-crc) | open |
| [#721](https://github.com/volkszaehler/vzlogger/pull/721) | Config: don't read past a short channel UUID when logging it | open |

To see the exact difference against upstream: [compare volkszaehler:master...isarrider:master](https://github.com/volkszaehler/vzlogger/compare/master...isarrider:vzlogger:master).

### SML: dumping frames with a bad CRC

    "meters": [{
        "protocol": "sml",
        "device": "/dev/ttyUSB0",
        "dump_crc_errors": true,
        ...
    }]

The dump shows what was corrupted: random single bits point to the optical link (head alignment, ambient light), missing or repeated bytes point to the serial side or a second process reading the same device, and the same byte wrong in every frame points to the meter itself (see below). To pull the dumps out of the Docker log:

    docker logs vzlogger 2>&1 | grep -A20 "transport CRC mismatch"

The log timestamps are in the container's time zone, which is UTC unless the container sets `TZ`.

In this fork, frames with a bad transport CRC are logged and then still parsed, so libsml drops only the corrupted message(s) and readings in intact messages of the same frame still arrive, the same as without the option. Upstream (#719 as merged) drops the whole frame instead, so there the option is for diagnosis only and should be turned off afterwards.

#### Finding: EasyMeter Q3A sends a wrong transaction ID every ~10 minutes

The CRC errors on an EasyMeter Q3A (`ESY` server ID, extended data set after PIN entry, 552-byte frames, one telegram per second) turned out not to be line noise. 25 dumped frames from about 5 hours (2026-11-22/23) all show the same pattern:

| What | Result |
|---|---|
| Which message is corrupted | always the first one, `SML_PublicOpen.Res`; the `GetList.Res` with the readings and `SML_PublicClose.Res` have valid CRCs in every frame |
| Which byte | always offset `0x13` in the frame: the last byte of the open message's transaction ID |
| How it is wrong | always exactly 3 lower than the correct value, e.g. sent `…5b64`, correct `…5b67` |
| Evidence | with that one byte set to the +3 value, both the message CRC and the transport CRC are correct, in all 25 frames, and no other single-byte change does that; the corrected ID also matches the end of the request file ID in the same message and is one below the transaction ID of the `GetList.Res` that follows |
| Timing | intervals are multiples of 600 s, in two separate 10-minute rhythms; about 136 per day |

So the meter calculates both CRCs over the correct transaction ID and then sends a different byte, apparently because something in the meter changes that byte every 10 minutes while a telegram is being built. The optical link is fine.

What it means in practice:

| Setup | Effect of these frames |
|---|---|
| Without `dump_crc_errors`, before this fork's CRC check | 🟢 no readings lost: libsml drops only the open message and logs `crc mismatch, dropping message`; the readings in the same frame arrive |
| This fork (always) | 🟢 no readings lost and no log line: the byte is fixed as a [known meter bug](#known-meter-bugs), one line per month says how many frames were fixed |
| With `dump_crc_errors`, this fork | 🟢 no readings lost: frames with this bug are fixed and not dumped; only other (unknown) CRC errors are logged as hex and then parsed as above |
| With `dump_crc_errors`, upstream | 🟡 one reading lost per error (about every 10 minutes), because the whole frame is dropped; in Grafana this shows up as a 2 s step, or as a repeated value when the query uses `fill(previous)`; the meter counters (1.8.0 etc.) are not affected |

Similar periodic CRC errors have been reported for the EasyMeter Q3M with other SML readers, without the cause being identified.

#### Known meter bugs

There is no option for this; it always runs, but only on frames that have a CRC error. The section "Known meter bugs" in [`MeterSML.cpp`](src/protocols/MeterSML.cpp) has a table of meters with a known bug. If a frame with a CRC error matches an entry exactly, the wrong byte is fixed before libsml parses the frame:

| Rule | Why |
|---|---|
| The frame must start with the bytes of the entry (EasyMeter: a message with a transaction ID starting with `ESY`) | only that meter is touched |
| Only the one known byte is changed, by the known amount (EasyMeter: last byte of the `SML_PublicOpen.Res` transaction ID, +3) | nothing else is guessed or searched for |
| The fixed byte is never in `SML_GetList.Res`, the message with the readings | libsml still checks that message's CRC itself, so a corrupted reading is always dropped, never hidden |
| The CRC of the fixed message itself and the transport CRC must both be valid after the fix, otherwise the frame is put back as received | any other error is handled as before: libsml logs `crc mismatch, dropping message`, `dump_crc_errors` dumps the frame |
| Why the message CRC too | with the transport CRC alone, noise anywhere else in a frame from this meter was counted as the bug in about 1 of 32 768 noise frames, because the +3 made the transport CRC match by chance; the readings were never affected (libsml still dropped them), but the monthly line said "no data lost". Noise outside the fixed message leaves that message intact, the +3 breaks it, and a one-byte change is always detected by a 16-bit CRC, so this can no longer happen ([#32](https://github.com/isarrider/vzlogger/pull/32)) |

Once a month, at the first frame after the month has changed, one warning line per bug that was seen says how many frames were fixed, and one more line counts all other (unknown) CRC errors, e.g. noise on the optical link. libsml logs each of those and drops the corrupted messages, which can include readings, so a regular count here points to a problem with the reading head. A month without CRC errors logs nothing:

    SML: 4464 frames fixed since 2026-12-01 00:00: EasyMeter Q3A sent the transaction ID of SML_PublicOpen.Res 3 too low (readings intact, no data lost)
    SML: 3 frames with unknown CRC errors since 2026-12-01 00:00 (corrupted messages dropped by libsml, readings may be lost)

- The month change follows the time zone of the vzlogger host or container. A Docker container uses UTC unless `TZ` is set, e.g. `TZ=Europe/Berlin`.
- The counter lives in memory, so after a restart the first line starts at the time of the restart.
- The month check runs before the CRC check, so a frame with an error in the first second of a month is counted in the new month.
- To add a meter, add an entry to `kKnownBugs` with the bytes that identify it, the offset of the wrong byte and the correction; the comment there describes the rules. Frames dumped with `dump_crc_errors` show what is wrong.

| Setup on an EasyMeter Q3A | Readings | Log |
|---|---|---|
| Upstream | 🟢 complete | 🟡 one `crc mismatch, dropping message` line about every 10 minutes |
| This fork | 🟢 complete | 🟢 one line per month |
| This fork with `dump_crc_errors` | 🟢 complete | 🟢 the same: fixed frames are not dumped, only unknown CRC errors |

What happens, step by step, for every frame:

1. The transport CRC is checked (X.25 or Kermit, like libsml accepts per message). If it is correct, the frame is parsed as usual.
2. If it is wrong and the frame starts like a table entry (EasyMeter: `76 0b 45 53 59`), byte `0x13` gets +3. If the open message's CRC and the transport CRC are both valid now, the fix is kept and counted. Otherwise the byte is set back, so the frame is exactly as received.
3. Every other frame with a CRC error is counted as unknown, dumped if `dump_crc_errors` is on, and parsed: libsml drops only the corrupted message(s) and logs `crc mismatch, dropping message` for each.
4. Before all of this, the month is checked; at the first frame of a new month the two lines above are logged (only for counters above 0), and the counters start again.

#### How the CRC handling evolved

The fix went through several versions in this fork; each was replaced for the reason given:

| Version | What it did | Why it was replaced |
|---|---|---|
| [#20](https://github.com/isarrider/vzlogger/pull/20) | `dump_crc_errors`: log frames with a bad CRC as hex, keep parsing them | still in use; this is how the EasyMeter bug was found |
| [#25](https://github.com/isarrider/vzlogger/pull/25) | option `repair_crc_errors`: search for a transaction ID byte that makes the CRCs match, and repair it | 🔴 not safe: the transport CRC covers each message with its own CRC, so the two CRCs are not independent, and the search found a match by chance in about 4 % of the frames with a corrupted reading |
| [#26](https://github.com/isarrider/vzlogger/pull/26) | predict the ID from the neighbouring messages instead of searching | safe, but a config option only for one meter |
| [#27](https://github.com/isarrider/vzlogger/pull/27) | detailed monthly CRC report (kinds, first/last, average interval), logged even without errors | log every month without need |
| [#29](https://github.com/isarrider/vzlogger/pull/29) | no option; classify every bad frame, leave the broken open message out when parsing; report only on errors | about 1,000 lines of code and tests for one meter bug |
| [#30](https://github.com/isarrider/vzlogger/pull/30) | table of known meter bugs, fix one known byte, one line per month | unknown CRC errors were no longer in the monthly report |
| [#31](https://github.com/isarrider/vzlogger/pull/31) | second monthly line for unknown CRC errors | counting could be wrong in rare cases, see next row |
| [#32](https://github.com/isarrider/vzlogger/pull/32) | the fixed message's CRC must be valid too; month check before the CRC check | current version |

| | Before #25 | #25–#27 (option on) | #29 | #30 | #31 + #32 (now) |
|---|---|---|---|---|---|
| Option needed | – | 🟡 yes | 🟢 no | 🟢 no | 🟢 no |
| libsml lines from the EasyMeter bug | 🔴 ~4,200 a month | 🟢 0 | 🟢 0 | 🟢 0 | 🟢 0 |
| Monthly lines on the EasyMeter | – | 2–3 (1 even in a month without errors) | 2 | 1 | 1–2 |
| Unknown CRC errors in the monthly report | – | 🟢 per kind | 🟢 per kind | 🔴 no | 🟢 one total |
| Code compared to before #25 | – | ~+700 | ~+1,000 | ~+105 | ~+150 |

#### Tests

Done for [#32](https://github.com/isarrider/vzlogger/pull/32) on 30 real frames from an EasyMeter Q3A (5 good ones and the 25 dumped frames with the bug). Every corrupted frame went through the same steps as `MeterSML::read()`, and its readings were compared with the original frame and with a plain libsml parse:

| Test | Cases | Result |
|---|---|---|
| The EasyMeter bug itself | 30 | 🟢 all fixed, only byte `0x13` changed |
| Every single-byte corruption at every position | 4,031,550 | 🟢 no wrong reading added by the fix; 0 counted as the bug (151 before #32) |
| Byte `0x13`, all 255 wrong values | 7,650 | 🟢 only the value 3 too low is fixed |
| The bug plus noise elsewhere in the same frame | 300,000 | 🟢 byte `0x13` always correct afterwards |
| 2–8 random bytes, scattered and in bursts | 600,000 | 🟢 no wrong reading added; 0 counted as the bug (16 before #32) |
| One lost or one extra byte | 30,720 | 🟢 0 counted as the bug |
| Truncated frames (every length), ID wrap-around, with AddressSanitizer and UBSan | 555 | 🟢 clean |
| Frame changed although not fixed | all of the above | 🟢 0 |

End to end, vzlogger read the frames through a pty with the clock moved by `faketime`, and the expected monthly lines were checked exactly: across a month change, only good frames (no line), only noise, `dump_crc_errors` (only unknown errors dumped), the first frame after start being a bug frame, a restart in the middle of a month, three month changes in a row, and vzlogger itself under AddressSanitizer/UBSan. With VictoriaMetrics behind the InfluxDB API, 3,000 frames gave 2,909 of 2,909 expected values on both channels; the 91 frames with noise in the readings gave none, as they should. The test scripts are not part of the repository.

#### Open points and findings

| Point | Effect | Status |
|---|---|---|
| **ID wrap-around not seen yet.** If the correct last byte is `00`–`02`, the meter sends `fd`–`ff`. If it then also changes the byte before (a borrow), the +3 does not restore the ID | 🟡 such frames are counted as unknown CRC errors and logged by libsml, up to about 1 % of the bug frames (~50 a month); readings are intact either way. The 25 dumped frames had correct last bytes between `07` and `ff` | watch the first monthly report: an "unknown" count around 50 every month means this; it is then one more table entry |
| **libsml accepts two CRC variants per message** (X.25 or Kermit) | 🟢 a corrupted reading passes by chance in about 1 of 190,000 corrupted frames (21 of 4 million single-byte corruptions); the same in upstream and unaffected by this fork | not changed |
| **This fork's transport CRC check** accepts the same two variants | 🟢 about 1 of 70,000 corrupted frames is not counted as unknown; libsml still checks every message | not changed |
| **Upstream: reading past a short channel UUID.** `New channel initialized (uuid=...%s …)` prints `uuid + 30`, and `config_validate_uuid()` does not check the length, so a UUID shorter than 30 characters (e.g. a placeholder with the InfluxDB or MQTT API) makes `printf` read past its end | 🟢 none with real 36-character UUIDs; otherwise garbage in that log line, found with AddressSanitizer | fixed in this fork ([#34](https://github.com/isarrider/vzlogger/pull/34)), pending upstream ([#721](https://github.com/volkszaehler/vzlogger/pull/721)) |
| **vzlogger did not always exit on SIGTERM** in the tests after the serial device had gone away | 🟢 at most a slow `docker stop` (Docker kills it after 10 s) | not investigated |

Installation
---------------
To install, follow the detailed installation instructions at http://wiki.volkszaehler.org/software/controller/vzlogger/installation_cpp-version

If you're impatient you can quickstart using (Debian Bookworm or Ubuntu 24.04 LTS):

    sudo apt-get install extrace git-core cmake libtool dh-autoreconf uuid-dev libmicrohttpd-dev \
        build-essential pkg-config libgnutls28-dev libssl-dev libmosquitto-dev libgcrypt20-dev libcurl3-dev \
    	libunistring-dev libssl-dev libsasl2-dev libcurl4-openssl-dev uuid-dev libtool libltdl-dev

Then run the installation:

    wget https://raw.github.com/volkszaehler/vzlogger/master/install.sh
    sudo bash install.sh
    
Docker
------

### Prebuilt image

GitHub Actions builds the image for amd64, arm64, arm/v7, arm/v6 (e.g. Raspberry Pi with a 64-bit or 32-bit OS) and riscv64 and publishes it to the GitHub Container Registry, so you don't have to build it yourself. Docker picks the right architecture automatically:

     docker pull ghcr.io/isarrider/vzlogger:latest

| Tag | Built from |
|---|---|
| `latest` | the newest commit on `master` (also rebuilt weekly for base image updates) |
| `sha-<commit>` | a specific commit on `master` |
| `1.2.3`, `1.2`, `1` | release tags `v1.2.3` |

To use it, replace `vzlogger` at the end of the `docker run` command below with `ghcr.io/isarrider/vzlogger:latest`.

### Building it yourself

You can also build a docker image:

     docker build -t vzlogger .
     
Note, that this will use the newest vzlogger from volkszaehler github (not your local clone).
You can start it:

     docker run --restart=always -v /home/pi/projects/vzlogger-docker:/etc \
     --device=/dev/serial/by-id/usb-FTDI_FT230X_Basic_UART_D30A9U5N-if00-port0 \
     --name vzlogger -d vzlogger

where /home/pi/projects/vzlogger-docker is the path to the directory containing the vzlogger.conf file and
/dev/serial/by-id/usb-FTDI_FT230X_Basic_UART_D30A8U6N-if00-port0 is your device. You can pass several devices if you have them.

Debian and Raspberry Pi OS Packages
-------------

[![Hosted By: Cloudsmith](https://img.shields.io/badge/OSS%20hosting%20by-cloudsmith-blue?logo=cloudsmith&style=flat-square)](https://cloudsmith.com)

We now build Debian packages for amd64, armhf and arm64. Armel, which would be
needed for Debian on RPi 1 hardware, is not supported.

[Raspberry Pi OS packages for armhf](
https://cloudsmith.io/~volkszaehler/repos/volkszaehler-org-project/packages/?q=distribution%3Araspbian+AND+architecture%3Aarmhf) 
are also part of our releases. Unfortunately 
Debian armhf packages do not run on Raspberry Pi 1 although the architecture 
has been named armhf in Raspbian. Using "Raspbian armhf" packages fixes that.
For RPi 2 and above Debian packages run on Raspberry Pi OS. 

Our packages are built with MQTT support. The package that is in Debian is 
built without OMS support while starting with 0.8.7 ours is. 

The packages attached to the release are meant for Debian forky. The full set
of packages is provided through a repository graciously provided by 
[Cloudsmith](https://cloudsmith.com).

The setup of the repository is also 
[explained by Cloudsmith](https://cloudsmith.io/~volkszaehler/repos/volkszaehler-org-project/setup/#formats-deb).
The easy way to do it is running 
```
curl -1sLf \
  'https://dl.cloudsmith.io/public/volkszaehler/volkszaehler-org-project/setup.deb.sh' \
  | sudo -E bash
```
If you do it the easy way you should however be aware of the high amount of 
trust you put into cloudsmith not beeing compromised. As an alternative there 
is the manual way to achive the same result. That starts with adding a file to
/etc/apt/sources.list.d/ containing
```
deb [signed-by=/usr/share/keyrings/volkszaehler-volkszaehler-org-project-archive-keyring.gpg] https://dl.cloudsmith.io/public/volkszaehler/volkszaehler-org-project/deb/debian trixie main
deb-src [signed-by=/usr/share/keyrings/volkszaehler-volkszaehler-org-project-archive-keyring.gpg] https://dl.cloudsmith.io/public/volkszaehler/volkszaehler-org-project/deb/debian trixie main
```
You need to replace trixie with your distro and debian with raspbian in case
you are using an RPi 1. You also need to retrieve our repository key as a 
trusted one. 
```
curl -1sLf "https://dl.cloudsmith.io/public/volkszaehler/volkszaehler-org-project/gpg.21DBDAC56DF44DA1.key" | \
	gpg --dearmor > /usr/share/keyrings/volkszaehler-volkszaehler-org-project-archive-keyring.gpg
```

After that you can do the usual
```
apt update
apt install vzlogger
```

In addition an official Debian vzlogger package is in trixie and unstable.

OMS Support
-------------

We have packaged libmbus and are building our package with OMS support since 
0.8.7. Since we have no idea about usage and usability of our OMS support we
wold appreciate a short note from anyone using it or trying to use it in our 
[Future of OMS support](https://github.com/volkszaehler/vzlogger/issues/650) 
issue.


Mailing List
-------------
If you have questions, contact the volkszaehler mailing lists:

  * Users mailing list: https://demo.volkszaehler.org/mailman/listinfo/volkszaehler-users
  * Developers mailing list: https://demo.volkszaehler.org/mailman/listinfo/volkszaehler-dev

More information is available in our wiki:
http://wiki.volkszaehler.org/software/controller/vzlogger
