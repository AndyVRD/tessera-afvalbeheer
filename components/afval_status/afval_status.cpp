#include "afval_status.h"
#include "esphome/core/time.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace esphome::afval_status {

using tessera::Font;
using tessera::Tone;
namespace ui = tessera::ui;

// ---- Colours ------------------------------------------------------------------------------------------------------

enum class Color : uint8_t { BROWN, BLUE, GREEN, ORANGE, YELLOW, RED, PURPLE, GREY };

static Color color_by_id(const char *id, Color fallback) {
  static const char *const IDS[] = {"brown", "blue", "green", "orange", "yellow", "red", "purple", "grey"};
  for (int i = 0; i < 8; ++i)
    if (strcmp(IDS[i], id) == 0) return static_cast<Color>(i);
  return fallback;
}

// A colour as one of the screen's card colours, for a tile coloured edge to edge. The screen has no brown card: paper
// takes the orange one, which is a deep brownish orange in the dark look.
static tessera::CardColor card_of(Color c) {
  switch (c) {
    case Color::BROWN: return tessera::CardColor::ORANGE;
    case Color::BLUE: return tessera::CardColor::BLUE;
    case Color::GREEN: return tessera::CardColor::GREEN;
    case Color::ORANGE: return tessera::CardColor::ORANGE;
    case Color::YELLOW: return tessera::CardColor::YELLOW;
    case Color::RED: return tessera::CardColor::RED;
    case Color::PURPLE: return tessera::CardColor::PURPLE;
    default: return tessera::CardColor::NONE;
  }
}

// Brown is not one of the screen's roles: the mark's amber, darkened. The same in both looks, like the mark's colours.
static lv_color_t brown() { return lv_color_mix(ui::color(theme::MARK_AMBER), lv_color_black(), 150); }

// A circle's fill or a label's colour in the chosen colour (the plain tile, without the tint).
static void paint(lv_obj_t *obj, Color c, bool fill) {
  Tone tone = Tone::NORMAL;
  theme::Role role = theme::MUTED;
  switch (c) {
    case Color::BROWN:
      if (fill) lv_obj_set_style_bg_color(obj, brown(), 0);
      else lv_obj_set_style_text_color(obj, brown(), 0);
      return;
    case Color::BLUE: role = theme::MARK_BLUE; break;
    case Color::GREEN: tone = Tone::GOOD; break;
    case Color::ORANGE: tone = Tone::BUSY; break;
    case Color::YELLOW: role = theme::MARK_AMBER; break;
    case Color::RED: tone = Tone::ALERT; break;
    case Color::PURPLE: role = theme::MARK_PURPLE; break;
    default: role = fill ? theme::TRACK : theme::MUTED; break;
  }
  if (fill) ui::set_fill(obj, tone, role);
  else ui::set_tone(obj, tone, role);
}

// ---- Waste types --------------------------------------------------------------------------------------------------

enum class Waste : uint8_t { PAPER, ORGANIC, REST, OTHER };

static const uint32_t ICON_PAPER = 0xF03D3;    // package
static const uint32_t ICON_ORGANIC = 0xF032A;  // leaf
static const uint32_t ICON_REST = 0xF0A79;     // trash-can

static std::string lower(const char *s) {
  std::string out = s;
  for (char &ch : out) ch = static_cast<char>(tolower(static_cast<unsigned char>(ch)));
  return out;
}

// The waste type of the collection's text: paper, GFT, or the rest group (restafval, PMD, keukenafval, tuinafval).
// A text that holds more than one takes the one that comes first.
static Waste classify(const char *text) {
  const std::string t = lower(text);
  size_t best = std::string::npos;
  Waste kind = Waste::OTHER;
  auto look = [&](const char *word, Waste w) {
    const size_t p = t.find(word);
    if (p != std::string::npos && p < best) {
      best = p;
      kind = w;
    }
  };
  look("papier", Waste::PAPER);
  look("gft", Waste::ORGANIC);
  look("restafval", Waste::REST);
  look("pmd", Waste::REST);
  look("keukenafval", Waste::REST);
  look("tuinafval", Waste::REST);
  return kind;
}

// ---- Text sizes ---------------------------------------------------------------------------------------------------

enum class Size : uint8_t { NORMAL, LARGE, XLARGE };

static Size size_by_id(const char *id) {
  if (strcmp(id, "large") == 0) return Size::LARGE;
  if (strcmp(id, "xlarge") == 0) return Size::XLARGE;
  return Size::NORMAL;
}

static const Font TEXT_FONTS[] = {Font::HEADLINE, Font::TITLE, Font::BODY_LARGE, Font::BODY};

// The largest font from `start` down to `floor` in which the text fits the room; `floor` when none does.
static Font fitting(const char *text, int room, Font start, Font floor) {
  bool started = false;
  for (Font f : TEXT_FONTS) {
    if (f == start) started = true;
    if (!started) continue;
    if (f == floor || ui::text_width(text, f) <= room) return f;
  }
  return floor;
}

// ---- Drawing helpers ----------------------------------------------------------------------------------------------

static void place(lv_obj_t *obj, int x, int y, int w, int h) {
  lv_obj_set_size(obj, std::max(1, w), std::max(1, h));
  lv_obj_set_pos(obj, x, y);
}

// Opacities written only when they differ: a write redraws the object.
static void set_bg_opa(lv_obj_t *obj, lv_opa_t opa) {
  if (lv_obj_get_style_bg_opa(obj, LV_PART_MAIN) != opa) lv_obj_set_style_bg_opa(obj, opa, 0);
}

// A label inside a circle: a child of it, so the two are one part, centred in it.
static void inside(lv_obj_t *circle, lv_obj_t *label, int w, int h) {
  lv_obj_set_style_pad_all(circle, 0, 0);
  lv_obj_remove_flag(circle, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_size(label, std::max(1, w), std::max(1, h));
  lv_obj_align(label, LV_ALIGN_CENTER, 0, 0);
}

// ---- Dates --------------------------------------------------------------------------------------------------------

static int32_t afval_civil_days(int year, unsigned month, unsigned day) {
  year -= month <= 2;
  const int era = (year >= 0 ? year : year - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(year - era * 400);
  const unsigned doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  return era * 146097 + static_cast<int32_t>(yoe * 365 + yoe / 4 - yoe / 100 + doy) - 719468;
}

static void afval_civil_from_days(int32_t z, int *year, unsigned *month, unsigned *day) {
  z += 719468;
  const int era = (z >= 0 ? z : z - 146096) / 146097;
  const unsigned doe = static_cast<unsigned>(z - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  *day = doy - (153 * mp + 2) / 5 + 1;
  *month = mp < 10 ? mp + 3 : mp - 9;
  *year = static_cast<int>(yoe) + era * 400 + (*month <= 2 ? 1 : 0);
}

static bool afval_today(int32_t *result) {
  const uint32_t now = tessera::epoch();
  if (!now || result == nullptr) return false;

  const ESPTime local = ESPTime::from_epoch_local(now);
  if (local.year < 2000 || local.month < 1 || local.month > 12 || local.day_of_month < 1 || local.day_of_month > 31)
    return false;

  *result = afval_civil_days(local.year, local.month, local.day_of_month);
  return true;
}

// "2026-12-21" (or "21-12") as days since 1970.
static bool afval_parse_date(const char *value, int32_t today, int32_t *result) {
  if (value == nullptr || result == nullptr) return false;

  int year = 0, month = 0, day = 0, consumed = 0;
  bool has_year = false;

  if (sscanf(value, "%4d-%2d-%2d%n", &year, &month, &day, &consumed) == 3 && value[consumed] == '\0' &&
      consumed == 10) {
    has_year = true;
  } else {
    consumed = 0;
    if (sscanf(value, "%2d-%2d%n", &day, &month, &consumed) != 2 || value[consumed] != '\0' || consumed != 5)
      return false;

    const uint32_t now = tessera::epoch();
    if (!now) return false;
    const ESPTime local = ESPTime::from_epoch_local(now);
    if (local.year < 2000) return false;
    year = local.year;
  }

  if (month < 1 || month > 12 || day < 1 || day > 31) return false;

  const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
  const int month_days[] = {31, leap ? 29 : 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (day > month_days[month - 1]) return false;

  int32_t candidate = afval_civil_days(year, month, day);

  if (!has_year && candidate < today) {
    ++year;
    const bool next_leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    if (month == 2 && day == 29 && !next_leap) return false;
    candidate = afval_civil_days(year, month, day);
  }

  *result = candidate;
  return true;
}

// ---- The tile -----------------------------------------------------------------------------------------------------

// The next collection: its icon in a circle of the waste type's colour, the tile's name, the waste type and the day.
// Square or tall, the circle above and the words under it; wide, the circle at the left and the words beside it. The
// whole card takes the colour when the tile says so.
class NextTile : public tessera::Tile {
 public:
  explicit NextTile(AfvalStatus *plugin) : plugin_(plugin) {}

  void create(const tessera::TileContext &c) override {
    width_ = c.width;
    height_ = c.height;
    entity_ = c.entity ? c.entity : "";
    tile_ = c.tile;
    tint_ = c.options["tint"] | true;
    show_type_ = c.options["show_type"] | true;
    color_paper_ = color_by_id(c.options["color_paper"] | "brown", Color::BROWN);
    color_organic_ = color_by_id(c.options["color_organic"] | "green", Color::GREEN);
    color_rest_ = color_by_id(c.options["color_rest"] | "blue", Color::BLUE);
    const Size size = size_by_id(c.options["text_size"] | "normal");
    switch (size) {
      case Size::LARGE: type_font_ = Font::BODY_LARGE; day_font_ = Font::HEADLINE; break;
      case Size::XLARGE: type_font_ = Font::TITLE; day_font_ = Font::HEADLINE; break;
      default: type_font_ = Font::BODY; day_font_ = Font::TITLE; break;
    }
    large_text_ = size != Size::NORMAL;
    snprintf(name_text_, sizeof name_text_, "%s", c.name ? c.name : "");
    show_name_ = name_text_[0] != 0;

    wide_ = width_ >= height_ * 3 / 2;
    // A larger text size on a small tile steps down until the words and the smallest circle fit its height. The tile's
    // own name is the first to go when there is no room for it.
    const int min_dia = ui::line_height(Font::ICON_SMALL) + ui::px(8);
    auto text_height = [this]() {
      return (show_name_ ? ui::line_height(Font::TITLE) : 0) + (show_type_ ? ui::line_height(type_font_) : 0) +
             ui::line_height(day_font_);
    };
    auto fits = [&]() { return wide_ ? text_height() <= height_ : min_dia + ui::px(6) + text_height() <= height_; };
    auto step_down = [this]() {
      if (day_font_ == Font::HEADLINE) day_font_ = Font::TITLE;
      else if (type_font_ == Font::TITLE) type_font_ = Font::BODY_LARGE;
      else type_font_ = Font::BODY;
    };
    while (!fits() && (type_font_ != Font::BODY || day_font_ != Font::TITLE)) step_down();
    if (!fits() && show_name_) show_name_ = false;
    const int name_h = ui::line_height(Font::TITLE);
    const int type_h = ui::line_height(type_font_);
    const int day_h = ui::line_height(day_font_);
    const int text_h = (show_name_ ? name_h : 0) + (show_type_ ? type_h : 0) + day_h;
    if (wide_) dia_ = std::min({ui::mm(14), height_ - ui::px(8), width_ / 3});
    else dia_ = std::min({ui::mm(16), width_ - ui::px(8), height_ - text_h - ui::px(8)});
    dia_ = std::max(dia_, ui::line_height(Font::ICON_SMALL) + ui::px(8));
    const int icon_pad = large_text_ ? ui::px(6) : ui::px(12);
    const Font icon_font = dia_ >= ui::line_height(Font::ICON) + icon_pad ? Font::ICON : Font::ICON_SMALL;
    const int ih = ui::line_height(icon_font);

    circle_ = ui::block(c.parent, theme::TRACK);
    lv_obj_set_style_radius(circle_, LV_RADIUS_CIRCLE, 0);
    icon_ = ui::label(circle_, icon_font, theme::MUTED);
    lv_obj_set_style_text_align(icon_, LV_TEXT_ALIGN_CENTER, 0);
    name_ = ui::label(c.parent, Font::TITLE, theme::INK);
    type_ = ui::label(c.parent, type_font_, large_text_ ? theme::INK_SOFT : theme::MUTED);
    day_ = ui::label(c.parent, day_font_, theme::INK);

    const int shown_name_h = show_name_ ? name_h : 0;
    const int shown_type_h = show_type_ ? type_h : 0;
    if (wide_) {
      const int cy = height_ / 2;
      place(circle_, 0, cy - dia_ / 2, dia_, dia_);
      inside(circle_, icon_, dia_, ih);
      const int x = dia_ + ui::px(12), w = width_ - x, top = cy - text_h / 2;
      place(name_, x, top, w, name_h);
      place(type_, x, top + shown_name_h, w, type_h);
      place(day_, x, top + shown_name_h + shown_type_h, w, day_h);
    } else {
      const int gap = ui::px(6);
      const int top = std::max(0, (height_ - dia_ - gap - text_h) / 2);
      place(circle_, (width_ - dia_) / 2, top, dia_, dia_);
      inside(circle_, icon_, dia_, ih);
      lv_obj_set_style_text_align(name_, LV_TEXT_ALIGN_CENTER, 0);
      lv_obj_set_style_text_align(type_, LV_TEXT_ALIGN_CENTER, 0);
      lv_obj_set_style_text_align(day_, LV_TEXT_ALIGN_CENTER, 0);
      const int y = top + dia_ + gap;
      place(name_, 0, y, width_, name_h);
      place(type_, 0, y + shown_name_h, width_, type_h);
      place(day_, 0, y + shown_name_h + shown_type_h, width_, day_h);
    }
    // A label the tile does not show is hidden and kept inside the tile: none of its room lies outside.
    for (auto [label, shown] : {std::pair{name_, show_name_}, std::pair{type_, show_type_}}) {
      if (shown) continue;
      ui::set_text(label, "");
      place(label, 0, 0, 1, 1);
      lv_obj_add_flag(label, LV_OBJ_FLAG_HIDDEN);
    }
    // A text wider than its label rolls by instead of ending in dots (plugin API 0.30).
    if (show_name_) ui::marquee(name_);
    if (show_type_) ui::marquee(type_);
    ui::marquee(day_);
    paint_now();
  }

  void on_state(JsonObjectConst data) override {
    snprintf(state_text_, sizeof state_text_, "%s", data["state"] | "");
    have_state_ = !data["state"].isNull();
    JsonObjectConst a = data["attributes"];
    snprintf(day_text_, sizeof day_text_, "%s", a["day"] | "");
    snprintf(types_text_, sizeof types_text_, "%s", a["types"] | "");
    wrong_ = strcmp(data["wait"] | "", "wrong_entity") == 0;
    paint_now();
  }

  void on_theme() override { paint_now(); }

  // "Over 2 dagen" changes at midnight: paint again when the day turns.
  void on_tick(uint32_t) override {
    int32_t today = 0;
    if (afval_today(&today) && today != last_today_) {
      last_today_ = today;
      paint_now();
    }
  }

  // A tap opens the details card.
  void on_tap() override {
    plugin_->look_paper = static_cast<uint8_t>(color_paper_);
    plugin_->look_organic = static_cast<uint8_t>(color_organic_);
    plugin_->look_rest = static_cast<uint8_t>(color_rest_);
    tessera::open_card(plugin_->plugin_id(), "afval", entity_, tile_);
  }

 private:
  void paint_now() {
    const std::string s = state_text_;
    const bool known = have_state_ && !wrong_ && s != "unavailable" && s != "unknown" && !s.empty();

    if (!known) {
      // Nothing to show yet: a grey trash can and why.
      if (tint_) ui::set_card_color(tessera::CardColor::NONE);
      ui::set_fill(circle_, Tone::NORMAL, theme::TRACK);
      set_bg_opa(circle_, LV_OPA_60);
      ui::set_text(icon_, ui::icon(ICON_REST));
      ui::set_color(icon_, theme::MUTED);
      if (show_name_) {
        ui::set_text(name_, name_text_);
        lv_obj_set_style_text_color(name_, lv_color_white(), 0);
      }
      if (show_type_) ui::set_text(type_, "");
      ui::set_text(day_, plugin_->text(wrong_ ? "wrong" : have_state_ ? "unavailable" : "choose"));
      ui::set_color(day_, theme::MUTED);
      return;
    }

    // The collection: the day from the integration's attribute (else the sensor's state), the type from its text.
    const char *day = day_text_[0] ? day_text_ : state_text_;
    const bool has_types = types_text_[0];
    const Waste waste = has_types ? classify(types_text_) : Waste::OTHER;
    Color color = Color::GREY;
    uint32_t icon = ICON_REST;
    switch (waste) {
      case Waste::PAPER: color = color_paper_; icon = ICON_PAPER; break;
      case Waste::ORGANIC: color = color_organic_; icon = ICON_ORGANIC; break;
      case Waste::REST: color = color_rest_; icon = ICON_REST; break;
      default: break;
    }
    const bool colored = color != Color::GREY;
    // The whole card, edge to edge, in the waste type's colour. The parts on it then take the ink, which reads on every
    // card colour, instead of the type's colour, which would vanish on its own card.
    const bool full = tint_ && colored;
    if (tint_) ui::set_card_color(full ? card_of(color) : tessera::CardColor::NONE);

    if (full) {
      ui::set_fill(circle_, Tone::NORMAL, theme::INK);
      set_bg_opa(circle_, LV_OPA_10);
      paint(icon_, color, false);
      if (show_name_) lv_obj_set_style_text_color(name_, lv_color_white(), 0);
      if (show_type_) ui::set_color(type_, theme::SLATE);
      ui::set_color(day_, theme::INK);
    } else if (colored) {
      paint(circle_, color, true);
      set_bg_opa(circle_, LV_OPA_20);
      paint(icon_, color, false);
      if (show_name_) lv_obj_set_style_text_color(name_, lv_color_white(), 0);
      if (show_type_) ui::set_color(type_, large_text_ ? theme::INK_SOFT : theme::MUTED);
      ui::set_color(day_, theme::INK);
    } else {
      ui::set_fill(circle_, Tone::NORMAL, theme::TRACK);
      set_bg_opa(circle_, LV_OPA_60);
      ui::set_color(icon_, theme::MUTED);
      if (show_name_) lv_obj_set_style_text_color(name_, lv_color_white(), 0);
      if (show_type_) ui::set_color(type_, large_text_ ? theme::INK_SOFT : theme::MUTED);
      ui::set_color(day_, theme::INK);
    }
    ui::set_text(icon_, ui::icon(icon));
    if (show_name_) ui::set_text(name_, name_text_);

    // A long word (the rest group's four types) steps down a size on a narrow tile rather than being cut at once.
    if (show_type_) {
      ui::set_font(type_, fitting(types_text_, text_room(), type_font_, Font::BODY));
      ui::set_text(type_, has_types ? types_text_ : plugin_->text("none"));
    }
    char day_display[128];
    int32_t today = 0, date = 0;
    if (afval_today(&today) && afval_parse_date(day, today, &date) && date >= today) {
      const int days = date - today;
      const std::string when = days == 0   ? std::string(plugin_->text("today"))
                               : days == 1 ? std::string(plugin_->text("tomorrow"))
                                           : tessera::days_text(days);
      snprintf(day_display, sizeof(day_display), "%s (%s)", when.c_str(),
               tessera::date_text(static_cast<uint32_t>(date) * 86400u + 43200u).c_str());
    } else {
      snprintf(day_display, sizeof(day_display), "%s %s", plugin_->text("next_collection"), day);
    }
    ui::set_font(day_, fitting(day_display, text_room(), day_font_, Font::BODY_LARGE));
    ui::set_text(day_, day_display);
  }

  // The width the words have: beside the circle on a wide tile, the whole tile else.
  int text_room() const { return wide_ ? width_ - dia_ - ui::px(12) : width_; }

  AfvalStatus *plugin_;
  std::string entity_;
  int tile_ = -1;
  int width_ = 0, height_ = 0, dia_ = 0;
  bool wide_ = false, tint_ = true, show_type_ = true, large_text_ = false, have_state_ = false, wrong_ = false,
       show_name_ = false;
  Color color_paper_ = Color::BROWN, color_organic_ = Color::GREEN, color_rest_ = Color::BLUE;
  Font type_font_ = Font::BODY, day_font_ = Font::TITLE;
  char state_text_[64]{}, day_text_[64]{}, types_text_[64]{}, name_text_[64]{};
  int32_t last_today_ = 0;
  lv_obj_t *circle_{}, *icon_{}, *name_{}, *type_{}, *day_{};
};

// ---- The card -----------------------------------------------------------------------------------------------------

// The coming collections of the waste calendar, asked of Home Assistant through the app (calendar.get_events): THIS WEEK
// and UPCOMING COLLECTIONS, each in a panel, the collections of a day under one heading with how far away it is.

// Colour and icon of a collection, by the words the calendar uses.
static void look_of(const std::string &name, Color *color, uint32_t *icon) {
  const std::string t = lower(name.c_str());
  auto has = [&](const char *word) { return t.find(word) != std::string::npos; };
  if (has("papier") || has("karton")) {
    *color = Color::BROWN;
    *icon = ICON_PAPER;
  } else if (has("gft") || has("keuken") || has("tuin")) {
    *color = Color::GREEN;
    *icon = ICON_ORGANIC;
  } else if (has("pmd")) {
    *color = Color::BLUE;
    *icon = ICON_PAPER;
  } else if (has("rest")) {
    *color = Color::YELLOW;
    *icon = ICON_REST;
  } else {
    *color = Color::GREY;
    *icon = ICON_REST;
  }
}

class AfvalCard : public tessera::Card {
 public:
  explicit AfvalCard(AfvalStatus *plugin) : plugin_(plugin) {}
  ~AfvalCard() override {
    if (plugin_->open_card_ == this) plugin_->open_card_ = nullptr;
  }

  void open(const tessera::CardContext &c) override {
    parent_ = c.parent;
    width_ = c.width;
    height_ = c.height;
    pad_ = ui::px(14);
    inner_ = std::max(1, width_ - 2 * pad_);

    // An opaque card surface and a vertical scroll area.
    lv_obj_set_style_bg_opa(parent_, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(parent_, ui::color(theme::CARD), 0);
    lv_obj_add_flag(parent_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(parent_, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(parent_, LV_SCROLLBAR_MODE_OFF);

    note_ = ui::label(parent_, Font::BODY_LARGE, theme::MUTED);
    place(note_, pad_, ui::px(8), inner_, ui::line_height(Font::BODY_LARGE));
    ui::set_text(note_, plugin_->text("waiting"));

    plugin_->open_card_ = this;
    calendar_ = plugin_->calendar();
    JsonDocument request;
    request["ask"] = "call_service:calendar.get_events";
    request["data"]["entity_id"] = calendar_;
    request["data"]["duration"]["days"] = 28;
    asked_ = tessera::send(plugin_, request.as<JsonObjectConst>());
    if (!asked_) ui::set_text(note_, plugin_->text("failed"));
  }

  // The answer: {"re", "ok", "result": {"calendar.x": {"events": [{"start", "summary"}, ...]}}}.
  void answer(JsonObjectConst message) {
    if (built_ || (message["re"] | 0u) != asked_) return;
    if (!(message["ok"] | false)) {
      ui::set_text(note_, plugin_->text("failed"));
      return;
    }
    if (!afval_today(&today_)) {
      ui::set_text(note_, plugin_->text("unavailable"));
      return;
    }
    built_ = true;

    for (JsonObjectConst event : message["result"][calendar_]["events"].as<JsonArrayConst>()) {
      char day[11];
      snprintf(day, sizeof day, "%.10s", event["start"] | "");
      int32_t date = 0;
      if (!afval_parse_date(day, today_, &date) || date < today_) continue;
      // One event can hold several types ("PMD, Restafval"): one collection each.
      const std::string summary = event["summary"] | "";
      size_t from = 0;
      while (from <= summary.size()) {
        const size_t comma = summary.find(',', from);
        const std::string part = summary.substr(from, comma == std::string::npos ? std::string::npos : comma - from);
        const size_t a = part.find_first_not_of(' ');
        const size_t b = part.find_last_not_of(' ');
        if (a != std::string::npos) add(date, part.substr(a, b - a + 1));
        if (comma == std::string::npos) break;
        from = comma + 1;
      }
    }
    std::sort(items_.begin(), items_.end(), [](const Item &x, const Item &y) {
      if (x.date != y.date) return x.date < y.date;
      return x.name < y.name;
    });

    lv_obj_add_flag(note_, LV_OBJ_FLAG_HIDDEN);
    const int32_t weekday = ((today_ + 3) % 7 + 7) % 7;  // Monday is 0
    const int32_t week_end = today_ + (6 - weekday);     // the Sunday of this week
    int y = ui::px(8);
    y = section("this_week", y);
    y = render(y, true, week_end) + ui::px(20);
    y = section("upcoming", y);
    y = render(y, false, week_end);
    // Room under the last row, so the list scrolls clear of the bottom edge.
    lv_obj_t *end = ui::block(parent_, theme::CARD);
    set_bg_opa(end, LV_OPA_TRANSP);
    inert(end);
    place(end, pad_, y + ui::px(16), 1, 1);
  }

 private:
  struct Item {
    int32_t date = 0;
    Color color = Color::GREY;
    uint32_t icon = ICON_REST;
    std::string name;
  };

  void add(int32_t date, std::string name) {
    name[0] = static_cast<char>(toupper(static_cast<unsigned char>(name[0])));
    for (const Item &it : items_)
      if (it.date == date && it.name == name) return;
    Item item;
    item.date = date;
    item.name = name;
    look_of(name, &item.color, &item.icon);
    items_.push_back(item);
  }

  // "MAANDAG 21 DECEMBER"
  std::string day_title(int32_t date) const {
    int year = 0;
    unsigned month = 0, day = 0;
    afval_civil_from_days(date, &year, &month, &day);
    char key[8];
    snprintf(key, sizeof key, "wd%d", static_cast<int>(((date + 3) % 7 + 7) % 7));
    const std::string weekday = plugin_->text(key);
    snprintf(key, sizeof key, "mo%u", month);
    const std::string month_name = plugin_->text(key);
    char out[64];
    snprintf(out, sizeof out, "%s %u %s", weekday.c_str(), day, month_name.c_str());
    return out;
  }

  int section(const char *key, int y) {
    lv_obj_t *label = ui::label(parent_, Font::BODY, theme::MUTED);
    place(label, pad_, y + ui::px(4), inner_, ui::line_height(Font::BODY));
    ui::set_text(label, plugin_->text(key));
    return y + ui::line_height(Font::BODY) + ui::px(20);
  }

  // A part that only draws: a finger on it scrolls the list, nothing more.
  void inert(lv_obj_t *obj) {
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
  }

  void panel(int y, int h) {
    lv_obj_t *p = ui::block(parent_, theme::TRACK);
    lv_obj_set_style_radius(p, ui::px(12), 0);
    set_bg_opa(p, LV_OPA_60);
    inert(p);
    place(p, pad_, y, inner_, h);
  }

  void divider(int x, int y, int w) {
    lv_obj_t *line = ui::block(parent_, theme::INK);
    set_bg_opa(line, LV_OPA_20);
    inert(line);
    place(line, x, y, w, 1);
  }

  // One panel: the collections of THIS WEEK (week) or of the weeks after it. Returns the y under the panel.
  int render(int y, bool week, int32_t week_end) {
    std::vector<const Item *> list;
    for (const Item &it : items_)
      if ((it.date <= week_end) == week) list.push_back(&it);

    const int lh = ui::line_height(Font::BODY_LARGE);
    const int lh_small = ui::line_height(Font::BODY);
    const int lh_icon = ui::line_height(Font::ICON_SMALL);
    const int head_h = lh + ui::px(24);
    const int row_h = lh + ui::px(40);
    const int group_gap = ui::px(16);
    const int pad_y = ui::px(10);
    const int ip = ui::px(12);
    const int x0 = pad_ + ip;
    const int iw = inner_ - 2 * ip;
    const int icon_w = ui::px(36);
    const int rel_w = ui::px(130);

    if (list.empty()) {
      const int empty_h = lh + ui::px(32);
      panel(y, empty_h);
      lv_obj_t *text = ui::label(parent_, Font::BODY_LARGE, theme::MUTED);
      place(text, x0, y + (empty_h - lh) / 2, iw, lh);
      ui::set_text(text, plugin_->text(week ? "empty_week" : "empty_upcoming"));
      return y + empty_h;
    }

    int groups = 0;
    int32_t previous = INT32_MIN;
    for (const Item *it : list) {
      if (it->date != previous) ++groups;
      previous = it->date;
    }
    const int h = 2 * pad_y + groups * head_h + (groups - 1) * group_gap + static_cast<int>(list.size()) * row_h;
    panel(y, h);

    int cy = y + pad_y;
    previous = INT32_MIN;
    for (const Item *it : list) {
      const bool first = it->date != previous;
      if (first) {
        if (previous != INT32_MIN) {
          // Between two days: air, a line in the middle of it, air.
          cy += group_gap / 2;
          divider(x0, cy, iw);
          cy += group_gap - group_gap / 2;
        }
        lv_obj_t *title = ui::label(parent_, Font::BODY_LARGE, theme::INK);
        place(title, x0, cy + (head_h - lh) / 2, iw, lh);
        ui::set_text(title, day_title(it->date));
        cy += head_h;
        previous = it->date;
      } else {
        divider(x0, cy, iw);
      }

      lv_obj_t *icon = ui::label(parent_, Font::ICON_SMALL, theme::INK);
      paint(icon, it->color, false);
      ui::set_text(icon, ui::icon(it->icon));
      place(icon, x0, cy + (row_h - lh_icon) / 2, icon_w, lh_icon);

      lv_obj_t *name = ui::label(parent_, Font::BODY_LARGE, theme::INK);
      place(name, x0 + icon_w, cy + (row_h - lh) / 2, iw - icon_w - (first ? rel_w : 0), lh);
      ui::set_text(name, it->name);

      // How far away, at the right of the first collection of the day.
      if (first) {
        const int days = it->date - today_;
        const std::string relative = days == 0   ? std::string(plugin_->text("today"))
                                     : days == 1 ? std::string(plugin_->text("tomorrow"))
                                                 : tessera::days_text(days);
        lv_obj_t *rel = ui::label(parent_, Font::BODY, theme::MUTED);
        ui::set_tone(rel, Tone::GOOD, theme::MUTED);
        lv_obj_set_style_text_align(rel, LV_TEXT_ALIGN_RIGHT, 0);
        place(rel, x0 + iw - rel_w, cy + (row_h - lh_small) / 2, rel_w, lh_small);
        ui::set_text(rel, relative);
      }
      cy += row_h;
    }
    return y + h;
  }

  AfvalStatus *plugin_;
  lv_obj_t *parent_{}, *note_{};
  int width_ = 0, height_ = 0, pad_ = 0, inner_ = 0;
  int32_t today_ = 0;
  uint32_t asked_ = 0;
  bool built_ = false;
  std::string calendar_;
  std::vector<Item> items_;
};

void AfvalStatus::setup() {
  add_tile("next", [this]() { return new NextTile(this); });
  add_card("afval", [this]() { return new AfvalCard(this); }, true);
}

void AfvalStatus::on_message(JsonObjectConst message) {
  if (open_card_) open_card_->answer(message);
}

}  // namespace esphome::afval_status
