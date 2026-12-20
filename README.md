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
| **SML: frames with a bad CRC are checked, and a monthly CRC report replaces the per-error log line.** Some meters send a wrong byte in the transaction ID of a message while both CRCs were calculated over the correct ID (EasyMeter Q3A: about every 10 minutes, see [the finding](#finding-easymeter-q3a-sends-a-wrong-transaction-id-every-10-minutes)). libsml dropped that message and logged `crc mismatch, dropping message` each time, although the readings are not affected. vzlogger now checks every frame with a bad transport CRC: if the only corrupted part is the transaction ID of the open or close message, which vzlogger does not use, the frame is parsed without that message, so libsml stays quiet. Nothing is repaired and the frame is never changed. Once a month, and only if there were CRC errors, a report says how many there were, of which kind, and whether readings were lost (`readings intact, no data lost`), see [monthly CRC report](#monthly-crc-report). | none, always on; the report needs `verbosity` 3 or higher | [#25](https://github.com/isarrider/vzlogger/pull/25), [#26](https://github.com/isarrider/vzlogger/pull/26) (the earlier `repair_crc_errors` option, removed again), [#27](https://github.com/isarrider/vzlogger/pull/27), [#29](https://github.com/isarrider/vzlogger/pull/29) | fork only |
| **SML: `dump_crc_errors` keeps parsing frames with a bad CRC.** Upstream drops the whole frame once its transport CRC is wrong. On an EasyMeter Q3A, the bad CRC comes from a wrong byte in the open message while the readings are intact, so that lost a valid reading about every 10 minutes, see [the finding](#finding-easymeter-q3a-sends-a-wrong-transaction-id-every-10-minutes). Here the frame is logged and then parsed, and libsml drops only the corrupted message(s). | `"dump_crc_errors": true` on an SML meter | [#20](https://github.com/isarrider/vzlogger/pull/20) | pending: [#720](https://github.com/volkszaehler/vzlogger/pull/720), branch [`upstream/sml-dump-keep-parsing`](https://github.com/isarrider/vzlogger/tree/upstream/sml-dump-keep-parsing) |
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
| This fork (always) | 🟢 no readings lost and no log line: the broken open message is left out when parsing, the error is only counted for the [monthly CRC report](#monthly-crc-report) |
| With `dump_crc_errors`, this fork | 🟢 no readings lost: the frame is logged as hex and then parsed as above |
| With `dump_crc_errors`, upstream | 🟡 one reading lost per error (about every 10 minutes), because the whole frame is dropped; in Grafana this shows up as a 2 s step, or as a repeated value when the query uses `fill(previous)`; the meter counters (1.8.0 etc.) are not affected |

Similar periodic CRC errors have been reported for the EasyMeter Q3M with other SML readers, without the cause being identified.

#### Checking frames with a bad CRC

There is no option for this; it always runs. When a frame's transport CRC is wrong, `sml_check_crc_error()` ([`SmlRepair.cpp`](src/protocols/SmlRepair.cpp)) works out what is corrupted. The frame itself is never changed:

| Rule | Why |
|---|---|
| Exactly one message in the frame has a bad CRC | several bad messages, or a bad transport CRC with all messages intact, point to a different kind of corruption |
| Only that message's **transaction ID** differs from what it should be | the transaction ID isn't used by vzlogger |
| The correct ID is **predicted** from the neighbouring messages (previous + 1, next − 1), and the neighbours must agree | transaction IDs in a frame count up by one |
| With the predicted ID, the message CRC and the transport CRC are both valid (checked on a copy) | confirms that the ID was the only corrupted part, so the readings are intact |
| The corrupted message is `SML_PublicOpen.Res` (first message) or `SML_PublicClose.Res` (last message) | vzlogger only reads `SML_GetList.Res`, so the frame is parsed without that message and libsml has nothing to drop or log; a corrupted ID in `SML_GetList.Res` is only counted, libsml drops that message as before |

The prediction matters. Searching for *any* ID byte that makes the CRC match would not be safe: the transport CRC covers each message together with its own CRC, so the two CRCs are not independent, and among the 2550 possible single-byte changes of a 10-byte ID one matches by chance in about 4 % of all frames with a corrupted reading. The first version ([#25](https://github.com/isarrider/vzlogger/pull/25)) did that search and repaired the frame; [#26](https://github.com/isarrider/vzlogger/pull/26) replaced the search with the prediction. The repair itself, and the `repair_crc_errors` option, were removed again because they only made sense for this one meter: leaving the unused message out gives the same result without changing any received byte. Tested against every possible single-byte corruption of two real frames (212 160 cases) and 400 000 random two-byte corruptions: a corrupted reading is never classified as intact.

Every frame with a CRC error is logged at `debug` level with its kind, e.g.:

    SML CRC error: transaction ID of SML_PublicOpen.Res, last byte 3 too low: readings intact, no data lost

All other frames with a bad CRC are parsed as before: libsml drops only their corrupted messages and logs `crc mismatch, dropping message`.

#### Monthly CRC report

Once a month, at the first frame after the month has changed, a report for the month that has just ended is logged at warning level (so it shows up at `verbosity` 3 or higher). **A month without CRC errors logs nothing.** All lines start with `SML CRC report <month>:`, so they are easy to find:

    docker logs vzlogger 2>&1 | grep "SML CRC report"

Example for an EasyMeter Q3A (a simulated month with the meter's real error pattern, plus three made-up noise errors):

    SML CRC report 2026-12: 2678400 frames, 4467 with a CRC error (0.167 %)
    SML CRC report 2026-12: 4464x transaction ID of SML_PublicOpen.Res, last byte 3 too low: readings intact, no data lost; on average every 10.0 min; first 2026-12-01 00:00:37, last 2026-12-31 23:50:37
    SML CRC report 2026-12: 2x message CRC mismatch in SML_GetList.Res: readings of these frames dropped by libsml; first 2026-12-10 13:00:17, last 2026-12-23 00:01:00
    SML CRC report 2026-12: 1x transport CRC mismatch only, all messages intact: readings intact; at 2026-12-18 00:00:42

| Line | Content |
|---|---|
| First line | number of frames read, how many had a CRC error and their share |
| One line per kind | what was corrupted, whether readings were lost, how often, the average interval (from 3 occurrences on), and the time of the first and last occurrence (or `at <time>` for a single one); most frequent first, at most 20 kinds |

What the kinds tell you:

| Kind | Readings | Likely cause |
|---|---|---|
| `transaction ID of SML_PublicOpen.Res …` or `… SML_PublicClose.Res …`, at a regular interval | 🟢 `readings intact, no data lost` | a meter firmware bug like the EasyMeter's; harmless |
| `transaction ID of SML_GetList.Res …` | 🟡 `readings of these frames dropped by libsml` | as above, but in the message with the readings |
| `message CRC mismatch in SML_GetList.Res`, at random times | 🟡 `readings of these frames dropped by libsml` | noise on the optical link |
| `message CRC mismatch in <other message>` or `transport CRC mismatch only` | 🟢 `readings intact` | noise outside the readings |
| `frame structure not parseable` or `frame too short` | 🔴 `readings may be lost` | lost or extra bytes: serial side, or a second process reading the same device |

Notes:

- The month change follows the time zone of the vzlogger host or container. A Docker container uses UTC unless `TZ` is set, e.g. `TZ=Europe/Berlin`.
- The counters live in memory. After a restart, the first report says e.g. `2026-12 (since 2026-12-14 09:12)`.
- With `dump_crc_errors`, every frame with a bad CRC is also dumped as hex, including the harmless ones.

| Setup on an EasyMeter Q3A | Readings | Log |
|---|---|---|
| Upstream | 🟢 complete | 🟡 one `crc mismatch, dropping message` line about every 10 minutes |
| This fork | 🟢 complete | 🟢 a few report lines per month |
| This fork with `dump_crc_errors` | 🟢 complete | 🔴 a 552-byte hex dump about every 10 minutes, for diagnosis only |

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
