#include "afval_status.h"
#include "esphome/core/time.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>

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

// ---- The tile -----------------------------------------------------------------------------------------------------

// The next collection: its icon in a circle of the waste type's colour, the tile's name, the waste type and the day.
// Square or tall, the circle above and the words under it; wide, the circle at the left and the words beside it. The
// whole card takes the colour when the tile says so.

// Date helpers for the collection details dialog.
static int32_t afval_civil_days(int year, unsigned month, unsigned day) {
  year -= month <= 2;
  const int era = (year >= 0 ? year : year - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(year - era * 400);
  const unsigned doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  return era * 146097 + static_cast<int32_t>(
      yoe * 365 + yoe / 4 - yoe / 100 + doy) - 719468;
}

static bool afval_today(int32_t *result) {
  const uint32_t now = tessera::epoch();
  if (!now || result == nullptr) return false;

  const ESPTime local = ESPTime::from_epoch_local(now);
  if (local.year < 2000 || local.month < 1 || local.month > 12 ||
      local.day_of_month < 1 || local.day_of_month > 31) return false;

  *result = afval_civil_days(local.year, local.month, local.day_of_month);
  return true;
}

static bool afval_parse_date(const char *value, int32_t today, int32_t *result) {
  if (value == nullptr || result == nullptr) return false;

  int year = 0, month = 0, day = 0, consumed = 0;
  bool has_year = false;

  if (sscanf(value, "%4d-%2d-%2d%n", &year, &month, &day, &consumed) == 3 &&
      value[consumed] == '\0' && consumed == 10) {
    has_year = true;
  } else {
    consumed = 0;
    if (sscanf(value, "%2d-%2d%n", &day, &month, &consumed) != 2 ||
        value[consumed] != '\0' || consumed != 5) return false;

    const uint32_t now = tessera::epoch();
    if (!now) return false;
    const ESPTime local = ESPTime::from_epoch_local(now);
    if (local.year < 2000) return false;
    year = local.year;
  }

  if (month < 1 || month > 12 || day < 1 || day > 31) return false;

  const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
  const int month_days[] = {31, leap ? 29 : 28, 31, 30, 31, 30,
                            31, 31, 30, 31, 30, 31};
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

  // A tap opens the details card, in the colours of this tile.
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
    snprintf(day_display, sizeof(day_display), "%s %s", plugin_->text("next_collection"), day);
    ui::set_font(day_, fitting(day_display, text_room(), day_font_, Font::BODY_LARGE));
    ui::set_text(day_, day_display);
  }

  // The width the words have: beside the circle on a wide tile, the whole tile else.
  int text_room() const { return wide_ ? width_ - dia_ - ui::px(12) : width_; }

  AfvalStatus *plugin_;
  std::string entity_;
  int tile_ = -1;
  int width_ = 0, height_ = 0, dia_ = 0;
  bool wide_ = false, tint_ = true, show_type_ = true, large_text_ = false, have_state_ = false, wrong_ = false, show_name_ = false;
  Color color_paper_ = Color::BROWN, color_organic_ = Color::GREEN, color_rest_ = Color::BLUE;
  Font type_font_ = Font::BODY, day_font_ = Font::TITLE;
  char state_text_[64]{}, day_text_[64]{}, types_text_[64]{}, name_text_[64]{};
  lv_obj_t *circle_{}, *icon_{}, *name_{}, *type_{}, *day_{};
};

// ---- The card -----------------------------------------------------------------------------------------------------

// The details of the next collection, opened by a tap on the tile: the waste type's icon in a disc of the colour the tile
// has, the day large, a pill with the waste type, and the two facts under a line. What does not fit the height goes: the
// facts first, then the pill.
class AfvalCard : public tessera::Card {
 public:
  explicit AfvalCard(AfvalStatus *plugin) : plugin_(plugin) {}

  void open(const tessera::CardContext &c) override {
    width_ = c.width;
    height_ = c.height;
    pad_ = ui::px(14);
    inner_ = std::max(1, width_ - 2 * pad_);

    // An opaque card surface and a vertical scroll area.
    lv_obj_set_style_bg_opa(c.parent, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(c.parent, ui::color(theme::CARD), 0);
    lv_obj_add_flag(c.parent, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(c.parent, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(c.parent, LV_SCROLLBAR_MODE_OFF);

    section_week_ = ui::label(c.parent, Font::BODY_LARGE, theme::MUTED);
    section_upcoming_ = ui::label(c.parent, Font::BODY_LARGE, theme::MUTED);
    empty_week_ = ui::label(c.parent, Font::BODY, theme::MUTED);
    empty_upcoming_ = ui::label(c.parent, Font::BODY, theme::MUTED);
    empty_all_ = ui::label(c.parent, Font::BODY_LARGE, theme::MUTED);

    ui::set_text(section_week_, plugin_->text("this_week"));
    ui::set_text(section_upcoming_, plugin_->text("upcoming"));
    ui::set_text(empty_week_, plugin_->text("empty_week"));
    ui::set_text(empty_upcoming_, plugin_->text("empty_upcoming"));
    ui::set_text(empty_all_, plugin_->text("empty_all"));

    ui::set_color(section_week_, theme::MUTED);
    ui::set_color(section_upcoming_, theme::MUTED);

    for (int i = 0; i < MAX_ITEMS; ++i) {
      rows_[i].icon = ui::label(c.parent, Font::ICON, theme::INK);
      rows_[i].date = ui::label(c.parent, Font::BODY_LARGE, theme::INK);
      rows_[i].relative = ui::label(c.parent, Font::BODY, theme::MUTED);
      rows_[i].name = ui::label(c.parent, Font::BODY_LARGE, theme::INK);
      lv_obj_set_style_text_align(rows_[i].relative, LV_TEXT_ALIGN_RIGHT, 0);
    }

    paint_now();
  }

  void on_state(JsonObjectConst data) override {
    count_ = 0;
    wrong_ = strcmp(data["wait"] | "", "wrong_entity") == 0;

    int32_t today = 0;
    have_today_ = afval_today(&today);
    today_ = today;

    if (!have_today_) {
      paint_now();
      return;
    }

    // The main sensor can contain more than one waste type.
    JsonObjectConst attributes = data["attributes"];
    const char *main_day = attributes["day"] | data["state"] | "";
    const char *main_types = attributes["types"] | "";

    if (!wrong_ && main_day[0] && main_types[0] &&
        strcmp(data["state"] | "", "unavailable") != 0 &&
        strcmp(data["state"] | "", "unknown") != 0) {
      int32_t date = 0;
      if (afval_parse_date(main_day, today_, &date)) {
        add_main_types(main_types, date);
      }
    }

    // The six independently selected Home Assistant sensors.
    JsonObjectConst entities = data["entities"];

    add_sensor(entities, "sensor_gft", "waste_gft",
               Color::GREEN, ICON_ORGANIC);
    add_sensor(entities, "sensor_kitchen", "waste_kitchen",
               Color::GREEN, ICON_ORGANIC);
    add_sensor(entities, "sensor_pmd", "waste_pmd",
               Color::BLUE, ICON_PAPER);
    add_sensor(entities, "sensor_rest", "waste_rest",
               Color::YELLOW, ICON_REST);
    add_sensor(entities, "sensor_paper", "waste_paper",
               Color::BROWN, ICON_PAPER);
    add_sensor(entities, "sensor_garden", "waste_garden",
               Color::GREEN, ICON_ORGANIC);

    std::sort(items_, items_ + count_,
              [](const Item &a, const Item &b) {
                if (a.date != b.date) return a.date < b.date;
                return strcmp(a.name, b.name) < 0;
              });

    paint_now();
  }

  void on_tick(uint32_t epoch) override {
    int32_t today = 0;
    if (afval_today(&today) && today != today_) {
      today_ = today;
      paint_now();
    }
  }

  void on_theme() override {
    paint_now();
  }

 private:
  static constexpr int MAX_ITEMS = 12;

  struct Item {
    int32_t date = 0;
    Color color = Color::GREY;
    uint32_t icon = ICON_REST;
    char name[40]{};
  };

  struct Row {
    lv_obj_t *icon = nullptr;
    lv_obj_t *date = nullptr;
    lv_obj_t *relative = nullptr;
    lv_obj_t *name = nullptr;
  };

  void add_item(int32_t date, const char *name, Color color,
                uint32_t icon) {
    if (date < today_ || !name || !name[0]) return;

    for (int i = 0; i < count_; ++i) {
      if (items_[i].date == date &&
          strcmp(items_[i].name, name) == 0) return;
    }

    if (count_ >= MAX_ITEMS) return;

    Item &item = items_[count_++];
    item.date = date;
    item.color = color;
    item.icon = icon;
    snprintf(item.name, sizeof(item.name), "%s", name);
  }

  void add_main_types(const char *types, int32_t date) {
    const std::string t = lower(types);
    bool matched = false;

    if (t.find("papier") != std::string::npos) {
      add_item(date, plugin_->text("waste_paper"),
               Color::BROWN, ICON_PAPER);
      matched = true;
    }
    if (t.find("gft") != std::string::npos) {
      add_item(date, plugin_->text("waste_gft"),
               Color::GREEN, ICON_ORGANIC);
      matched = true;
    }
    if (t.find("keukenafval") != std::string::npos) {
      add_item(date, plugin_->text("waste_kitchen"),
               Color::GREEN, ICON_ORGANIC);
      matched = true;
    }
    if (t.find("tuinafval") != std::string::npos) {
      add_item(date, plugin_->text("waste_garden"),
               Color::GREEN, ICON_ORGANIC);
      matched = true;
    }
    if (t.find("pmd") != std::string::npos) {
      add_item(date, plugin_->text("waste_pmd"),
               Color::BLUE, ICON_PAPER);
      matched = true;
    }
    if (t.find("restafval") != std::string::npos) {
      add_item(date, plugin_->text("waste_rest"),
               Color::YELLOW, ICON_REST);
      matched = true;
    }

    if (!matched) {
      Color color = Color::GREY;
      uint32_t icon = ICON_REST;
      switch (classify(types)) {
        case Waste::PAPER: color = Color::BROWN; icon = ICON_PAPER; break;
        case Waste::ORGANIC: color = Color::GREEN; icon = ICON_ORGANIC; break;
        case Waste::REST: color = Color::YELLOW; icon = ICON_REST; break;
        default: break;
      }
      add_item(date, types, color, icon);
    }
  }

  void add_sensor(JsonObjectConst entities, const char *option,
                  const char *translation, Color color, uint32_t icon) {
    JsonObjectConst entity = entities[option];
    if (entity.isNull()) return;

    const char *state = entity["state"] | "";
    if (!state[0] || strcmp(state, "unknown") == 0 ||
        strcmp(state, "unavailable") == 0) return;

    int32_t date = 0;
    if (!afval_parse_date(state, today_, &date)) return;

    add_item(date, plugin_->text(translation), color, icon);
  }

  void hide(lv_obj_t *obj) {
    lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    place(obj, 0, 0, 1, 1);
  }

  void show(lv_obj_t *obj) {
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
  }

  void paint_now() {
    if (!section_week_) return;

    const int32_t weekday = ((today_ + 3) % 7 + 7) % 7;
    const int32_t week_end = today_ + (6 - weekday);

    int y = ui::px(8);
    const int section_h = ui::line_height(Font::BODY_LARGE) + ui::px(12);
    const int row_h = ui::px(48);
    const int icon_w = ui::px(38);
    const int date_w = ui::px(105);
    const int relative_w = ui::px(90);

    int week_count = 0;
    int upcoming_count = 0;
    for (int i = 0; i < count_; ++i) {
      if (items_[i].date <= week_end) ++week_count;
      else ++upcoming_count;
    }

    if (!have_today_) {
      ui::set_text(empty_all_, plugin_->text("unavailable"));
      show(empty_all_);
      place(empty_all_, pad_, y, inner_, section_h);
      y += section_h;
    } else {
      hide(empty_all_);

      if (week_count > 0) {
        show(section_week_);
        place(section_week_, pad_, y, inner_, section_h);
        y += section_h;
      } else {
        hide(section_week_);
      }

      if (week_count == 0) {
        show(empty_week_);
        place(empty_week_, pad_, y, inner_, section_h);
        y += section_h;
      } else {
        hide(empty_week_);
      }

      int previous_date = INT32_MIN;
      for (int i = 0; i < count_; ++i) {
        const Item &item = items_[i];
        if (item.date > week_end) continue;

        Row &row = rows_[i];
        const bool first = item.date != previous_date;

        if (first) {
          const uint32_t stamp =
              static_cast<uint32_t>(item.date) * 86400u + 43200u;
          const std::string date_text = tessera::date_text(stamp);
          const int days = item.date - today_;
          const std::string relative =
              days == 0 ? plugin_->text("today") :
              days == 1 ? plugin_->text("tomorrow") :
              tessera::days_text(days);

          ui::set_text(row.date, date_text.c_str());
          ui::set_text(row.relative, relative.c_str());
          show(row.date);
          show(row.relative);
          place(row.date, pad_, y, date_w, ui::line_height(Font::BODY_LARGE));
          place(row.relative, width_ - pad_ - relative_w, y,
                relative_w, ui::line_height(Font::BODY));
          previous_date = item.date;
        } else {
          hide(row.date);
          hide(row.relative);
        }

        ui::set_text(row.icon, ui::icon(item.icon));
        paint(row.icon, item.color, false);
        ui::set_text(row.name, item.name);
        show(row.icon);
        show(row.name);

        place(row.icon, pad_, y + ui::px(19), icon_w, ui::line_height(Font::ICON));
        place(row.name, pad_ + icon_w, y + ui::px(19),
              inner_ - icon_w, ui::line_height(Font::BODY_LARGE));

        y += row_h;
      }

      if (true) {
        y += ui::px(8);
        show(section_upcoming_);
        place(section_upcoming_, pad_, y, inner_, section_h);
        y += section_h;
      } else {
        hide(section_upcoming_);
      }

      if (upcoming_count == 0) {
        show(empty_upcoming_);
        place(empty_upcoming_, pad_, y, inner_, section_h);
        y += section_h;
      } else {
        hide(empty_upcoming_);
      }

      previous_date = INT32_MIN;
      for (int i = 0; i < count_; ++i) {
        const Item &item = items_[i];
        if (item.date <= week_end) continue;

        Row &row = rows_[i];
        const bool first = item.date != previous_date;

        if (first) {
          const uint32_t stamp =
              static_cast<uint32_t>(item.date) * 86400u + 43200u;
          const std::string date_text = tessera::date_text(stamp);
          const int days = item.date - today_;
          const std::string relative =
              days == 0 ? plugin_->text("today") :
              days == 1 ? plugin_->text("tomorrow") :
              tessera::days_text(days);

          ui::set_text(row.date, date_text.c_str());
          ui::set_text(row.relative, relative.c_str());
          show(row.date);
          show(row.relative);
          place(row.date, pad_, y, date_w, ui::line_height(Font::BODY_LARGE));
          place(row.relative, width_ - pad_ - relative_w, y,
                relative_w, ui::line_height(Font::BODY));
          previous_date = item.date;
        } else {
          hide(row.date);
          hide(row.relative);
        }

        ui::set_text(row.icon, ui::icon(item.icon));
        paint(row.icon, item.color, false);
        ui::set_text(row.name, item.name);
        show(row.icon);
        show(row.name);

        place(row.icon, pad_, y + ui::px(19), icon_w, ui::line_height(Font::ICON));
        place(row.name, pad_ + icon_w, y + ui::px(19),
              inner_ - icon_w, ui::line_height(Font::BODY_LARGE));

        y += row_h;
      }

      if (count_ == 0) {
        show(empty_week_);
        place(empty_week_, pad_, y, inner_, section_h);
      }
    }

    for (int i = count_; i < MAX_ITEMS; ++i) {
      hide(rows_[i].icon);
      hide(rows_[i].date);
      hide(rows_[i].relative);
      hide(rows_[i].name);
    }

    // Give LVGL enough content height to make the list scroll.
    lv_obj_update_layout(section_week_);
    lv_obj_set_height(section_week_, section_h);
    lv_obj_set_height(section_upcoming_, section_h);
    lv_obj_set_height(empty_week_, section_h);
    lv_obj_set_height(empty_upcoming_, section_h);
    lv_obj_set_height(empty_all_, section_h);
    lv_obj_set_height(rows_[0].name, ui::line_height(Font::BODY_LARGE));
    lv_obj_set_scrollbar_mode(
        lv_obj_get_parent(section_week_), LV_SCROLLBAR_MODE_OFF);
  }

  AfvalStatus *plugin_;
  int width_ = 0;
  int height_ = 0;
  int pad_ = 0;
  int inner_ = 0;
  int count_ = 0;
  int32_t today_ = 0;
  bool have_today_ = false;
  bool wrong_ = false;

  Item items_[MAX_ITEMS]{};
  Row rows_[MAX_ITEMS]{};

  lv_obj_t *section_week_ = nullptr;
  lv_obj_t *section_upcoming_ = nullptr;
  lv_obj_t *empty_week_ = nullptr;
  lv_obj_t *empty_upcoming_ = nullptr;
  lv_obj_t *empty_all_ = nullptr;
};

void AfvalStatus::setup() {
  add_tile("next", [this]() { return new NextTile(this); });
  add_card("afval", [this]() { return new AfvalCard(this); });
}

}  // namespace esphome::afval_status
