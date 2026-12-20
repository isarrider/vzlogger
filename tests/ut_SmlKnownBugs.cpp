/*
 * Unit tests for MeterSML::fix_known_bug(), see "Known meter bugs" in MeterSML.cpp.
 *
 * Two real frames from an EasyMeter Q3A:
 * kBadFrame: the last byte of the SML_PublicOpen.Res transaction ID (offset 0x13)
 *            is 3 too low, so the message CRC and the transport CRC fail.
 * kGoodFrame: a frame without errors.
 */

#include "gtest/gtest.h"

#include "protocols/MeterSML.hpp"

#include <sml/sml_crc16.h>
#include <sml/sml_file.h>

#include <string>
#include <vector>

namespace {

const char *kBadFrame = "1b1b1b1b01010101760b4553594142bd20c42c7d620062007263010176010445"
						"5359084553590eda2c800b09014553591103b242bd01016394ab00760b455359"
						"4142bd20c42c81620062007263070177010b09014553591103b242bd07010062"
						"0affff726201650aec0edaf10077078181c78203ff0101010104455359017707"
						"0100000009ff010101010b09014553591103b242bd0177070100010800ff6400"
						"028001621e52fc590000000bfe49dcdd0177070100020800ff6400028001621e"
						"52fc5900000059b1559fe30177070100010801ff0101621e52fc590000000004"
						"355e2d0177070100010802ff0101621e52fc590000000bfa147eb00177070100"
						"100700ff0101621b52fe590000000000003cb50177070100240700ff0101621b"
						"52fe590000000000000cbc0177070100380700ff0101621b52fe590000000000"
						"00052001770701004c0700ff0101621b52fe590000000000002ad80177078181"
						"c78205ff010101018302b2367642779a912a276215845231c84495162633f44b"
						"39b9d156f281c4d4f8bbb902c879460d3d4f0ee77cfd7d202401017707010000"
						"0000ff010101010f31455359313136323031343134310177070100200700ff01"
						"01622352ff6308e20177070100340700ff0101622352ff6308ec017707010048"
						"0700ff0101622352ff6308e10177078181c7f006ff010101010431072f010101"
						"63af1200760b4553594142bd20c42c8262006200726302017101634c87000000"
						"1b1b1b1b1a02cbf8";

const char *kGoodFrame = "1b1b1b1b01010101760b4553594142bd000229fc620062007263010176010445"
						 "535908455359b92c29fc0b09014553591103b242bd010163f03200760b455359"
						 "4142bd000229fd620062007263070177010b09014553591103b242bd07010062"
						 "0affff726201650000b92cf10077078181c78203ff0101010104455359017707"
						 "0100000009ff010101010b09014553591103b242bd0177070100010800ff6400"
						 "028001621e52fc59000000000ba560180177070100020800ff6400028001621e"
						 "52fc5900000000073a07120177070100010801ff0101621e52fc590000000004"
						 "355e2d0177070100010802ff0101621e52fc5900000000077001ea0177070100"
						 "100700ff0101621b52fe5900000000000036d20177070100240700ff0101621b"
						 "52fe59000000000000018d0177070100380700ff0101621b52fe590000000000"
						 "0001bf01770701004c0700ff0101621b52fe5900000000000033850177078181"
						 "c78205ff010101018302b2367642779a912a276215845231c84495162633f44b"
						 "39b9d156f281c4d4f8bbb902c879460d3d4f0ee77cfd7d202401017707010000"
						 "0000ff010101010f31455359313136323031343134310177070100200700ff01"
						 "01622352ff6308e00177070100340700ff0101622352ff6308d8017707010048"
						 "0700ff0101622352ff6308e50177078181c7f006ff010101010431072f010101"
						 "639f0000760b4553594142bd000229fe6200620072630201710163f8a6000000"
						 "1b1b1b1b1a027155";

std::vector<unsigned char> from_hex(const char *hex) {
	std::vector<unsigned char> out;
	for (const char *p = hex; p[0] && p[1]; p += 2)
		out.push_back((unsigned char)std::stoi(std::string(p, 2), nullptr, 16));
	return out;
}

// libsml output on stderr while parsing the frame (without the escape sequences)
std::string libsml_output(std::vector<unsigned char> &frame) {
	testing::internal::CaptureStderr();
	sml_file *file = sml_file_parse(frame.data() + 8, frame.size() - 16);
	sml_file_free(file);
	return testing::internal::GetCapturedStderr();
}

} // namespace

TEST(SmlKnownBugs, easymeter_open_transaction_id_is_fixed) {
	auto frame = from_hex(kBadFrame);
	auto expected = frame;
	expected[0x13] += 3;
	EXPECT_NE(std::string::npos, libsml_output(frame).find("crc mismatch"));

	EXPECT_EQ(0, MeterSML::fix_known_bug(frame.data(), frame.size()));
	EXPECT_EQ(expected, frame);          // only that one byte changed
	EXPECT_EQ("", libsml_output(frame)); // libsml parses it without errors now
	EXPECT_NE(std::string(""), MeterSML::known_bug_text(0));
}

TEST(SmlKnownBugs, corrupted_reading_is_not_touched) {
	auto frame = from_hex(kGoodFrame);
	frame[0x111] ^= 0x04; // a byte of the 16.7.0 value in SML_GetList.Res
	const auto received = frame;
	EXPECT_EQ(-1, MeterSML::fix_known_bug(frame.data(), frame.size()));
	EXPECT_EQ(received, frame);
	EXPECT_NE(std::string::npos, libsml_output(frame).find("crc mismatch")); // dropped
}

TEST(SmlKnownBugs, other_corruption_of_the_open_message_is_not_touched) {
	for (int add = 1; add < 256; add++) {
		if (add == 3)
			continue;
		auto frame = from_hex(kGoodFrame);
		frame[0x13] -= add; // wrong by another amount than the known bug
		const auto received = frame;
		EXPECT_EQ(-1, MeterSML::fix_known_bug(frame.data(), frame.size()));
		EXPECT_EQ(received, frame);
	}
}

TEST(SmlKnownBugs, other_meter_is_not_touched) {
	auto frame = from_hex(kBadFrame);
	frame[10] = 'X'; // server ID no longer "ESY"
	const auto received = frame;
	EXPECT_EQ(-1, MeterSML::fix_known_bug(frame.data(), frame.size()));
	EXPECT_EQ(received, frame);
}

// Noise elsewhere, and the +3 happens to make the transport CRC match (about 1 in 32768
// noise frames): the open message CRC check must reject it, so the frame is counted as an
// unknown CRC error and not as "fixed, no data lost".
TEST(SmlKnownBugs, chance_transport_crc_match_is_not_counted_as_the_bug) {
	auto frame = from_hex(kGoodFrame);
	frame[0x111] ^= 0x04; // noise in the 16.7.0 value
	// transport CRC that would match after +3 on byte 0x13 (simulates the chance match)
	auto plus3 = frame;
	plus3[0x13] += 3;
	const u16 crc = sml_crc16_calculate(plus3.data(), plus3.size() - 2);
	frame[frame.size() - 2] = crc >> 8;
	frame[frame.size() - 1] = crc & 0xff;
	const auto received = frame;

	EXPECT_EQ(-1, MeterSML::fix_known_bug(frame.data(), frame.size()));
	EXPECT_EQ(received, frame); // put back as received
}
