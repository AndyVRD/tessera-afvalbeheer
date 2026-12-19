#pragma once
#include <string>
#include "esphome/core/component.h"
#include "esphome/components/smart_display/plugin_api.h"

namespace esphome::afval_status {

class AfvalCard;

// The plugin: an ESPHome component and a tessera::Plugin. It registers its tile types in setup().
class AfvalStatus : public Component, public tessera::Plugin {
 public:
  void setup() override;
  float get_setup_priority() const override { return setup_priority::DATA; }
  void on_message(JsonObjectConst message) override;

  // The calendar the card asks for its collections (plugin.yaml's CALENDAR).
  std::string calendar() const { return calendar_; }
  void set_calendar(const char *entity) { calendar_ = entity; }

  // The colours of the tile that opened the card (a Color of the .cpp): a card has no options of its own.
  uint8_t look_paper = 0, look_organic = 2, look_rest = 1;

  AfvalCard *open_card_ = nullptr;  // the card that is open, to hand it its answer

 protected:
  std::string calendar_;
};

}  // namespace esphome::afval_status
