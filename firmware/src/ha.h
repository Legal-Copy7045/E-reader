// Home Assistant: a websocket connection that subscribes to just the dashboard's entities (subscribe_entities), so
// a change arrives within a second; the daily forecast every 30 minutes (weather.get_forecasts); and the board's own
// readings published as sensors over the REST API. The token goes only to the Home Assistant address in settings.
#pragma once

#include <Arduino.h>

#include <string>
#include <vector>

#include "dashcore.h"

namespace ha {
// (Re)starts the connection. An empty url or token stops it.
void configure(const String& url, const String& token, const std::vector<std::string>& entities,
               const std::string& weather_entity);
void loop();
bool connected();           // signed in and subscribed
String status();            // one line for the setup screen and settings page
const dash::StateStore& store();
uint32_t generation();      // changes whenever new state arrived
// Publishes the board's readings as sensor.<prefix>_temperature, _humidity and _battery (REST, best effort).
void publish_board(const String& prefix, const String& name, bool has_aht, float temp_c, float rh, int battery_pct);
}
