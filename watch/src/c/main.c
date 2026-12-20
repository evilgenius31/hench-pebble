// T3 Client for Pebble: thread status, last reply, dictated replies, approvals.
#include <pebble.h>

// --- protocol (matches src/pkjs/index.js) ---
enum {
  CMD_LIST = 1, CMD_DETAIL = 2, CMD_SEND = 3, CMD_APPROVE = 4, CMD_DENY = 5, CMD_STOP = 6,
  CMD_LIST_BEGIN = 10, CMD_ITEM = 11, CMD_LIST_END = 12, CMD_DETAIL_REPLY = 13,
  CMD_RESULT = 14, CMD_ERROR = 15
};
enum { ST_IDLE, ST_WORKING, ST_WAITING, ST_DONE, ST_FAILED, ST_STOPPED };
enum { PEND_NONE, PEND_APPROVAL, PEND_QUESTION, PEND_SIGNIN };

#define MAX_THREADS 20
#define ID_LEN 48
#define TITLE_LEN 64
#define TEXT_LEN 2048
#define MSG_LEN 160

typedef struct {
  char id[ID_LEN];
  char title[TITLE_LEN];
  uint8_t state;
  uint8_t pending;
  int32_t ago;
} Thread;

static Thread s_threads[MAX_THREADS];
static int s_count;
static Thread s_incoming[MAX_THREADS];   // list being received
static int s_incoming_count;
static bool s_loaded;
static char s_message[MSG_LEN] = "Loading...";

// Detail view state.
static Thread s_detail;
static char s_detail_header[TITLE_LEN + 32];
static char s_detail_text[TEXT_LEN];
static bool s_detail_loading;

// --- windows ---
static Window *s_list_window;
static MenuLayer *s_list_menu;
static Window *s_detail_window;
static ScrollLayer *s_scroll;
static TextLayer *s_header_layer;
static TextLayer *s_body_layer;
static TextLayer *s_toast_layer;
static AppTimer *s_toast_timer;
static char s_toast_text[MSG_LEN];
static Window *s_reply_window;
static MenuLayer *s_reply_menu;
static DictationSession *s_dictation;

// Touch: swipe right = back, swipe left = select, tap = open the tapped row, drag = scroll.
typedef enum { TW_LIST, TW_DETAIL, TW_REPLY } TouchWin;
static void touch_attach(Window *window, TouchWin which);

// --- helpers ---
static const char *state_label(uint8_t state, uint8_t pending) {
  switch (state) {
    case ST_WORKING: return "Working...";
    case ST_WAITING:
      return pending == PEND_APPROVAL ? "Needs approval" : pending == PEND_QUESTION ? "Has a question" : "Needs you";
    case ST_DONE: return "Done";
    case ST_FAILED: return "Failed";
    case ST_STOPPED: return "Stopped";
    default: return "Idle";
  }
}

#ifndef PBL_ROUND
static GColor state_color(uint8_t state) {
#ifdef PBL_COLOR
  switch (state) {
    case ST_WORKING: return GColorVividCerulean;
    case ST_WAITING: return GColorChromeYellow;
    case ST_DONE: return GColorMalachite;
    case ST_FAILED: return GColorRed;
    default: return GColorLightGray;
  }
#else
  return GColorWhite;
#endif
}
#endif

static void format_ago(int32_t secs, char *buf, size_t n) {
  if (secs < 60) snprintf(buf, n, "now");
  else if (secs < 3600) snprintf(buf, n, "%dm", (int)(secs / 60));
  else if (secs < 86400) snprintf(buf, n, "%dh", (int)(secs / 3600));
  else snprintf(buf, n, "%dd", (int)(secs / 86400));
}

static void send_cmd(uint8_t cmd, const char *id, const char *text) {
  DictionaryIterator *iter;
  if (app_message_outbox_begin(&iter) != APP_MSG_OK) return;
  dict_write_uint8(iter, MESSAGE_KEY_Cmd, cmd);
  if (id) dict_write_cstring(iter, MESSAGE_KEY_Id, id);
  if (text) dict_write_cstring(iter, MESSAGE_KEY_Text, text);
  app_message_outbox_send();
}

// --- toast (detail window) ---
static void toast_hide(void *data) {
  s_toast_timer = NULL;
  if (s_toast_layer) layer_set_hidden(text_layer_get_layer(s_toast_layer), true);
}

static void toast(const char *text, uint32_t ms) {
  if (!s_toast_layer) return;
  strncpy(s_toast_text, text, sizeof(s_toast_text) - 1);
  text_layer_set_text(s_toast_layer, s_toast_text);
  layer_set_hidden(text_layer_get_layer(s_toast_layer), false);
  if (s_toast_timer) app_timer_cancel(s_toast_timer);
  s_toast_timer = ms ? app_timer_register(ms, toast_hide, NULL) : NULL;
}

// --- detail window ---
static void detail_layout(void) {
  if (!s_detail_window) return;
  Layer *root = window_get_root_layer(s_detail_window);
  GRect b = layer_get_bounds(root);
  int16_t pad = PBL_IF_ROUND_ELSE(18, 4);
  int16_t w = b.size.w - 2 * pad;

  snprintf(s_detail_header, sizeof(s_detail_header), "%s\n%s", s_detail.title,
           s_detail_loading ? "Loading..." : state_label(s_detail.state, s_detail.pending));
  text_layer_set_text(s_header_layer, s_detail_header);
  text_layer_set_text(s_body_layer, s_detail_text);

  int16_t top = PBL_IF_ROUND_ELSE(30, 2);
  layer_set_frame(text_layer_get_layer(s_header_layer), GRect(pad, top, w, 2000));
  GSize hs = text_layer_get_content_size(s_header_layer);
  layer_set_frame(text_layer_get_layer(s_header_layer), GRect(pad, top, w, hs.h + 4));

  int16_t body_y = top + hs.h + 8;
  layer_set_frame(text_layer_get_layer(s_body_layer), GRect(pad, body_y, w, 20000));
  GSize bs = text_layer_get_content_size(s_body_layer);
  layer_set_frame(text_layer_get_layer(s_body_layer), GRect(pad, body_y, w, bs.h + 8));
  scroll_layer_set_content_size(s_scroll, GSize(b.size.w, body_y + bs.h + PBL_IF_ROUND_ELSE(60, 24)));
}

static void reply_window_push(void);

static void detail_select(ClickRecognizerRef rec, void *ctx) {
  if (s_detail_loading) return;
  reply_window_push();
}

static void detail_long_select(ClickRecognizerRef rec, void *ctx) {
  s_detail_loading = true;
  detail_layout();
  send_cmd(CMD_DETAIL, s_detail.id, NULL);
}

static void detail_click_config(void *ctx) {
  window_single_click_subscribe(BUTTON_ID_SELECT, detail_select);
  window_long_click_subscribe(BUTTON_ID_SELECT, 500, detail_long_select, NULL);
}

static void detail_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  GRect b = layer_get_bounds(root);
  s_scroll = scroll_layer_create(b);
  scroll_layer_set_click_config_onto_window(s_scroll, window);
  scroll_layer_set_callbacks(s_scroll, (ScrollLayerCallbacks){ .click_config_provider = detail_click_config });
  scroll_layer_set_shadow_hidden(s_scroll, true);

  s_header_layer = text_layer_create(GRect(0, 0, b.size.w, 40));
  text_layer_set_font(s_header_layer, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD));
  text_layer_set_text_alignment(s_header_layer, PBL_IF_ROUND_ELSE(GTextAlignmentCenter, GTextAlignmentLeft));
  text_layer_set_background_color(s_header_layer, GColorClear);

  s_body_layer = text_layer_create(GRect(0, 40, b.size.w, 2000));
  text_layer_set_font(s_body_layer, fonts_get_system_font(FONT_KEY_GOTHIC_18));
  text_layer_set_text_alignment(s_body_layer, PBL_IF_ROUND_ELSE(GTextAlignmentCenter, GTextAlignmentLeft));
  text_layer_set_background_color(s_body_layer, GColorClear);

  scroll_layer_add_child(s_scroll, text_layer_get_layer(s_header_layer));
  scroll_layer_add_child(s_scroll, text_layer_get_layer(s_body_layer));
  layer_add_child(root, scroll_layer_get_layer(s_scroll));
#ifdef PBL_ROUND
  text_layer_enable_screen_text_flow_and_paging(s_header_layer, 6);
  text_layer_enable_screen_text_flow_and_paging(s_body_layer, 4);
  scroll_layer_set_paging(s_scroll, true);
#endif

  int16_t th = 30;
  s_toast_layer = text_layer_create(GRect(0, b.size.h - th - PBL_IF_ROUND_ELSE(16, 0), b.size.w, th));
  text_layer_set_font(s_toast_layer, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD));
  text_layer_set_text_alignment(s_toast_layer, GTextAlignmentCenter);
  text_layer_set_background_color(s_toast_layer, PBL_IF_COLOR_ELSE(GColorCobaltBlue, GColorBlack));
  text_layer_set_text_color(s_toast_layer, GColorWhite);
  layer_set_hidden(text_layer_get_layer(s_toast_layer), true);
  layer_add_child(root, text_layer_get_layer(s_toast_layer));

  touch_attach(window, TW_DETAIL);
  detail_layout();
}

static void detail_unload(Window *window) {
  if (s_toast_timer) app_timer_cancel(s_toast_timer);
  s_toast_timer = NULL;
  text_layer_destroy(s_toast_layer);
  text_layer_destroy(s_body_layer);
  text_layer_destroy(s_header_layer);
  scroll_layer_destroy(s_scroll);
  s_toast_layer = NULL;
  s_body_layer = s_header_layer = NULL;
  s_scroll = NULL;
}

static void detail_window_push(const Thread *t) {
  s_detail = *t;
  s_detail_loading = true;
  s_detail_text[0] = '\0';
  if (!s_detail_window) {
    s_detail_window = window_create();
    window_set_window_handlers(s_detail_window, (WindowHandlers){ .load = detail_load, .unload = detail_unload });
  }
  window_stack_push(s_detail_window, true);
  send_cmd(CMD_DETAIL, t->id, NULL);
}

// --- reply menu ---
typedef enum { R_APPROVE, R_DENY, R_DICTATE, R_CANNED, R_STOP } ReplyKind;
typedef struct { ReplyKind kind; const char *label; const char *text; } ReplyItem;

static const char *const CANNED[] = {
  "Continue", "Yes", "No", "Looks good, commit and push", "Explain that more simply"
};
#define CANNED_COUNT (int)(sizeof(CANNED) / sizeof(CANNED[0]))
static ReplyItem s_reply_items[CANNED_COUNT + 4];
static int s_reply_count;

static void build_reply_items(void) {
  s_reply_count = 0;
  if (s_detail.pending == PEND_APPROVAL) {
    s_reply_items[s_reply_count++] = (ReplyItem){ R_APPROVE, "Approve", NULL };
    s_reply_items[s_reply_count++] = (ReplyItem){ R_DENY, "Deny", NULL };
  }
#if defined(PBL_MICROPHONE)
  s_reply_items[s_reply_count++] = (ReplyItem){ R_DICTATE, "Dictate reply", NULL };
#endif
  for (int i = 0; i < CANNED_COUNT; i++) {
    s_reply_items[s_reply_count++] = (ReplyItem){ R_CANNED, CANNED[i], CANNED[i] };
  }
  if (s_detail.state == ST_WORKING || s_detail.state == ST_WAITING) {
    s_reply_items[s_reply_count++] = (ReplyItem){ R_STOP, "Stop the agent", NULL };
  }
}

static uint16_t reply_rows(MenuLayer *m, uint16_t section, void *ctx) { return s_reply_count; }

static void reply_draw(GContext *ctx, const Layer *cell, MenuIndex *idx, void *data) {
  menu_cell_basic_draw(ctx, cell, s_reply_items[idx->row].label, NULL, NULL);
}

static int16_t reply_height(MenuLayer *m, MenuIndex *idx, void *ctx) {
  return PBL_IF_ROUND_ELSE(menu_layer_is_index_selected(m, idx) ? 52 : 36, 40);
}

static void send_reply_text(const char *text) {
  toast("Sending...", 0);
  send_cmd(CMD_SEND, s_detail.id, text);
}

static void dictation_done(DictationSession *session, DictationSessionStatus status, char *text, void *ctx) {
  if (status == DictationSessionStatusSuccess && text && text[0]) {
    send_reply_text(text);
  } else if (status != DictationSessionStatusFailureTranscriptionRejected) {
    toast("Dictation failed", 2500);
  }
}

static void reply_select(MenuLayer *m, MenuIndex *idx, void *ctx) {
  ReplyItem item = s_reply_items[idx->row];
  window_stack_remove(s_reply_window, true);
  switch (item.kind) {
    case R_APPROVE: toast("Approving...", 0); send_cmd(CMD_APPROVE, s_detail.id, NULL); break;
    case R_DENY: toast("Denying...", 0); send_cmd(CMD_DENY, s_detail.id, NULL); break;
    case R_STOP: toast("Stopping...", 0); send_cmd(CMD_STOP, s_detail.id, NULL); break;
    case R_CANNED: send_reply_text(item.text); break;
    case R_DICTATE:
#if defined(PBL_MICROPHONE)
      if (!s_dictation) s_dictation = dictation_session_create(512, dictation_done, NULL);
      if (s_dictation) {
        dictation_session_enable_confirmation(s_dictation, true);
        dictation_session_start(s_dictation);
      } else {
        toast("No dictation", 2500);
      }
#endif
      break;
  }
}

static void reply_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  s_reply_menu = menu_layer_create(layer_get_bounds(root));
  menu_layer_set_callbacks(s_reply_menu, NULL, (MenuLayerCallbacks){
    .get_num_rows = reply_rows,
    .draw_row = reply_draw,
    .get_cell_height = reply_height,
    .select_click = reply_select,
  });
  menu_layer_set_highlight_colors(s_reply_menu, PBL_IF_COLOR_ELSE(GColorCobaltBlue, GColorBlack), GColorWhite);
#ifdef PBL_ROUND
  menu_layer_set_center_focused(s_reply_menu, true);
#endif
  menu_layer_set_click_config_onto_window(s_reply_menu, window);
  layer_add_child(root, menu_layer_get_layer(s_reply_menu));
  touch_attach(window, TW_REPLY);
}

static void reply_unload(Window *window) {
  menu_layer_destroy(s_reply_menu);
  s_reply_menu = NULL;
}

static void reply_window_push(void) {
  build_reply_items();
  if (!s_reply_window) {
    s_reply_window = window_create();
    window_set_window_handlers(s_reply_window, (WindowHandlers){ .load = reply_load, .unload = reply_unload });
  }
  window_stack_push(s_reply_window, true);
}

// --- thread list ---
static uint16_t list_rows(MenuLayer *m, uint16_t section, void *ctx) {
  return s_count > 0 ? s_count : 1;
}

static int16_t list_height(MenuLayer *m, MenuIndex *idx, void *ctx) {
  if (s_count == 0) return PBL_IF_ROUND_ELSE(120, 110);
  return PBL_IF_ROUND_ELSE(menu_layer_is_index_selected(m, idx) ? 64 : 44, 46);
}

static void list_draw(GContext *ctx, const Layer *cell, MenuIndex *idx, void *data) {
  GRect b = layer_get_bounds(cell);
  if (s_count == 0) {
    graphics_draw_text(ctx, s_message, fonts_get_system_font(FONT_KEY_GOTHIC_18),
                       grect_inset(b, GEdgeInsets(6, PBL_IF_ROUND_ELSE(24, 8))),
                       GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
    return;
  }
  const Thread *t = &s_threads[idx->row];
  char sub[40], ago[8];
  format_ago(t->ago, ago, sizeof(ago));
  if (t->state == ST_WORKING || t->state == ST_WAITING) {
    snprintf(sub, sizeof(sub), "%s", state_label(t->state, t->pending));
  } else {
    snprintf(sub, sizeof(sub), "%s - %s", state_label(t->state, t->pending), ago);
  }
#ifdef PBL_ROUND
  menu_cell_basic_draw(ctx, cell, t->title, sub, NULL);
#else
  bool selected = menu_cell_layer_is_highlighted(cell);
  graphics_context_set_fill_color(ctx, state_color(t->state));
  graphics_fill_circle(ctx, GPoint(11, 15), 5);
  if (selected) {
    graphics_context_set_stroke_color(ctx, GColorWhite);
    graphics_draw_circle(ctx, GPoint(11, 15), 6);
  }
  graphics_draw_text(ctx, t->title, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
                     GRect(22, 2, b.size.w - 26, 22), GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
  graphics_draw_text(ctx, sub, fonts_get_system_font(FONT_KEY_GOTHIC_14),
                     GRect(22, 24, b.size.w - 26, 18), GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
#endif
}

static void list_select(MenuLayer *m, MenuIndex *idx, void *ctx) {
  if (s_count == 0) {
    snprintf(s_message, sizeof(s_message), "Refreshing...");
    menu_layer_reload_data(s_list_menu);
    send_cmd(CMD_LIST, NULL, NULL);
    return;
  }
  detail_window_push(&s_threads[idx->row]);
}

static void list_long_select(MenuLayer *m, MenuIndex *idx, void *ctx) {
  send_cmd(CMD_LIST, NULL, NULL);
  vibes_short_pulse();
}

static void list_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  s_list_menu = menu_layer_create(layer_get_bounds(root));
  menu_layer_set_callbacks(s_list_menu, NULL, (MenuLayerCallbacks){
    .get_num_rows = list_rows,
    .draw_row = list_draw,
    .get_cell_height = list_height,
    .select_click = list_select,
    .select_long_click = list_long_select,
  });
  menu_layer_set_highlight_colors(s_list_menu, PBL_IF_COLOR_ELSE(GColorCobaltBlue, GColorBlack), GColorWhite);
#ifdef PBL_ROUND
  menu_layer_set_center_focused(s_list_menu, true);
#endif
  menu_layer_set_click_config_onto_window(s_list_menu, window);
  layer_add_child(root, menu_layer_get_layer(s_list_menu));
  touch_attach(window, TW_LIST);
}

static void list_unload(Window *window) {
  menu_layer_destroy(s_list_menu);
  s_list_menu = NULL;
}

// --- touch ---
#define PAN_ROW_STEP 36

static MenuLayer *touch_menu(TouchWin w) { return w == TW_LIST ? s_list_menu : s_reply_menu; }

static void touch_select(TouchWin w) {
  if (w == TW_DETAIL) {
    detail_select(NULL, NULL);
    return;
  }
  MenuLayer *m = touch_menu(w);
  if (!m) return;
  MenuIndex idx = menu_layer_get_selected_index(m);
  if (w == TW_LIST) list_select(m, &idx, NULL);
  else reply_select(m, &idx, NULL);
}

static void touch_back(void) {
  window_stack_pop(true);  // on the thread list this leaves the app, like Back
}

static void touch_tap(TouchWin w, GPoint p) {
  if (w == TW_DETAIL) {
    touch_select(w);
    return;
  }
  MenuLayer *m = touch_menu(w);
  if (!m) return;
  GPoint off = scroll_layer_get_content_offset(menu_layer_get_scroll_layer(m));
  int16_t y = p.y - off.y;
  int16_t top = 0;
  uint16_t n = w == TW_LIST ? list_rows(m, 0, NULL) : reply_rows(m, 0, NULL);
  for (uint16_t r = 0; r < n; r++) {
    MenuIndex i = { 0, r };
    int16_t h = w == TW_LIST ? list_height(m, &i, NULL) : reply_height(m, &i, NULL);
    if (y >= top && y < top + h) {
      menu_layer_set_selected_index(m, i, MenuRowAlignNone, false);
      touch_select(w);
      return;
    }
    top += h;
  }
}

// Dragging a list moves the selection one row per PAN_ROW_STEP pixels.
static int s_pan_steps;
static int16_t s_scroll_base;

static void touch_pan(TouchWin w, const Recognizer *r, RecognizerEvent e) {
  if (w == TW_DETAIL) {
    if (!s_scroll) return;
    if (e == RecognizerEvent_Started) {
      s_scroll_base = scroll_layer_get_content_offset(s_scroll).y;
    } else if (e == RecognizerEvent_Updated) {
      GPoint d = pan_recognizer_get_delta_since_start(r);
      scroll_layer_set_content_offset(s_scroll, GPoint(0, s_scroll_base + d.y), false);
    }
    return;
  }
  MenuLayer *m = touch_menu(w);
  if (!m) return;
  if (e == RecognizerEvent_Started) {
    s_pan_steps = 0;
  } else if (e == RecognizerEvent_Updated) {
    int steps = -pan_recognizer_get_delta_since_start(r).y / PAN_ROW_STEP;
    while (s_pan_steps < steps) { menu_layer_set_selected_next(m, false, MenuRowAlignCenter, true); s_pan_steps++; }
    while (s_pan_steps > steps) { menu_layer_set_selected_next(m, true, MenuRowAlignCenter, true); s_pan_steps--; }
  }
}

static void touch_swipe(TouchWin w, const Recognizer *r, RecognizerEvent e) {
  if (e != RecognizerEvent_Completed) return;
  SwipeDirection d = swipe_recognizer_get_direction(r);
  if (d == SwipeDirection_Right) touch_back();
  else if (d == SwipeDirection_Left) touch_select(w);
}

#define TOUCH_CALLBACKS(NAME, W) \
  static void NAME##_tap(const Recognizer *r, RecognizerEvent e) { \
    if (e == RecognizerEvent_Completed) touch_tap(W, tap_recognizer_get_tap_point(r)); } \
  static void NAME##_pan(const Recognizer *r, RecognizerEvent e) { touch_pan(W, r, e); } \
  static void NAME##_swipe(const Recognizer *r, RecognizerEvent e) { touch_swipe(W, r, e); }
TOUCH_CALLBACKS(list, TW_LIST)
TOUCH_CALLBACKS(detail, TW_DETAIL)
TOUCH_CALLBACKS(reply, TW_REPLY)

static void touch_attach(Window *window, TouchWin which) {
  static const RecognizerEventCb taps[] = { list_tap, detail_tap, reply_tap };
  static const RecognizerEventCb pans[] = { list_pan, detail_pan, reply_pan };
  static const RecognizerEventCb swipes[] = { list_swipe, detail_swipe, reply_swipe };
  // Our own recognizers replace the system touch bridge on these windows.
  window_set_touch_bridge_disabled(window, true);
  window_attach_recognizer(window, tap_recognizer_create(taps[which], NULL));
  window_attach_recognizer(window, pan_recognizer_create(pans[which], NULL, PanAxis_Vertical));
  window_attach_recognizer(window, swipe_recognizer_create(swipes[which], NULL,
                                                           SwipeDirection_Left | SwipeDirection_Right));
}

// --- incoming messages ---
static void copy_str(DictionaryIterator *it, uint32_t key, char *dst, size_t n) {
  Tuple *t = dict_find(it, key);
  if (!t || t->type != TUPLE_CSTRING) { dst[0] = '\0'; return; }
  strncpy(dst, t->value->cstring, n - 1);
  dst[n - 1] = '\0';
}

static int32_t get_int(DictionaryIterator *it, uint32_t key, int32_t dflt) {
  Tuple *t = dict_find(it, key);
  return t ? t->value->int32 : dflt;
}

static void on_list_end(int vibe) {
  // Keep the selection on the same thread across refreshes.
  char selected_id[ID_LEN] = "";
  if (s_list_menu && s_count > 0) {
    MenuIndex sel = menu_layer_get_selected_index(s_list_menu);
    if (sel.row < s_count) strncpy(selected_id, s_threads[sel.row].id, ID_LEN - 1);
  }
  memcpy(s_threads, s_incoming, sizeof(Thread) * s_incoming_count);
  s_count = s_incoming_count;
  s_loaded = true;
  if (s_count == 0) snprintf(s_message, sizeof(s_message), "No threads yet.");
  if (s_list_menu) {
    menu_layer_reload_data(s_list_menu);
    for (int i = 0; i < s_count && selected_id[0]; i++) {
      if (strcmp(s_threads[i].id, selected_id) == 0) {
        menu_layer_set_selected_index(s_list_menu, (MenuIndex){ 0, i }, MenuRowAlignCenter, false);
        break;
      }
    }
  }
  // Keep the open detail's state line current.
  for (int i = 0; i < s_count; i++) {
    if (strcmp(s_threads[i].id, s_detail.id) == 0) {
      s_detail.state = s_threads[i].state;
      s_detail.pending = s_threads[i].pending;
      if (s_detail_window && window_stack_contains_window(s_detail_window) && !s_detail_loading) detail_layout();
    }
  }
  if (vibe == 2) vibes_double_pulse();
  else if (vibe == 1) vibes_short_pulse();
}

static void inbox_received(DictionaryIterator *it, void *ctx) {
  int cmd = get_int(it, MESSAGE_KEY_Cmd, 0);
  switch (cmd) {
    case CMD_LIST_BEGIN:
      s_incoming_count = 0;
      break;
    case CMD_ITEM: {
      int i = get_int(it, MESSAGE_KEY_Index, -1);
      if (i < 0 || i >= MAX_THREADS) break;
      Thread *t = &s_incoming[i];
      copy_str(it, MESSAGE_KEY_Id, t->id, ID_LEN);
      copy_str(it, MESSAGE_KEY_Title, t->title, TITLE_LEN);
      t->state = get_int(it, MESSAGE_KEY_State, 0);
      t->pending = get_int(it, MESSAGE_KEY_Pending, 0);
      t->ago = get_int(it, MESSAGE_KEY_Ago, 0);
      if (i + 1 > s_incoming_count) s_incoming_count = i + 1;
      break;
    }
    case CMD_LIST_END:
      on_list_end(get_int(it, MESSAGE_KEY_Vibe, 0));
      break;
    case CMD_DETAIL_REPLY: {
      char id[ID_LEN];
      copy_str(it, MESSAGE_KEY_Id, id, ID_LEN);
      if (strcmp(id, s_detail.id) != 0) break;
      copy_str(it, MESSAGE_KEY_Title, s_detail.title, TITLE_LEN);
      copy_str(it, MESSAGE_KEY_Text, s_detail_text, TEXT_LEN);
      s_detail.state = get_int(it, MESSAGE_KEY_State, s_detail.state);
      s_detail.pending = get_int(it, MESSAGE_KEY_Pending, s_detail.pending);
      s_detail_loading = false;
      detail_layout();
      break;
    }
    case CMD_RESULT: {
      char text[MSG_LEN];
      copy_str(it, MESSAGE_KEY_Text, text, sizeof(text));
      bool ok = get_int(it, MESSAGE_KEY_State, 0) != 0;
      if (s_detail_window && window_stack_contains_window(s_detail_window)) {
        toast(text, ok ? 2000 : 4000);
      } else {
        snprintf(s_message, sizeof(s_message), "%s", text);
        if (s_count == 0 && s_list_menu) menu_layer_reload_data(s_list_menu);
      }
      if (ok) vibes_short_pulse();
      break;
    }
    case CMD_ERROR: {
      copy_str(it, MESSAGE_KEY_Text, s_message, sizeof(s_message));
      if (s_detail_window && window_stack_contains_window(s_detail_window)) {
        if (s_detail_loading) {
          s_detail_loading = false;
          snprintf(s_detail_text, sizeof(s_detail_text), "%s", s_message);
          detail_layout();
        } else {
          toast(s_message, 4000);
        }
      }
      if (s_count == 0 && s_list_menu) menu_layer_reload_data(s_list_menu);
      break;
    }
  }
}

static void init(void) {
  app_message_register_inbox_received(inbox_received);
  app_message_open(4096, 1024);

  s_list_window = window_create();
  window_set_window_handlers(s_list_window, (WindowHandlers){ .load = list_load, .unload = list_unload });
  window_stack_push(s_list_window, true);
}

static void deinit(void) {
  if (s_dictation) dictation_session_destroy(s_dictation);
  if (s_reply_window) window_destroy(s_reply_window);
  if (s_detail_window) window_destroy(s_detail_window);
  window_destroy(s_list_window);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
