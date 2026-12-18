#include "afval_status.h"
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
    color_paper_ = static_cast<Color>(plugin_->look_paper);
    color_organic_ = static_cast<Color>(plugin_->look_organic);
    color_rest_ = static_cast<Color>(plugin_->look_rest);

    pad_ = ui::px(16);
    inner_ = std::max(1, width_ - 2 * pad_);
    gap_ = ui::px(10);
    day_h_ = ui::line_height(Font::HEADLINE);
    cap_h_ = ui::line_height(Font::BODY);
    pill_h_ = ui::line_height(Font::BODY_LARGE) + ui::px(14);
    row_h_ = ui::line_height(Font::BODY_LARGE) + ui::px(18);
    const int min_dia = ui::mm(12);
    dia_ = ui::mm(24);
    show_rows_ = true;
    show_pill_ = true;
    auto total = [this]() {
      return dia_ + gap_ + day_h_ + cap_h_ + (show_pill_ ? gap_ + pill_h_ : 0) +
             (show_rows_ ? 2 * gap_ + 1 + 2 * row_h_ : 0);
    };
    if (total() > height_) show_rows_ = false;
    if (total() > height_) dia_ = std::max(min_dia, dia_ - (total() - height_));
    if (total() > height_) show_pill_ = false;
    if (total() > height_) dia_ = std::max(min_dia, dia_ - (total() - height_));
    const int icon_pad = ui::px(16);
    const Font icon_font = dia_ >= ui::line_height(Font::ICON) + icon_pad ? Font::ICON : Font::ICON_SMALL;

    int y = std::max(0, (height_ - total()) / 2);
    circle_ = ui::block(c.parent, theme::TRACK);
    lv_obj_set_style_radius(circle_, LV_RADIUS_CIRCLE, 0);
    place(circle_, (width_ - dia_) / 2, y, dia_, dia_);
    icon_ = ui::label(circle_, icon_font, theme::INK);
    lv_obj_set_style_text_align(icon_, LV_TEXT_ALIGN_CENTER, 0);
    inside(circle_, icon_, dia_, ui::line_height(icon_font));
    lv_obj_set_style_transform_pivot_x(icon_, dia_ / 2, 0);
    lv_obj_set_style_transform_pivot_y(icon_, ui::line_height(icon_font) / 2, 0);
    lv_obj_set_style_transform_zoom(icon_, 384, 0);
    y += dia_ + gap_;

    day_ = ui::label(c.parent, Font::HEADLINE, theme::INK);
    lv_obj_set_style_text_align(day_, LV_TEXT_ALIGN_CENTER, 0);
    place(day_, pad_, y, inner_, day_h_);
    y += day_h_;
    cap_ = ui::label(c.parent, Font::BODY, theme::MUTED);
    lv_obj_set_style_text_align(cap_, LV_TEXT_ALIGN_CENTER, 0);
    place(cap_, pad_, y, inner_, cap_h_);
    y += cap_h_;

    pill_ = ui::block(c.parent, theme::TRACK);
    lv_obj_set_style_radius(pill_, LV_RADIUS_CIRCLE, 0);
    pill_text_ = ui::label(pill_, Font::BODY_LARGE, theme::INK);
    lv_obj_set_style_text_align(pill_text_, LV_TEXT_ALIGN_CENTER, 0);
    pill_y_ = y + gap_;
    y = pill_y_ + pill_h_;
    if (!show_pill_) {
      place(pill_, 0, 0, 1, 1);
      lv_obj_add_flag(pill_, LV_OBJ_FLAG_HIDDEN);
      y = pill_y_ - gap_;
    }

    rule_ = ui::block(c.parent, theme::TRACK);
    lv_obj_set_style_radius(rule_, 0, 0);
    date_key_ = ui::label(c.parent, Font::BODY_LARGE, theme::MUTED);
    date_val_ = ui::label(c.parent, Font::TITLE, theme::INK);
    type_key_ = ui::label(c.parent, Font::BODY_LARGE, theme::MUTED);
    type_val_ = ui::label(c.parent, Font::TITLE, theme::INK);
    lv_obj_set_style_text_align(date_val_, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_align(type_val_, LV_TEXT_ALIGN_RIGHT, 0);
    ui::set_text(date_key_, plugin_->text("date"));
    ui::set_text(type_key_, plugin_->text("type"));
    ui::set_text(cap_, plugin_->text("next"));
    key_w_ = std::max(ui::text_width(plugin_->text("date"), Font::BODY_LARGE),
                      ui::text_width(plugin_->text("type"), Font::BODY_LARGE)) + ui::px(16);
    if (show_rows_) {
      const int ry = y + gap_;
      place(rule_, pad_, ry, inner_, 1);
      const int r1 = ry + 1 + gap_;
      const int r2 = r1 + row_h_;
      const int key_h = ui::line_height(Font::BODY_LARGE), val_h = ui::line_height(Font::TITLE);
      place(date_key_, pad_, r1 + (row_h_ - key_h) / 2, key_w_, key_h);
      place(date_val_, pad_ + key_w_, r1 + (row_h_ - val_h) / 2, inner_ - key_w_, val_h);
      place(type_key_, pad_, r2 + (row_h_ - key_h) / 2, key_w_, key_h);
      place(type_val_, pad_ + key_w_, r2 + (row_h_ - val_h) / 2, inner_ - key_w_, val_h);
    } else {
      for (lv_obj_t *o : {rule_, date_key_, date_val_, type_key_, type_val_}) {
        place(o, 0, 0, 1, 1);
        lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
      }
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

 private:
  void paint_now() {
    const std::string s = state_text_;
    const bool known = have_state_ && !wrong_ && s != "unavailable" && s != "unknown" && !s.empty();
    const char *day = day_text_[0] ? day_text_ : state_text_;
    const bool has_types = types_text_[0];

    Color color = Color::GREY;
    uint32_t icon = ICON_REST;
    if (known && has_types) {
      switch (classify(types_text_)) {
        case Waste::PAPER: color = color_paper_; icon = ICON_PAPER; break;
        case Waste::ORGANIC: color = color_organic_; icon = ICON_ORGANIC; break;
        case Waste::REST: color = color_rest_; icon = ICON_REST; break;
        default: break;
      }
    }
    // The disc and the pill wear the colour the tile's card has: the screen's own card colour for it, as the card's
    // surface, so the dialog and the tile look like one thing.
    const bool colored = color != Color::GREY;
    const lv_color_t fill = colored ? ui::card_color(card_of(color)) : ui::color(theme::TRACK);
    lv_obj_set_style_bg_color(circle_, fill, 0);
    set_bg_opa(circle_, LV_OPA_COVER);
    if (colored) {
      paint(icon_, color, false);
    } else {
      ui::set_color(icon_, theme::MUTED);
    }
    ui::set_text(icon_, ui::icon(icon));

    ui::set_text(day_, known ? day : plugin_->text(wrong_ ? "wrong" : have_state_ ? "unavailable" : "choose"));
    ui::set_font(day_, fitting(known ? day : plugin_->text("unavailable"), inner_, Font::HEADLINE, Font::BODY_LARGE));
    ui::set_color(day_, known ? theme::INK : theme::MUTED);
    ui::set_text(cap_, known ? plugin_->text("next") : "");

    const char *type_shown = known && has_types ? types_text_ : plugin_->text("none");
    if (show_pill_) {
      const bool pill_on = known && has_types;
      if (pill_on) lv_obj_remove_flag(pill_, LV_OBJ_FLAG_HIDDEN);
      else lv_obj_add_flag(pill_, LV_OBJ_FLAG_HIDDEN);
      const Font pf = fitting(type_shown, inner_ - ui::px(28), Font::BODY_LARGE, Font::BODY);
      ui::set_font(pill_text_, pf);
      ui::set_text(pill_text_, type_shown);
      const int pw = std::min(inner_, ui::text_width(type_shown, pf) + ui::px(28));
      place(pill_, (width_ - pw) / 2, pill_y_, pw, pill_h_);
      inside(pill_, pill_text_, pw, ui::line_height(pf));
      lv_obj_set_style_bg_color(pill_, fill, 0);
      set_bg_opa(pill_, LV_OPA_COVER);
      ui::set_color(pill_text_, colored ? theme::INK : theme::MUTED);
    }
    if (show_rows_) {
      const int room = inner_ - key_w_;
      ui::set_font(date_val_, fitting(known ? day : "-", room, Font::TITLE, Font::BODY));
      ui::set_text(date_val_, known ? day : "-");
      ui::set_font(type_val_, fitting(type_shown, room, Font::TITLE, Font::BODY));
      ui::set_text(type_val_, known ? type_shown : "-");
      lv_obj_set_style_bg_color(rule_, ui::color(theme::TRACK), 0);
    }
  }

  AfvalStatus *plugin_;
  int width_ = 0, height_ = 0, pad_ = 0, inner_ = 0, gap_ = 0, dia_ = 0, key_w_ = 0, pill_y_ = 0;
  int day_h_ = 0, cap_h_ = 0, pill_h_ = 0, row_h_ = 0;
  bool show_rows_ = true, show_pill_ = true, have_state_ = false, wrong_ = false;
  Color color_paper_ = Color::BROWN, color_organic_ = Color::GREEN, color_rest_ = Color::BLUE;
  char state_text_[64]{}, day_text_[64]{}, types_text_[64]{};
  lv_obj_t *circle_{}, *icon_{}, *day_{}, *cap_{}, *pill_{}, *pill_text_{}, *rule_{};
  lv_obj_t *date_key_{}, *date_val_{}, *type_key_{}, *type_val_{};
};

void AfvalStatus::setup() {
  add_tile("next", [this]() { return new NextTile(this); });
  add_card("afval", [this]() { return new AfvalCard(this); });
}

}  // namespace esphome::afval_status
