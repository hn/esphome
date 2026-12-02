#include "mbus_text_sensor.h"

#include "../records_codec.h"

#include "esphome/core/log.h"

namespace esphome::mbus {

ESPHOME_LOG_TAG(TAG, "mbus.text_sensor");

void MBusTextSensor::dump_config() {
  LOG_TEXT_SENSOR("", "M-Bus Text Sensor", this);
  this->dump_config_matcher(TAG);
}

bool MBusTextSensor::matches(const MBusRecord &record) const {
  return this->matches_record(record) && (!record.decoded.empty() || record.has_raw_value);
}

void MBusTextSensor::publish_record(const MBusRecord &record) {
  if (!record.decoded.empty()) {
    this->publish_state(record.decoded);
    return;
  }
  // A whole number is published as its digits. BCD keeps every digit the meter sent, leading zeros included:
  // such a record is often an identifier (fabrication number, customer) and not a quantity.
  const size_t min_digits = records_codec::dif_is_bcd(record.dif) && record.raw_value >= 0 ? record.raw_length * 2 : 1;
  char buffer[records_codec::DIGITS_BUFFER_SIZE];
  this->publish_state(std::string(records_codec::format_digits(record.raw_value, min_digits, buffer, sizeof(buffer))));
}

}  // namespace esphome::mbus
