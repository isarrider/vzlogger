/**
 * Wrapper around libsml
 *
 * @package vzlogger
 * @copyright Copyright (c) 2011 - 2023, The volkszaehler.org project
 * @copyright Copyright (c) 2011, DAI-Labor, TU-Berlin
 * @license http://www.gnu.org/licenses/gpl.txt GNU Public License
 * @author Steffen Vogel <info@steffenvogel.de>
 * @author Juri Glass
 * @author Mathias Runge
 * @author Nadim El Sayed
 */
/*
 * This file is part of volkzaehler.org
 *
 * volkzaehler.org is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * any later version.
 *
 * volkzaehler.org is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with volkszaehler.org. If not, see <http://www.gnu.org/licenses/>.
 */

#include <algorithm>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <unistd.h>
#include <vector>

/* serial port */
#include <fcntl.h>
#include <sys/ioctl.h>

/* socket */
#include <netdb.h>
#include <sys/socket.h>

#include "threads.h"

/* sml stuff */
#include <sml/sml_crc16.h>
#include <sml/sml_file.h>
#include <sml/sml_transport.h>

#include "Obis.hpp"
#include "Options.hpp"
#include "protocols/MeterSML.hpp"
#include "protocols/SmlRepair.hpp"
#include <VZException.hpp>

#define SML_BUFFER_LEN 8096

MeterSML::MeterSML(std::list<Option> options)
	: Protocol("sml"), _host(""), _device(""), BUFFER_LEN(SML_BUFFER_LEN) {
	OptionList optlist;

	/* connection */
	try {
		_host = optlist.lookup_string(options, "host");
		if (!_host.length())
			throw vz::OptionNotFoundException("host empty"); // treat empty host as missing
	} catch (vz::OptionNotFoundException &e) {
		try {
			_device = optlist.lookup_string(options, "device");
		} catch (vz::VZException &e) {
			print(log_alert, "Missing device or host", name().c_str());
			throw;
		}
	} catch (vz::VZException &e) {
		print(log_alert, "Missing device or host", name().c_str());
		throw;
	}
	try {
		std::string hex;
		hex = optlist.lookup_string(options, "pullseq");
		int n = hex.size();
		int i;
		for (i = 0; i < n; i = i + 2) {
			char hs[3];
			strncpy(hs, hex.c_str() + i, 2);
			char hx[2];
			hx[0] = strtol(hs, NULL, 16);
			_pull.append(hx, 1);
		}
		print(log_debug, "pullseq len:%d found", name().c_str(), _pull.size());
	} catch (vz::OptionNotFoundException &e) {
		/* using default value if not specified */
		_pull = "";
	}
	try {
		_use_local_time = optlist.lookup_bool(options, "use_local_time");
	} catch (vz::OptionNotFoundException &e) {
		/* using default value if not specified */
		_use_local_time = false;
	}
	try {
		_dump_crc_errors = optlist.lookup_bool(options, "dump_crc_errors");
	} catch (vz::OptionNotFoundException &e) {
		/* using default value if not specified */
		_dump_crc_errors = false;
	}
	try {
		_repair_crc_errors = optlist.lookup_bool(options, "repair_crc_errors");
	} catch (vz::OptionNotFoundException &e) {
		/* using default value if not specified */
		_repair_crc_errors = false;
	}
	_crc_frames = 0;
	_crc_repaired = 0;
	_crc_not_repaired = 0;
	_crc_month = -1;
	_crc_since = 0;
	_crc_full_month = false;

	/* baudrate */
	int baudrate = 9600; /* default to avoid compiler warning */
	try {
		baudrate = optlist.lookup_int(options, "baudrate");
		/* find constant for termios structure */
		switch (baudrate) {
		case 50:
			_baudrate = B50;
			break;
		case 75:
			_baudrate = B75;
			break;
		case 110:
			_baudrate = B110;
			break;
		case 134:
			_baudrate = B134;
			break;
		case 150:
			_baudrate = B150;
			break;
		case 200:
			_baudrate = B200;
			break;
		case 300:
			_baudrate = B300;
			break;
		case 600:
			_baudrate = B600;
			break;
		case 1200:
			_baudrate = B1200;
			break;
		case 1800:
			_baudrate = B1800;
			break;
		case 2400:
			_baudrate = B2400;
			break;
		case 4800:
			_baudrate = B4800;
			break;
		case 9600:
			_baudrate = B9600;
			break;
		case 19200:
			_baudrate = B19200;
			break;
		case 38400:
			_baudrate = B38400;
			break;
		case 57600:
			_baudrate = B57600;
			break;
		case 115200:
			_baudrate = B115200;
			break;
		case 230400:
			_baudrate = B230400;
			break;
		default:
			print(log_alert, "Invalid baudrate: %i", name().c_str(), baudrate);
			throw vz::VZException("Invalid baudrate");
		}
	} catch (vz::OptionNotFoundException &e) {
		/* using default value if not specified */
		_baudrate = B9600;
	} catch (vz::VZException &e) {
		print(log_alert, "Failed to parse the baudrate", name().c_str());
		throw;
	}

	_parity = parity_8n1;
	try {
		const char *parity = optlist.lookup_string(options, "parity");
		/* find constant for termios structure */
		if (strcasecmp(parity, "8n1") == 0) {
			_parity = parity_8n1;
		} else if (strcasecmp(parity, "7n1") == 0) {
			_parity = parity_7n1;
		} else if (strcasecmp(parity, "7e1") == 0) {
			_parity = parity_7e1;
		} else if (strcasecmp(parity, "7o1") == 0) {
			_parity = parity_7o1;
		} else {
			throw vz::VZException("Invalid parity");
		}
	} catch (vz::OptionNotFoundException &e) {
		/* using default value if not specified */
		_parity = parity_8n1;
	} catch (vz::VZException &e) {
		print(log_alert, "Failed to parse the parity", name().c_str());
		throw;
	}
}

MeterSML::MeterSML(const MeterSML &proto) : Protocol(proto), _fd(ERR), BUFFER_LEN(SML_BUFFER_LEN) {}

MeterSML::~MeterSML() {}

int MeterSML::open() {

	if (_device != "") {
		_fd = _openDevice(&_old_tio, _baudrate);
	} else if (_host != "") {
		char *addr = strdup(host());
		const char *node = strsep(&addr, ":");
		const char *service = strsep(&addr, ":");
		if (node == NULL && service == NULL) {
			free(addr);
			return -1;
		}
		_fd = _openSocket(node, service);
		free(addr);
	}
	return _fd;
}

int MeterSML::close() {

	if (_device != "") {
		/* reset serial port */
		tcsetattr(_fd, TCSANOW, &_old_tio);
	}

	return ::close(_fd);
}

bool MeterSML::reopen() {
	print(log_warning, "reopen called. current fd=%d", name().c_str(), _fd);
	if (_fd != ERR) {
		(void)close(); // we ignore errors on close
	}
	(void)open();
	print(log_info, "after reopen fd=%d", name().c_str(), _fd);
	return _fd != ERR;
}

ssize_t MeterSML::read(std::vector<Reading> &rds, size_t n) {

	unsigned char buffer[SML_BUFFER_LEN];
	size_t bytes, m = 0;

	sml_file *file;
	sml_get_list_response *body;
	sml_list *entry;

	if (_fd < 0) {
		if (!reopen()) {
			// sleep a little bit to prevent busy looping
			_cancellable_sleep(1);
			return 0;
		}
	}

	if (_pull.size()) {
		int wlen = write(_fd, _pull.c_str(), _pull.size());
		print(log_debug, "sending pullsequenz send (len:%d is:%d).", name().c_str(), _pull.size(),
			  wlen);
	}

	/* wait until we receive a new datagram from the meter (blocking read) */
	CANCELLABLE(bytes = sml_transport_read(_fd, buffer, SML_BUFFER_LEN));

	if (0 == bytes) {
		// try to reopen. see issue #362
		if (reopen()) {
			CANCELLABLE(bytes = sml_transport_read(_fd, buffer, SML_BUFFER_LEN));
			print(log_info, "sml_transport_read returned len=%d after reopen", name().c_str(),
				  bytes);
		}
	}

	if (bytes < 16) {
		print(log_error, "short message from sml_transport_read len=%d", name().c_str(), bytes);
		return (0);
	}

	// temporary workaround until libsml reports CRC errors, see _transport_crc_ok()
	if (_repair_crc_errors || _dump_crc_errors) {
		bool crc_error = !_transport_crc_ok(buffer, bytes);

		// Some meters send a wrong transaction ID byte while the readings are intact
		// (e.g. EasyMeter Q3A, about every 10 minutes). Restore it, so that libsml
		// parses the frame without dropping a message. Only counted here, the total
		// is logged once a month by _crc_monthly_report().
		if (_repair_crc_errors)
			_crc_frames++;
		if (crc_error && _repair_crc_errors) {
			size_t offset = 0;
			const std::string received((const char *)buffer, bytes); // before the repair
			if (sml_repair_transaction_id(buffer, bytes, &offset) == SmlRepairResult::Repaired) {
				_crc_repaired++;
				crc_error = false;
				const std::string kind = sml_describe_transaction_id_repair(
					buffer, bytes, offset, (unsigned char)received[offset]);
				_crc_count(_crc_repaired_kinds, kind);
				print(log_debug, "SML frame repaired: %s (offset 0x%zx, 0x%02x -> 0x%02x)",
					  name().c_str(), kind.c_str(), offset, (unsigned char)received[offset],
					  buffer[offset]);
			} else {
				_crc_not_repaired++;
				_crc_count(_crc_not_repaired_kinds, sml_describe_crc_error(buffer, bytes));
			}
		}

		// frames that are still bad: log them as hex if requested
		if (crc_error && _dump_crc_errors) {
			print(log_warning, "SML transport CRC mismatch, raw frame (%zu bytes):", name().c_str(),
				  bytes);
			_dump_frame(buffer, bytes);
		}
	}
	if (_repair_crc_errors)
		_crc_monthly_report();

	/* parse SML file & stripping escape sequences */
	file = sml_file_parse(buffer + 8, bytes - 16);

	/* obtain SML messagebody of type getResponseList */
	for (short i = 0; i < file->messages_len; i++) {
		sml_message *message = file->messages[i];

		if (*message->message_body->tag == SML_MESSAGE_GET_LIST_RESPONSE) {
			body = (sml_get_list_response *)message->message_body->data;
			entry = body->val_list;

			/* iterating through linked list */
			for (; m < n && entry != NULL;) {
				if (_parse(entry, &rds[m]))
					m++;
				entry = entry->next;
			}
		}
	}

	/* free the malloc'd memory */
	sml_file_free(file);

	return m; // return number of successful readings
}

/*
 * Verify the CRC of the SML transport frame (escape start ... 1b1b1b1b 1a NN CRC CRC).
 * libsml only checks the per-message CRCs and silently drops bad messages, so this is
 * the only place where the whole raw frame is still available.
 * Accept CRC-16/X.25 and CRC-16/Kermit (Holley DTZ541), same as libsml does per message.
 *
 * TEMPORARY WORKAROUND: this check belongs in libsml. It is done here only because
 * libsml's API (sml_transport_read(), sml_file_parse()) offers no error reporting or
 * configuration: a dropped message is only visible as a line on stderr, and
 * sml_transport_read() returns 0 for every kind of failure. Remove this (and
 * _dump_frame()) once libsml can report transport/CRC errors to the caller, or once
 * vzlogger reads SML frames itself instead of using the sml_transport API
 * (see volkszaehler/libsml#147).
 */
bool MeterSML::_transport_crc_ok(const unsigned char *buf, size_t len) const {
	if (len < 16)
		return false;
	u16 crc = (u16)((buf[len - 2] << 8) | buf[len - 1]);
	return crc == sml_crc16_calculate((unsigned char *)buf, len - 2) ||
		   crc == sml_crc16kermit_calculate((unsigned char *)buf, len - 2);
}

/* hexdump in 32-byte lines so the output stays well below print()'s line limit */
void MeterSML::_dump_frame(const unsigned char *buf, size_t len) const {
	const size_t per_line = 32;
	char line[per_line * 2 + 1];
	for (size_t off = 0; off < len; off += per_line) {
		size_t n = (len - off < per_line) ? len - off : per_line;
		for (size_t i = 0; i < n; i++)
			snprintf(line + i * 2, 3, "%02x", buf[off + i]);
		line[n * 2] = '\0';
		print(log_warning, "  %04zx: %s", name().c_str(), off, line);
	}
}

bool MeterSML::_parse(sml_list *entry, Reading *rd) {
	// int unit = (entry->unit) ? *entry->unit : 0;
	int scaler = (entry->scaler) ? *entry->scaler : 1;

	Obis obis((unsigned char)entry->obj_name->str[0], (unsigned char)entry->obj_name->str[1],
			  (unsigned char)entry->obj_name->str[2], (unsigned char)entry->obj_name->str[3],
			  (unsigned char)entry->obj_name->str[4], (unsigned char)entry->obj_name->str[5]);
	if (obis.isValid() && entry->value != NULL) {
		// some entries might contain a string so check type and use proper rd->value(...) call
		// if the entry does contain a string we can either throw it away or try to convert it to
		// a value. We throw it away for now as its octet encoded and would need some conversion
		if (entry->value->type == SML_TYPE_OCTET_STRING) {
			// ignore value for now (entry->value->data.bytes points to something like
			// "3032323830383136" we don't even create a reading for this:
			return false;
		} else {
			rd->value(sml_value_to_double(entry->value) * pow(10, scaler));
		}

		ReadingIdentifier *rid(new ObisIdentifier(obis));
		rd->identifier(rid);

		// TODO handle SML_TIME_SEC_INDEX or time by SML File/Message
		struct timeval tv;
		if (!_use_local_time && entry->val_time) { /* use time from meter */
			tv.tv_sec = *entry->val_time->data.timestamp;
			tv.tv_usec = 0;
		} else {
			gettimeofday(&tv, NULL); /* use local time */
		}
		rd->time(tv);
		return true;
	}
	return false;
}

int MeterSML::_openSocket(const char *node, const char *service) {
	struct sockaddr_in sin;
	struct addrinfo *ais;
	int fd, res;

	fd = socket(PF_INET, SOCK_STREAM, 0);
	if (fd < 0) {
		print(log_alert, "socket(): %s", name().c_str(), strerror(errno));
		return ERR;
	}

	int rc = getaddrinfo(node, service, NULL, &ais);
	if (rc != 0) {
		print(log_alert, "getaddrinfo(%s, %s): %s", name().c_str(), node, service,
			  gai_strerror(rc));
		return ERR;
	}

	memcpy(&sin, ais->ai_addr, ais->ai_addrlen);
	freeaddrinfo(ais);

	res = connect(fd, (struct sockaddr *)&sin, sizeof(sin));
	if (res < 0) {
		print(log_alert, "connect(%s, %s): %s", name().c_str(), node, service, strerror(errno));
		return ERR;
	}

	return fd;
}

int MeterSML::_openDevice(struct termios *old_tio, speed_t baudrate) {
	int bits;
	struct termios tio;
	memset(&tio, 0, sizeof(struct termios));

	int fd = ::open(device(), O_RDWR | O_NOCTTY | O_NDELAY);
	if (fd < 0) {
		print(log_alert, "open(%s): %s", name().c_str(), device(), strerror(errno));
		return ERR;
	}

	/* enable RTS as supply for infrared adapters */
	ioctl(fd, TIOCMGET, &bits);
	bits |= TIOCM_RTS;
	ioctl(fd, TIOCMSET, &bits);

	/* get old configuration */
	tcgetattr(fd, &tio);

	/* backup old configuration to restore it when closing the meter connection */
	memcpy(old_tio, &tio, sizeof(struct termios));

	tio.c_iflag &= ~(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL | IXON);
	tio.c_oflag &= ~OPOST;
	tio.c_lflag &= ~(ECHO | ECHONL | ICANON | ISIG | IEXTEN);

	switch (_parity) {
	case parity_8n1:
		tio.c_cflag &= ~PARENB;
		tio.c_cflag &= ~CSTOPB;
		tio.c_cflag &= ~CSIZE;
		tio.c_cflag |= CS8;
		break;
	case parity_7n1:
		tio.c_cflag &= ~PARENB;
		tio.c_cflag &= ~CSTOPB;
		tio.c_cflag &= ~CSIZE;
		tio.c_cflag |= CS7;
		break;
	case parity_7e1:
		tio.c_cflag |= ~PARENB;
		tio.c_cflag &= ~PARODD;
		tio.c_cflag &= ~CSTOPB;
		tio.c_cflag &= ~CSIZE;
		tio.c_cflag |= CS7;
		break;
	case parity_7o1:
		tio.c_cflag |= ~PARENB;
		tio.c_cflag |= ~PARODD;
		tio.c_cflag &= ~CSTOPB;
		tio.c_cflag &= ~CSIZE;
		tio.c_cflag |= CS7;
		break;
	}

	/* set baudrate */
	cfsetispeed(&tio, baudrate);
	cfsetospeed(&tio, baudrate);

	/* apply new configuration */
	tcsetattr(fd, TCSANOW, &tio);

	return fd;
}

/*
 * Monthly report of CRC errors, when repair_crc_errors is set.
 *
 * Logged at the first frame after the month has changed (local time of the vzlogger
 * host or container), covering the month that has just ended. All lines start with
 * "SML CRC report <period>:" so they can be found with grep. Example:
 *
 *   SML CRC report 2026-12: 2678391 frames, 4380 with a CRC error (0.164 %): 4378 repaired,
 *     2 not repairable
 *   SML CRC report 2026-12: repaired 4378x transaction ID of SML_PublicOpen.Res, last byte
 *     3 too low; on average every 10.2 min; first 2026-12-01 00:08:49, last 2026-12-31 23:58:49
 *   SML CRC report 2026-12: not repaired 2x message CRC mismatch in SML_GetList.Res; ...
 *
 * The counters live in memory, so after a restart the first report only covers the time
 * since the start ("2026-12 (since 2026-12-14 09:12)").
 */
void MeterSML::_crc_monthly_report() {
	time_t now = time(NULL);
	struct tm local;
	localtime_r(&now, &local);
	const int month = (local.tm_year + 1900) * 12 + local.tm_mon;

	if (_crc_month < 0) { // first frame after start
		_crc_month = month;
		_crc_since = now;
		return;
	}
	if (month == _crc_month)
		return;

	// the month has changed: report the one that has just ended
	char period[64];
	struct tm since;
	localtime_r(&_crc_since, &since);
	if (_crc_full_month)
		strftime(period, sizeof(period), "%Y-%m", &since);
	else
		strftime(period, sizeof(period), "%Y-%m (since %Y-%m-%d %H:%M)", &since);

	const unsigned long errors = _crc_repaired + _crc_not_repaired;
	if (errors == 0) {
		print(log_warning, "SML CRC report %s: %lu frames, no CRC errors", name().c_str(), period,
			  _crc_frames);
	} else {
		print(log_warning,
			  "SML CRC report %s: %lu frames, %lu with a CRC error (%.3f %%): %lu repaired, %lu "
			  "not repairable",
			  name().c_str(), period, _crc_frames, errors,
			  _crc_frames ? 100.0 * errors / _crc_frames : 0.0, _crc_repaired, _crc_not_repaired);
		const time_t duration = now - _crc_since;
		_crc_report_kinds(period, "repaired", _crc_repaired_kinds, duration);
		_crc_report_kinds(period, "not repaired", _crc_not_repaired_kinds, duration);
	}

	_crc_frames = 0;
	_crc_repaired = 0;
	_crc_not_repaired = 0;
	_crc_repaired_kinds.clear();
	_crc_not_repaired_kinds.clear();
	_crc_month = month;
	_crc_since = now;
	_crc_full_month = true;
}

// count one CRC error of the given kind, with the time of its first and last occurrence
void MeterSML::_crc_count(std::map<std::string, CrcKind> &kinds, const std::string &kind) {
	const time_t now = time(NULL);
	CrcKind &k = kinds[kind];
	if (k.count++ == 0)
		k.first = now;
	k.last = now;
}

// one report line per kind, most frequent first, at most 20 kinds
void MeterSML::_crc_report_kinds(const char *period, const char *what,
								 const std::map<std::string, CrcKind> &kinds, time_t duration) {
	std::vector<std::pair<std::string, CrcKind>> sorted(kinds.begin(), kinds.end());
	std::sort(
		sorted.begin(), sorted.end(),
		[](const std::pair<std::string, CrcKind> &a, const std::pair<std::string, CrcKind> &b) {
			return a.second.count > b.second.count;
		});

	const size_t kMaxKinds = 20;
	for (size_t i = 0; i < sorted.size() && i < kMaxKinds; i++) {
		const CrcKind &k = sorted[i].second;
		char first[32], last[32], when[96], every[48] = "";
		struct tm t;
		localtime_r(&k.first, &t);
		strftime(first, sizeof(first), "%Y-%m-%d %H:%M:%S", &t);
		localtime_r(&k.last, &t);
		strftime(last, sizeof(last), "%Y-%m-%d %H:%M:%S", &t);
		if (k.count == 1)
			snprintf(when, sizeof(when), "at %s", first);
		else
			snprintf(when, sizeof(when), "first %s, last %s", first, last);
		// average interval, only meaningful for errors that occur regularly
		if (k.count >= 3) {
			const double seconds = (double)duration / k.count;
			if (seconds < 3600)
				snprintf(every, sizeof(every), "; on average every %.1f min", seconds / 60);
			else if (seconds < 86400)
				snprintf(every, sizeof(every), "; on average every %.1f h", seconds / 3600);
			else
				snprintf(every, sizeof(every), "; on average every %.1f days", seconds / 86400);
		}
		print(log_warning, "SML CRC report %s: %s %lux %s%s; %s", name().c_str(), period, what,
			  k.count, sorted[i].first.c_str(), every, when);
	}
	if (sorted.size() > kMaxKinds)
		print(log_warning, "SML CRC report %s: %s: %zu more kinds not listed", name().c_str(),
			  period, what, sorted.size() - kMaxKinds);
}
