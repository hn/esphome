#pragma once

namespace esphome::mbus::testing::fixtures {

// WaterStarM (DWZ version 2) over the optical interface, 2400 Bd, captured from the serial port of the
// manufacturer's software. The meter answers with address 0 and a long header (CI 72h).

// REQ_UD2 to the test address 254, as sent by the manufacturer's software (FCB set)
static constexpr char WATERSTARM_WIRED_REQ_UD2[] = "107BFE7916";

// RSP_UD to that request: 71 bytes, standard records only, no encryption
static constexpr char WATERSTARM_WIRED_RSP_UD[] = "6841416808007273022623FA12020738000000047871EC6201046D14142E3504"
                                                  "134E490000441363000000840113791E0000426C1F3C026C3F3C02FD17000003"
                                                  "FD0C0800007016";

// SND_UD with a manufacturer specific read command (CI 51h, data 0F 01 00 00 60)
static constexpr char WATERSTARM_WIRED_SND_UD[] = "6808086853FE510F010000601216";

// The meter answers this read command directly with RSP_UD instead of ACK; the data behind the long header is
// manufacturer specific
static constexpr char WATERSTARM_WIRED_RSP_UD_COMMAND[] = "6813136808007273022623FA12020739000000F6B30B003A16";

}  // namespace esphome::mbus::testing::fixtures
