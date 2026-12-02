#include <gtest/gtest.h>

#include <cctype>
#include <cstdint>
#include <vector>

#include "esphome/components/mbus/wired_frame_codec.h"
#include "waterstarm_wired.h"

namespace esphome::mbus::testing {

using namespace esphome::mbus::wired_frame_codec;

static std::vector<uint8_t> from_hex(const char *hex) {
  std::vector<uint8_t> bytes;
  int high = -1;
  for (const char *pos = hex; *pos != '\0'; pos++) {
    if (std::isspace(static_cast<unsigned char>(*pos))) {
      continue;
    }
    const int value = *pos >= '0' && *pos <= '9' ? *pos - '0' : std::tolower(*pos) - 'a' + 10;
    if (high < 0) {
      high = value;
    } else {
      bytes.push_back(static_cast<uint8_t>((high << 4) | value));
      high = -1;
    }
  }
  EXPECT_TRUE(high < 0);
  return bytes;
}

TEST(MbusWiredFrameCodec, ShortFrames) {
  // EN 13757-2:2018, Annex F.1: SND_NKE to the broadcast address
  const auto snd_nke = build_short_frame(CONTROL_SND_NKE, ADDRESS_BROADCAST);
  EXPECT_EQ(std::vector<uint8_t>(snd_nke.begin(), snd_nke.end()), from_hex("1040FF3F16"));
  // EN 13757-2:2018, Annex F.2: REQ_UD2 to address 1
  const auto req_ud2 = build_short_frame(CONTROL_REQ_UD2, 1);
  EXPECT_EQ(std::vector<uint8_t>(req_ud2.begin(), req_ud2.end()), from_hex("105B015C16"));
  // What the component sent before the codec existed
  const auto nke_selected = build_short_frame(CONTROL_SND_NKE, ADDRESS_SELECTED);
  EXPECT_EQ(std::vector<uint8_t>(nke_selected.begin(), nke_selected.end()), from_hex("1040FD3D16"));
  const auto req_selected = build_short_frame(CONTROL_REQ_UD2, ADDRESS_SELECTED);
  EXPECT_EQ(std::vector<uint8_t>(req_selected.begin(), req_selected.end()), from_hex("105BFD5816"));
  // The manufacturer's software sets the FCB
  const auto req_fcb = build_short_frame(control_with_fcb(CONTROL_REQ_UD2, true), ADDRESS_TEST);
  EXPECT_EQ(std::vector<uint8_t>(req_fcb.begin(), req_fcb.end()), from_hex(fixtures::WATERSTARM_WIRED_REQ_UD2));
  EXPECT_EQ(control_with_fcb(CONTROL_REQ_UD2, false), 0x5B);
  EXPECT_EQ(control_with_fcb(CONTROL_SND_UD, true), 0x73);
}

TEST(MbusWiredFrameCodec, LongFrames) {
  const std::vector<uint8_t> expected = from_hex(fixtures::WATERSTARM_WIRED_SND_UD);
  const uint8_t data[] = {0x0F, 0x01, 0x00, 0x00, 0x60};
  uint8_t out[LONG_FRAME_MAX_SIZE];
  const size_t size = build_long_frame(CONTROL_SND_UD, ADDRESS_TEST, 0x51, data, sizeof(data), out, sizeof(out));
  EXPECT_EQ(size, expected.size());
  EXPECT_EQ(std::vector<uint8_t>(out, out + size), expected);

  // No data at all: L = 3
  EXPECT_EQ(build_long_frame(CONTROL_SND_UD, 1, 0x50, nullptr, 0, out, sizeof(out)), 9);
  EXPECT_TRUE(out[1] == 3 && out[2] == 3);

  // Largest frame: L = 255
  uint8_t big[LONG_FRAME_MAX_DATA + 1] = {};
  EXPECT_EQ(build_long_frame(CONTROL_SND_UD, 1, 0x51, big, LONG_FRAME_MAX_DATA, out, sizeof(out)), LONG_FRAME_MAX_SIZE);
  EXPECT_EQ(LONG_FRAME_MAX_SIZE, 261);
  EXPECT_EQ(out[1], 0xFF);
  // One byte more does not fit the L field, and a small buffer is refused
  EXPECT_EQ(build_long_frame(CONTROL_SND_UD, 1, 0x51, big, LONG_FRAME_MAX_DATA + 1, out, sizeof(out)), 0);
  EXPECT_EQ(build_long_frame(CONTROL_SND_UD, 1, 0x51, data, sizeof(data), out, 13), 0);
}

TEST(MbusWiredFrameCodec, SelectFrame) {
  // EN 13757-7:2018, Table 44, with the bytes the component sent before the codec existed
  const auto frame = build_select_frame(0x6814323065322904ULL);
  EXPECT_EQ(std::vector<uint8_t>(frame.begin(), frame.end()), from_hex("680B0B6873FD52"
                                                                       "30321468"
                                                                       "65322904"
                                                                       "6416"));
  Frame parsed;
  EXPECT_EQ(parse_frame(frame.data(), frame.size(), &parsed), ParseResult::PARSE_RESULT_FRAME);
  EXPECT_TRUE(parsed.ci == CI_SELECT && parsed.address == ADDRESS_SELECTED && parsed.data_length == 8);
  EXPECT_TRUE(is_frame_to_meter(parsed));
}

TEST(MbusWiredFrameCodec, ParseAckAndShort) {
  Frame frame;
  const uint8_t ack[] = {ACK, 0x68};
  EXPECT_EQ(parse_frame(ack, sizeof(ack), &frame), ParseResult::PARSE_RESULT_FRAME);
  EXPECT_TRUE(frame.type == FrameType::FRAME_TYPE_ACK && frame.size == 1);
  EXPECT_TRUE(!is_frame_to_meter(frame) && !is_rsp_ud(frame));

  EXPECT_EQ(parse_frame(ack, 0, &frame), ParseResult::PARSE_RESULT_INCOMPLETE);
  EXPECT_EQ(frame.size, 0);

  const std::vector<uint8_t> req = from_hex(fixtures::WATERSTARM_WIRED_REQ_UD2);
  for (size_t length = 1; length < req.size(); length++) {
    EXPECT_EQ(parse_frame(req.data(), length, &frame), ParseResult::PARSE_RESULT_INCOMPLETE);
    EXPECT_EQ(frame.size, SHORT_FRAME_SIZE);
  }
  EXPECT_EQ(parse_frame(req.data(), req.size(), &frame), ParseResult::PARSE_RESULT_FRAME);
  EXPECT_TRUE(frame.type == FrameType::FRAME_TYPE_SHORT && frame.control == 0x7B && frame.address == ADDRESS_TEST);
  EXPECT_TRUE(is_frame_to_meter(frame));

  std::vector<uint8_t> broken = req;
  broken[3] ^= 0x01;
  EXPECT_EQ(parse_frame(broken.data(), broken.size(), &frame), ParseResult::PARSE_RESULT_INVALID);
  broken = req;
  broken[4] = 0x17;
  EXPECT_EQ(parse_frame(broken.data(), broken.size(), &frame), ParseResult::PARSE_RESULT_INVALID);

  // Noise seen in front of answers with a badly seated optical head
  const uint8_t noise[] = {0xF8, 0x68};
  EXPECT_EQ(parse_frame(noise, sizeof(noise), &frame), ParseResult::PARSE_RESULT_INVALID);
  const uint8_t wakeup[] = {0x55, 0x55};
  EXPECT_EQ(parse_frame(wakeup, sizeof(wakeup), &frame), ParseResult::PARSE_RESULT_INVALID);
}

TEST(MbusWiredFrameCodec, ParseLong) {
  Frame frame;
  const std::vector<uint8_t> rsp = from_hex(fixtures::WATERSTARM_WIRED_RSP_UD);
  EXPECT_EQ(rsp.size(), 71);
  // Fed byte by byte the frame stays incomplete, and its size is known from the third byte on
  for (size_t length = 1; length < rsp.size(); length++) {
    EXPECT_EQ(parse_frame(rsp.data(), length, &frame), ParseResult::PARSE_RESULT_INCOMPLETE);
    EXPECT_EQ(frame.size, (length >= 3 ? rsp.size() : 0));
  }
  EXPECT_EQ(parse_frame(rsp.data(), rsp.size(), &frame), ParseResult::PARSE_RESULT_FRAME);
  EXPECT_TRUE(frame.type == FrameType::FRAME_TYPE_LONG && frame.size == 71);
  EXPECT_TRUE(frame.control == CONTROL_RSP_UD && frame.address == 0 && frame.ci == 0x72);
  EXPECT_TRUE(frame.data == rsp.data() + 7 && frame.data_length == 0x41 - 3);
  EXPECT_TRUE(is_rsp_ud(frame) && !is_frame_to_meter(frame));
  // Identification number 23260273, LSB first, starts the long header
  EXPECT_TRUE(frame.data[0] == 0x73 && frame.data[3] == 0x23);

  // Trailing bytes do not belong to the frame
  std::vector<uint8_t> trailing = rsp;
  trailing.push_back(0xE5);
  EXPECT_EQ(parse_frame(trailing.data(), trailing.size(), &frame), ParseResult::PARSE_RESULT_FRAME);
  EXPECT_EQ(frame.size, 71);

  // ACD and DFC do not make it a different datagram
  for (uint8_t control : {uint8_t{0x18}, uint8_t{0x28}, uint8_t{0x38}}) {
    std::vector<uint8_t> flagged = rsp;
    flagged[4] = control;
    flagged[flagged.size() - 2] = checksum(flagged.data() + 4, flagged[1]);
    EXPECT_EQ(parse_frame(flagged.data(), flagged.size(), &frame), ParseResult::PARSE_RESULT_FRAME);
    EXPECT_TRUE(is_rsp_ud(frame));
  }

  // Header and trailer errors
  std::vector<uint8_t> broken = rsp;
  broken[2] = 0x40;
  EXPECT_EQ(parse_frame(broken.data(), 3, &frame), ParseResult::PARSE_RESULT_INVALID);
  broken = rsp;
  broken[3] = 0x10;
  EXPECT_EQ(parse_frame(broken.data(), 4, &frame), ParseResult::PARSE_RESULT_INVALID);
  broken = rsp;
  broken[20] ^= 0x80;
  EXPECT_EQ(parse_frame(broken.data(), broken.size(), &frame), ParseResult::PARSE_RESULT_INVALID);
  broken = rsp;
  broken.back() = 0x00;
  EXPECT_EQ(parse_frame(broken.data(), broken.size(), &frame), ParseResult::PARSE_RESULT_INVALID);
  const uint8_t short_l[] = {0x68, 0x02, 0x02, 0x68};
  EXPECT_EQ(parse_frame(short_l, sizeof(short_l), &frame), ParseResult::PARSE_RESULT_INVALID);

  // The answer to a read command: RSP_UD with manufacturer specific data behind the long header
  const std::vector<uint8_t> command_rsp = from_hex(fixtures::WATERSTARM_WIRED_RSP_UD_COMMAND);
  EXPECT_EQ(parse_frame(command_rsp.data(), command_rsp.size(), &frame), ParseResult::PARSE_RESULT_FRAME);
  EXPECT_TRUE(is_rsp_ud(frame) && frame.ci == 0x72 && frame.data_length == 16);
  EXPECT_EQ(frame.data[12], 0xF6);
}

TEST(MbusWiredFrameCodec, Echo) {
  // The own SND_UD comes back in front of the answer: skip it by its direction bit and parse on
  std::vector<uint8_t> stream = from_hex(fixtures::WATERSTARM_WIRED_SND_UD);
  const size_t echo_size = stream.size();
  const std::vector<uint8_t> rsp = from_hex(fixtures::WATERSTARM_WIRED_RSP_UD_COMMAND);
  stream.insert(stream.end(), rsp.begin(), rsp.end());

  Frame frame;
  EXPECT_EQ(parse_frame(stream.data(), stream.size(), &frame), ParseResult::PARSE_RESULT_FRAME);
  EXPECT_TRUE(is_frame_to_meter(frame) && frame.size == echo_size);
  EXPECT_TRUE(parse_frame(stream.data() + frame.size, stream.size() - frame.size, &frame) ==
              ParseResult::PARSE_RESULT_FRAME);
  EXPECT_TRUE(!is_frame_to_meter(frame) && is_rsp_ud(frame));
}

TEST(MbusWiredFrameCodec, SecondaryAddress) {
  const auto bytes = secondary_address_bytes(0x23260273FA120207ULL);
  EXPECT_EQ(std::vector<uint8_t>(bytes.begin(), bytes.end()), from_hex("73022623"
                                                                       "FA120207"));
  // The same eight bytes start the long header of the WaterStarM answer
  const std::vector<uint8_t> rsp = from_hex(fixtures::WATERSTARM_WIRED_RSP_UD);
  EXPECT_EQ(std::vector<uint8_t>(rsp.begin() + 7, rsp.begin() + 15), std::vector<uint8_t>(bytes.begin(), bytes.end()));
}

TEST(MbusWiredFrameCodec, SecondaryAddressWildcards) {
  const std::vector<uint8_t> rsp = from_hex(fixtures::WATERSTARM_WIRED_RSP_UD);
  const uint8_t *actual = rsp.data() + 7;
  EXPECT_TRUE(secondary_address_matches(0x23260273FA120207ULL, actual));
  // One differing digit or byte
  EXPECT_FALSE(secondary_address_matches(0x23260274FA120207ULL, actual));
  EXPECT_FALSE(secondary_address_matches(0x13260273FA120207ULL, actual));
  EXPECT_FALSE(secondary_address_matches(0x23260273FA130207ULL, actual));
  EXPECT_FALSE(secondary_address_matches(0x23260273FA120307ULL, actual));
  EXPECT_FALSE(secondary_address_matches(0x23260273FA120206ULL, actual));
  // Digit wildcards in the identification number
  EXPECT_TRUE(secondary_address_matches(0x232602FFFA120207ULL, actual));
  EXPECT_TRUE(secondary_address_matches(0xF3260273FA120207ULL, actual));
  EXPECT_TRUE(secondary_address_matches(0x2F2F0F7FFA120207ULL, actual));
  EXPECT_FALSE(secondary_address_matches(0x232603FFFA120207ULL, actual));
  // Byte wildcards behind it; a single Fh nibble is no wildcard there
  EXPECT_TRUE(secondary_address_matches(0x23260273FFFF0207ULL, actual));
  EXPECT_TRUE(secondary_address_matches(0x23260273FA12FFFFULL, actual));
  EXPECT_TRUE(secondary_address_matches(0x23260273FFFFFFFFULL, actual));
  EXPECT_TRUE(secondary_address_matches(0xFFFFFFFFFFFFFFFFULL, actual));
  EXPECT_FALSE(secondary_address_matches(0x23260273FA12020FULL, actual));
  EXPECT_FALSE(secondary_address_matches(0x23260273FA1F0207ULL, actual));
}

// Feeds the stream the way the transport does: at most chunk bytes per pass, never more than wanted()
static ReceiveResult feed(FrameReceiver *receiver, const std::vector<uint8_t> &stream, size_t chunk, size_t *used) {
  size_t pos = 0;
  while (pos < stream.size() && receiver->wanted() > 0) {
    size_t count = stream.size() - pos;
    if (count > chunk) {
      count = chunk;
    }
    if (count > receiver->wanted()) {
      count = receiver->wanted();
    }
    for (size_t i = 0; i < count; i++) {
      receiver->tail()[i] = stream[pos + i];
    }
    pos += count;
    receiver->advance(count);
  }
  if (used != nullptr) {
    *used = pos;
  }
  return receiver->result();
}

TEST(MbusWiredFrameCodec, Receiver) {
  const std::vector<uint8_t> rsp = from_hex(fixtures::WATERSTARM_WIRED_RSP_UD);
  FrameReceiver receiver;
  EXPECT_TRUE(receiver.wanted() == 1 && receiver.size() == 0);

  // Any chunking gives the same frame, and nothing behind it is taken
  std::vector<uint8_t> stream = rsp;
  stream.push_back(0xE5);
  for (size_t chunk : {size_t{1}, size_t{2}, size_t{7}, size_t{64}, size_t{300}}) {
    receiver.reset();
    size_t used = 0;
    EXPECT_EQ(feed(&receiver, stream, chunk, &used), ReceiveResult::RECEIVE_RESULT_FRAME);
    EXPECT_TRUE(used == rsp.size() && receiver.size() == rsp.size() && receiver.wanted() == 0);
    EXPECT_TRUE(is_rsp_ud(receiver.frame()) && receiver.frame().ci == 0x72 && receiver.frame().data_length == 0x41 - 3);
    EXPECT_TRUE(receiver.frame().data == receiver.data() + 7 && receiver.echoes() == 0);
  }

  // A truncated answer keeps waiting and shows how far it got
  receiver.reset();
  EXPECT_TRUE(feed(&receiver, std::vector<uint8_t>(rsp.begin(), rsp.begin() + 40), 5, nullptr) ==
              ReceiveResult::RECEIVE_RESULT_WAITING);
  EXPECT_TRUE(receiver.size() == 40 && receiver.wanted() == rsp.size() - 40);

  // Single character acknowledge
  receiver.reset();
  EXPECT_EQ(feed(&receiver, from_hex("E5"), 1, nullptr), ReceiveResult::RECEIVE_RESULT_FRAME);
  EXPECT_EQ(receiver.frame().type, FrameType::FRAME_TYPE_ACK);

  // Echo of a short frame, then the answer
  stream = from_hex(fixtures::WATERSTARM_WIRED_REQ_UD2);
  stream.insert(stream.end(), rsp.begin(), rsp.end());
  for (size_t chunk : {size_t{1}, size_t{3}, size_t{300}}) {
    receiver.reset();
    EXPECT_EQ(feed(&receiver, stream, chunk, nullptr), ReceiveResult::RECEIVE_RESULT_FRAME);
    EXPECT_TRUE(receiver.echoes() == 1 && is_rsp_ud(receiver.frame()) && receiver.size() == rsp.size());
  }

  // Echo of a long frame, then the acknowledge
  const auto select = build_select_frame(0x23260273FA120207ULL);
  stream.assign(select.begin(), select.end());
  stream.push_back(ACK);
  receiver.reset();
  EXPECT_EQ(feed(&receiver, stream, 4, nullptr), ReceiveResult::RECEIVE_RESULT_FRAME);
  EXPECT_TRUE(receiver.echoes() == 1 && receiver.frame().type == FrameType::FRAME_TYPE_ACK);

  // Only the echo: still waiting, nothing buffered
  receiver.reset();
  EXPECT_TRUE(feed(&receiver, std::vector<uint8_t>(select.begin(), select.end()), 300, nullptr) ==
              ReceiveResult::RECEIVE_RESULT_WAITING);
  EXPECT_TRUE(receiver.echoes() == 1 && receiver.size() == 0);

  // A noise byte in front of the answer is not skipped; the offending bytes stay readable
  stream = from_hex("F8");
  stream.insert(stream.end(), rsp.begin(), rsp.end());
  receiver.reset();
  size_t used = 0;
  EXPECT_EQ(feed(&receiver, stream, 300, &used), ReceiveResult::RECEIVE_RESULT_INVALID);
  EXPECT_TRUE(used == 1 && receiver.size() == 1 && receiver.data()[0] == 0xF8 && receiver.wanted() == 0);

  // A checksum error shows up with the last byte of the frame
  std::vector<uint8_t> broken = rsp;
  broken[30] ^= 0x01;
  receiver.reset();
  EXPECT_EQ(feed(&receiver, broken, 16, &used), ReceiveResult::RECEIVE_RESULT_INVALID);
  EXPECT_TRUE(used == rsp.size() && receiver.size() == rsp.size());

  // The largest long frame fits
  uint8_t big[LONG_FRAME_MAX_DATA] = {};
  std::vector<uint8_t> largest(LONG_FRAME_MAX_SIZE);
  EXPECT_TRUE(build_long_frame(CONTROL_RSP_UD, 1, 0x72, big, sizeof(big), largest.data(), largest.size()) ==
              LONG_FRAME_MAX_SIZE);
  receiver.reset();
  EXPECT_EQ(feed(&receiver, largest, 120, nullptr), ReceiveResult::RECEIVE_RESULT_FRAME);
  EXPECT_EQ(receiver.size(), LONG_FRAME_MAX_SIZE);

  // More than wanted() is refused
  receiver.reset();
  EXPECT_EQ(receiver.advance(2), ReceiveResult::RECEIVE_RESULT_INVALID);
}

TEST(MbusWiredFrameCodec, Timing) {
  // 330 bit times + 50 ms (EN 13757-2:2018, 5.7.6)
  EXPECT_EQ(response_timeout_ms(0, 0, 2400), 188);
  EXPECT_EQ(response_timeout_ms(0, 0, 300), 1150);
  EXPECT_EQ(response_timeout_ms(0, 0, 9600), 85);
  // REQ_UD2 and the largest answer at 2400 Bd: (5 + 261) * 11 + 330 bit times
  EXPECT_EQ(response_timeout_ms(SHORT_FRAME_SIZE, LONG_FRAME_MAX_SIZE, 2400), 1407);
  // The own datagram counts: a full SND_UD takes 1.2 s at 2400 Bd before the answer time starts
  EXPECT_TRUE(response_timeout_ms(LONG_FRAME_MAX_SIZE, 1, 2400) - response_timeout_ms(0, 1, 2400) >= 1196);
  EXPECT_EQ(response_timeout_ms(LONG_FRAME_MAX_SIZE, LONG_FRAME_MAX_SIZE, 300), 20290);
  EXPECT_TRUE(bits_to_ms(11, 2400) == 5 && bits_to_ms(0, 2400) == 0);
}

}  // namespace esphome::mbus::testing
