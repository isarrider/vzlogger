/**
 * Unit tests for sml_repair_transaction_id(), see include/protocols/SmlRepair.hpp
 *
 * The frames are real telegrams from an EasyMeter Q3A (extended data set, 552 bytes).
 * kBadFrame: the last byte of the SML_PublicOpen.Res transaction ID (offset 0x13)
 * was sent as 7d instead of 80, so its message CRC and the transport CRC fail.
 */

#include "gtest/gtest.h"

#include "protocols/SmlRepair.hpp"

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
	std::string s(hex);
	for (size_t i = 0; i + 1 < s.size(); i += 2)
		out.push_back((unsigned char)std::stoul(s.substr(i, 2), nullptr, 16));
	return out;
}

// number of messages libsml parses from a frame (without escape sequences)
int parsed_messages(std::vector<unsigned char> &frame) {
	sml_file *file = sml_file_parse(frame.data() + 8, frame.size() - 16);
	int n = file->messages_len;
	sml_file_free(file);
	return n;
}

const size_t kTransactionIdByte = 0x13; // last byte of message 1's transaction ID
const size_t kPowerValueByte = 0x111;   // a byte of the 16.7.0 value in GetList.Res

} // namespace

TEST(SmlRepair, good_frame_is_not_changed) {
	auto frame = from_hex(kGoodFrame);
	auto original = frame;
	EXPECT_EQ(SmlRepairResult::NotNeeded, sml_repair_transaction_id(frame.data(), frame.size()));
	EXPECT_EQ(original, frame);
}

TEST(SmlRepair, wrong_transaction_id_is_repaired) {
	auto frame = from_hex(kBadFrame);
	auto original = frame;
	EXPECT_EQ(2, parsed_messages(frame)); // libsml drops the open message

	size_t offset = 0;
	EXPECT_EQ(SmlRepairResult::Repaired,
			  sml_repair_transaction_id(frame.data(), frame.size(), &offset));
	EXPECT_EQ(kTransactionIdByte, offset);
	EXPECT_EQ(0x7d, original[kTransactionIdByte]);
	EXPECT_EQ(0x80, frame[kTransactionIdByte]);

	// only that byte has changed
	frame[kTransactionIdByte] = original[kTransactionIdByte];
	EXPECT_EQ(original, frame);
	frame[kTransactionIdByte] = 0x80;

	EXPECT_EQ(3, parsed_messages(frame)); // all messages valid now
	EXPECT_EQ(SmlRepairResult::NotNeeded, sml_repair_transaction_id(frame.data(), frame.size()));
}

TEST(SmlRepair, corrupted_reading_is_not_repaired) {
	auto frame = from_hex(kGoodFrame);
	frame[kPowerValueByte] ^= 0x04; // single bit error in a reading
	auto original = frame;
	EXPECT_EQ(SmlRepairResult::NotRepairable,
			  sml_repair_transaction_id(frame.data(), frame.size()));
	EXPECT_EQ(original, frame);
}

TEST(SmlRepair, bad_transport_crc_only_is_not_repaired) {
	auto frame = from_hex(kGoodFrame);
	frame[frame.size() - 1] ^= 0x01;
	auto original = frame;
	EXPECT_EQ(SmlRepairResult::NotRepairable,
			  sml_repair_transaction_id(frame.data(), frame.size()));
	EXPECT_EQ(original, frame);
}

TEST(SmlRepair, two_bad_messages_are_not_repaired) {
	auto frame = from_hex(kBadFrame);
	frame[kPowerValueByte] ^= 0x04;
	auto original = frame;
	EXPECT_EQ(SmlRepairResult::NotRepairable,
			  sml_repair_transaction_id(frame.data(), frame.size()));
	EXPECT_EQ(original, frame);
}

TEST(SmlRepair, short_frame_is_not_repairable) {
	auto frame = from_hex(kBadFrame);
	frame.resize(20);
	EXPECT_EQ(SmlRepairResult::NotRepairable,
			  sml_repair_transaction_id(frame.data(), frame.size()));
}

// Regression test: a corrupted byte outside the transaction IDs (e.g. in a reading)
// must never be "repaired" by changing a transaction ID until the CRC matches,
// which would make libsml accept the corrupted reading. Every byte value at every
// position between the escape sequences is tried.
TEST(SmlRepair, corruption_outside_transaction_ids_is_never_masked) {
	const auto good = from_hex(kGoodFrame);
	for (size_t i = 8; i < good.size() - 8; i++) {
		for (unsigned v = 0; v < 256; v++) {
			if (v == good[i])
				continue;
			auto frame = good;
			frame[i] = (unsigned char)v;
			const auto corrupted = frame;
			const auto r = sml_repair_transaction_id(frame.data(), frame.size());
			if (r == SmlRepairResult::Repaired)
				ASSERT_EQ(good, frame) << "offset 0x" << std::hex << i << " value " << v;
			else
				ASSERT_EQ(corrupted, frame) << "offset 0x" << std::hex << i << " value " << v;
		}
	}
}

// Descriptions used for the monthly CRC report

TEST(SmlRepair, describes_the_easymeter_transaction_id_repair) {
	auto frame = from_hex(kBadFrame);
	const auto received = frame;
	size_t offset = 0;
	ASSERT_EQ(SmlRepairResult::Repaired,
			  sml_repair_transaction_id(frame.data(), frame.size(), &offset));
	EXPECT_EQ(
		"transaction ID of SML_PublicOpen.Res, last byte 3 too low",
		sml_describe_transaction_id_repair(frame.data(), frame.size(), offset, received[offset]));
}

TEST(SmlRepair, describes_errors_that_are_not_repaired) {
	const auto good = from_hex(kGoodFrame);
	EXPECT_EQ("no CRC error", sml_describe_crc_error(good.data(), good.size()));

	auto reading = good;
	reading[kPowerValueByte] ^= 0x04;
	EXPECT_EQ("message CRC mismatch in SML_GetList.Res",
			  sml_describe_crc_error(reading.data(), reading.size()));

	auto transport = good;
	transport[transport.size() - 1] ^= 0x01;
	EXPECT_EQ("transport CRC mismatch only, all messages intact",
			  sml_describe_crc_error(transport.data(), transport.size()));

	auto two = good;
	two[kPowerValueByte] ^= 0x04;
	two[0x30] ^= 0x01; // serverId of SML_PublicOpen.Res
	EXPECT_EQ("message CRC mismatch in 2 messages (SML_PublicOpen.Res + SML_GetList.Res)",
			  sml_describe_crc_error(two.data(), two.size()));

	auto structure = good;
	structure[0x3b] = 0x7f; // list header of message 2
	EXPECT_EQ("frame structure not parseable (from message 2)",
			  sml_describe_crc_error(structure.data(), structure.size()));
}

// sml_check_crc_error(): what vzlogger does with a frame whose transport CRC fails

TEST(SmlRepair, check_easymeter_frame_is_skippable_and_not_changed) {
	const auto frame = from_hex(kBadFrame);
	const auto received = frame;
	const SmlCrcCheck check = sml_check_crc_error(frame.data(), frame.size());
	EXPECT_EQ(received, frame); // never changed
	EXPECT_TRUE(check.transaction_id);
	EXPECT_TRUE(check.readings_intact);
	EXPECT_EQ(8u, check.skip_start); // SML_PublicOpen.Res is the first message
	EXPECT_GT(check.skip_len, 0u);
	EXPECT_EQ("transaction ID of SML_PublicOpen.Res, last byte 3 too low: readings intact, no "
			  "data lost",
			  check.description);
}

TEST(SmlRepair, parsing_without_the_skipped_message_gives_all_readings_quietly) {
	auto frame = from_hex(kBadFrame);
	const SmlCrcCheck check = sml_check_crc_error(frame.data(), frame.size());
	ASSERT_GT(check.skip_len, 0u);

	// as MeterSML::read() does: start parsing after the skipped first message
	testing::internal::CaptureStderr();
	sml_file *file =
		sml_file_parse(frame.data() + 8 + check.skip_len, frame.size() - 16 - check.skip_len);
	const std::string err = testing::internal::GetCapturedStderr();
	ASSERT_EQ(2, file->messages_len);
	EXPECT_EQ(SML_MESSAGE_GET_LIST_RESPONSE, *file->messages[0]->message_body->tag);
	EXPECT_EQ(SML_MESSAGE_CLOSE_RESPONSE, *file->messages[1]->message_body->tag);
	sml_file_free(file);
	EXPECT_EQ("", err); // libsml has nothing to drop or log

	// for comparison: the whole frame makes libsml drop and log the open message
	testing::internal::CaptureStderr();
	file = sml_file_parse(frame.data() + 8, frame.size() - 16);
	const std::string err_whole = testing::internal::GetCapturedStderr();
	EXPECT_EQ(2, file->messages_len);
	sml_file_free(file);
	EXPECT_NE(std::string::npos, err_whole.find("crc mismatch"));
}

TEST(SmlRepair, check_corrupted_reading_is_not_skipped) {
	auto frame = from_hex(kGoodFrame);
	frame[kPowerValueByte] ^= 0x04;
	const auto received = frame;
	const SmlCrcCheck check = sml_check_crc_error(frame.data(), frame.size());
	EXPECT_EQ(received, frame);
	EXPECT_FALSE(check.transaction_id);
	EXPECT_FALSE(check.readings_intact);
	EXPECT_EQ(0u, check.skip_len);
	EXPECT_EQ("message CRC mismatch in SML_GetList.Res: readings of these frames dropped by "
			  "libsml",
			  check.description);
}

TEST(SmlRepair, check_corrupted_close_message_id_is_skippable) {
	auto frame = from_hex(kGoodFrame);
	// last byte of the SML_PublicClose.Res transaction ID (message 3)
	size_t close_tid_last = 0;
	for (size_t i = frame.size() - 8; i-- > 8;)
		if (frame[i] == 0x76 && frame[i + 1] == 0x0b) { // list of 6, transaction ID of 10
			close_tid_last = i + 11;
			break;
		}
	ASSERT_GT(close_tid_last, 0u);
	frame[close_tid_last] -= 1;
	const SmlCrcCheck check = sml_check_crc_error(frame.data(), frame.size());
	EXPECT_TRUE(check.transaction_id);
	EXPECT_TRUE(check.readings_intact);
	EXPECT_GT(check.skip_len, 0u);
	EXPECT_EQ(close_tid_last - 11, check.skip_start);

	// parsing up to the start of the close message: open + GetList, quietly
	testing::internal::CaptureStderr();
	sml_file *file = sml_file_parse(frame.data() + 8, check.skip_start - 8);
	const std::string err = testing::internal::GetCapturedStderr();
	EXPECT_EQ(2, file->messages_len);
	sml_file_free(file);
	EXPECT_EQ("", err);
}

TEST(SmlRepair, check_corrupted_getlist_id_is_not_skipped) {
	auto frame = from_hex(kGoodFrame);
	frame[0x46] += 1; // last byte of the SML_GetList.Res transaction ID (message at 0x3b)
	const SmlCrcCheck check = sml_check_crc_error(frame.data(), frame.size());
	EXPECT_TRUE(check.transaction_id);
	EXPECT_FALSE(check.readings_intact); // libsml drops the whole GetList.Res
	EXPECT_EQ(0u, check.skip_len);
}
