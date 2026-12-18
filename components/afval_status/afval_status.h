#pragma once
#include "esphome/core/component.h"
#include "esphome/components/smart_display/plugin_api.h"

namespace esphome::afval_status {

// The plugin: an ESPHome component and a tessera::Plugin. It registers its tile types in setup().
class AfvalStatus : public Component, public tessera::Plugin {
 public:
  void setup() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  // The colours of the tile that opened the card (a Color of the .cpp): a card has no options of its own.
  uint8_t look_paper = 0, look_organic = 2, look_rest = 1;
};

}  // namespace esphome::afval_status
