// Hench, powered by T3: thread status, last reply, dictated replies, approvals.
#include <pebble.h>

// --- protocol (matches src/pkjs/index.js) ---
enum {
  CMD_LIST = 1, CMD_DETAIL = 2, CMD_SEND = 3, CMD_APPROVE = 4, CMD_DENY = 5, CMD_STOP = 6,
  CMD_PROJECTS = 7, CMD_NEW_CHAT = 8,
  CMD_LIST_BEGIN = 10, CMD_ITEM = 11, CMD_LIST_END = 12, CMD_DETAIL_REPLY = 13,
  CMD_RESULT = 14, CMD_ERROR = 15,
  CMD_PROJ_BEGIN = 16, CMD_PROJ = 17, CMD_PROJ_END = 18, CMD_CREATED = 19,
  CMD_PREFS = 20   // State = 1 for larger text
};
enum { ST_IDLE, ST_WORKING, ST_WAITING, ST_DONE, ST_FAILED, ST_STOPPED };
enum { PEND_NONE, PEND_APPROVAL, PEND_QUESTION, PEND_SIGNIN };

// Touch: only the Pebble Time 2 and Round 2 have a touchscreen.
#if defined(PBL_PLATFORM_EMERY) || defined(PBL_PLATFORM_GABBRO)
#define HAS_TOUCH 1
#else
#define HAS_TOUCH 0
#endif
// Button-only watches with a microphone get a "New chat" row at the top of the list.
#if !HAS_TOUCH && defined(PBL_MICROPHONE)
#define NEW_CHAT_ROW 1
#else
#define NEW_CHAT_ROW 0
#endif

// Aplite (original Pebble, Steel) has 24 KB for the app: smaller lists and replies.
// The phone side sends no more than these (see src/pkjs/index.js).
#ifdef PBL_PLATFORM_APLITE
#define MAX_THREADS 10
#define TEXT_LEN 1024
#define MAX_PROJECTS 8
#define INBOX_SIZE 1280
#define OUTBOX_SIZE 384   // no dictation: only short canned replies go out
#else
#define MAX_THREADS 20
#define TEXT_LEN 2048
#define MAX_PROJECTS 12
#define INBOX_SIZE 4096
#define OUTBOX_SIZE 1024
#endif
#define ID_LEN 48
#define TITLE_LEN 64
#define MSG_LEN 160
#define PROJ_TITLE_LEN 32

typedef struct {
  char id[ID_LEN];
  char title[TITLE_LEN];
  uint8_t state;
  uint8_t pending;
  int32_t updated;   // epoch seconds of the last change
} Thread;

static Thread s_threads[MAX_THREADS];
static int s_count;
static Thread s_incoming[MAX_THREADS];   // list being received
static int s_incoming_count;
static bool s_loaded;
static char s_message[MSG_LEN] = "Loading...";
static bool s_heard;           // any message from the phone since launch
static bool s_big;             // larger text, set on the settings page
#define PERSIST_BIG 1
#define F_TITLE fonts_get_system_font(s_big ? FONT_KEY_GOTHIC_24_BOLD : FONT_KEY_GOTHIC_18_BOLD)
#define F_BODY fonts_get_system_font(s_big ? FONT_KEY_GOTHIC_24 : FONT_KEY_GOTHIC_18)
#define F_SUB fonts_get_system_font(s_big ? FONT_KEY_GOTHIC_18 : FONT_KEY_GOTHIC_14)
#define MSG_NO_PHONE "Can't reach your phone.\n\nKeep it nearby, with Bluetooth on and the Pebble app running."
#define MSG_WAITING "Waiting for your phone...\n\nMake sure Bluetooth is on and the Pebble app is running."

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
#if defined(PBL_MICROPHONE)
static bool s_dictating_new;   // the dictation is a new chat's first message, not a reply
#endif

// New chat: pick a project (if there are several), dictate, and the thread opens.
typedef struct { char id[ID_LEN]; char title[PROJ_TITLE_LEN]; } Project;
static Project s_projects[MAX_PROJECTS];
static int s_project_count;
static int s_new_project;
typedef enum { NEW_LOADING, NEW_PICK, NEW_STARTING, NEW_MESSAGE } NewState;
static NewState s_new_state;
static char s_new_msg[MSG_LEN];
static Window *s_new_window;
static MenuLayer *s_new_menu;

// Touch: the system lists scroll, tap and swipe right = back; we add swipe left = select.
typedef enum { TW_LIST, TW_DETAIL, TW_REPLY, TW_NEW } TouchWin;
#if HAS_TOUCH
static void touch_attach(Window *window, TouchWin which);
#else
#define touch_attach(window, which)
#endif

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

#ifdef PBL_COLOR
static GColor state_color(uint8_t state) {
  switch (state) {
    case ST_WORKING: return GColorVividCerulean;
    case ST_WAITING: return GColorChromeYellow;
    case ST_DONE: return GColorMalachite;
    case ST_FAILED: return GColorRed;
    default: return GColorLightGray;
  }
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

  int16_t top = PBL_IF_ROUND_ELSE(40, 2);
  // On round the title sits where the circle is ~190 px wide, without text flow (which splits words).
  int16_t hpad = PBL_IF_ROUND_ELSE(36, pad);
  int16_t hw = b.size.w - 2 * hpad;
  layer_set_frame(text_layer_get_layer(s_header_layer), GRect(hpad, top, hw, 2000));
  GSize hs = text_layer_get_content_size(s_header_layer);
  layer_set_frame(text_layer_get_layer(s_header_layer), GRect(hpad, top, hw, hs.h + 4));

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
  text_layer_set_font(s_header_layer, F_TITLE);
  text_layer_set_text_alignment(s_header_layer, PBL_IF_ROUND_ELSE(GTextAlignmentCenter, GTextAlignmentLeft));
  text_layer_set_background_color(s_header_layer, GColorClear);

  s_body_layer = text_layer_create(GRect(0, 40, b.size.w, 2000));
  text_layer_set_font(s_body_layer, F_BODY);
  text_layer_set_text_alignment(s_body_layer, PBL_IF_ROUND_ELSE(GTextAlignmentCenter, GTextAlignmentLeft));
  text_layer_set_background_color(s_body_layer, GColorClear);

  scroll_layer_add_child(s_scroll, text_layer_get_layer(s_header_layer));
  scroll_layer_add_child(s_scroll, text_layer_get_layer(s_body_layer));
  layer_add_child(root, scroll_layer_get_layer(s_scroll));
#ifdef PBL_ROUND
  text_layer_enable_screen_text_flow_and_paging(s_body_layer, 10);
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

#if defined(PBL_MICROPHONE)
static void new_dictation_done(DictationSessionStatus status, char *text);

static void dictation_done(DictationSession *session, DictationSessionStatus status, char *text, void *ctx) {
  if (s_dictating_new) {
    s_dictating_new = false;
    new_dictation_done(status, text);
    return;
  }
  if (status == DictationSessionStatusSuccess && text && text[0]) {
    send_reply_text(text);
  } else if (status != DictationSessionStatusFailureTranscriptionRejected) {
    toast("Dictation failed", 2500);
  }
}
#endif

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

// --- new chat ---
static bool new_open(void) {
  return s_new_window && window_stack_contains_window(s_new_window);
}

static void new_show(NewState state, const char *msg) {
  s_new_state = state;
  if (msg) snprintf(s_new_msg, sizeof(s_new_msg), "%s", msg);
  if (s_new_menu) {
    menu_layer_reload_data(s_new_menu);
    menu_layer_set_selected_index(s_new_menu, (MenuIndex){ 0, 0 }, MenuRowAlignTop, false);
  }
}

static void new_dictate(int project) {
  s_new_project = project;
#if defined(PBL_MICROPHONE)
  if (!s_dictation) s_dictation = dictation_session_create(512, dictation_done, NULL);
  if (s_dictation) {
    s_dictating_new = true;
    dictation_session_enable_confirmation(s_dictation, true);
    dictation_session_start(s_dictation);
    return;
  }
#endif
  new_show(NEW_MESSAGE, "Dictation isn't available on this watch.");
}

#if defined(PBL_MICROPHONE)
static void new_dictation_done(DictationSessionStatus status, char *text) {
  if (!new_open()) return;
  if (status == DictationSessionStatusSuccess && text && text[0]) {
    new_show(NEW_STARTING, "Starting chat...");
    send_cmd(CMD_NEW_CHAT, s_projects[s_new_project].id, text);
  } else if (s_project_count == 1) {
    window_stack_remove(s_new_window, true);   // nothing else to pick: back to the list
  } else if (status != DictationSessionStatusFailureTranscriptionRejected) {
    new_show(NEW_PICK, NULL);
  }
}
#endif

static bool new_picking(void) { return s_new_state == NEW_PICK && s_project_count > 0; }

static uint16_t new_rows(MenuLayer *m, uint16_t section, void *ctx) {
  return new_picking() ? s_project_count : 1;
}

static int16_t new_height(MenuLayer *m, MenuIndex *idx, void *ctx) {
  if (!new_picking()) return PBL_IF_ROUND_ELSE(120, 110);
  return PBL_IF_ROUND_ELSE(menu_layer_is_index_selected(m, idx) ? 52 : 36, 40);
}

static int16_t new_header_height(MenuLayer *m, uint16_t section, void *ctx) {
  return new_picking() ? PBL_IF_ROUND_ELSE(40, MENU_CELL_BASIC_HEADER_HEIGHT + 4) : 0;
}

static void new_draw_header(GContext *ctx, const Layer *cell, uint16_t section, void *data) {
  GRect b = layer_get_bounds(cell);
  graphics_context_set_text_color(ctx, GColorBlack);
  graphics_draw_text(ctx, "New chat in", fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                     GRect(4, PBL_IF_ROUND_ELSE(18, 0), b.size.w - 8, 18), GTextOverflowModeTrailingEllipsis,
                     PBL_IF_ROUND_ELSE(GTextAlignmentCenter, GTextAlignmentLeft), NULL);
}

static void new_draw(GContext *ctx, const Layer *cell, MenuIndex *idx, void *data) {
  if (new_picking()) {
    menu_cell_basic_draw(ctx, cell, s_projects[idx->row].title, NULL, NULL);
    return;
  }
  GRect b = layer_get_bounds(cell);
  const char *msg = s_new_state == NEW_LOADING ? "New chat\n\nLoading projects..." : s_new_msg;
  graphics_draw_text(ctx, msg, F_BODY,
                     grect_inset(b, GEdgeInsets(6, PBL_IF_ROUND_ELSE(24, 8))),
                     GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
}

static void new_select(MenuLayer *m, MenuIndex *idx, void *ctx) {
  if (new_picking()) {
    new_dictate(idx->row);
  } else if (s_new_state == NEW_MESSAGE) {
    new_show(NEW_LOADING, NULL);   // try again
    send_cmd(CMD_PROJECTS, NULL, NULL);
  }
}

static void new_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  s_new_menu = menu_layer_create(layer_get_bounds(root));
  menu_layer_set_callbacks(s_new_menu, NULL, (MenuLayerCallbacks){
    .get_num_rows = new_rows,
    .draw_row = new_draw,
    .get_cell_height = new_height,
    .get_header_height = new_header_height,
    .draw_header = new_draw_header,
    .select_click = new_select,
  });
  menu_layer_set_highlight_colors(s_new_menu, PBL_IF_COLOR_ELSE(GColorCobaltBlue, GColorBlack), GColorWhite);
#ifdef PBL_ROUND
  menu_layer_set_center_focused(s_new_menu, true);
#endif
  menu_layer_set_click_config_onto_window(s_new_menu, window);
  layer_add_child(root, menu_layer_get_layer(s_new_menu));
  touch_attach(window, TW_NEW);
}

static void new_unload(Window *window) {
  menu_layer_destroy(s_new_menu);
  s_new_menu = NULL;
}

static void new_window_push(void) {
  if (new_open()) return;
  s_new_state = NEW_LOADING;
  s_project_count = 0;
  if (!s_new_window) {
    s_new_window = window_create();
    window_set_window_handlers(s_new_window, (WindowHandlers){ .load = new_load, .unload = new_unload });
  }
  window_stack_push(s_new_window, true);
  send_cmd(CMD_PROJECTS, NULL, NULL);
}

// --- thread list ---
// 1 when the list starts with a "New chat" row (button-only watches with a microphone).
static int new_row(void) { return NEW_CHAT_ROW && s_count > 0 ? 1 : 0; }

static uint16_t list_rows(MenuLayer *m, uint16_t section, void *ctx) {
  return s_count > 0 ? s_count + new_row() : 1;
}

static int16_t list_height(MenuLayer *m, MenuIndex *idx, void *ctx) {
  if (new_row() && idx->row == 0) return PBL_IF_ROUND_ELSE(menu_layer_is_index_selected(m, idx) ? 44 : 34, s_big ? 36 : 30);
  if (s_count == 0) return PBL_IF_ROUND_ELSE(s_big ? 160 : 120, s_big ? 150 : 110);
  return PBL_IF_ROUND_ELSE(menu_layer_is_index_selected(m, idx) ? 64 : 44, s_big ? 60 : 46);
}

// A small "+" tab peeking in from the right edge: the new-chat panel you pull in with a swipe left.
static Layer *s_tab_layer;
#define TAB_ROOM (HAS_TOUCH ? 40 : 26)   // text width the tab (or the right margin) takes

#if HAS_TOUCH
static void tab_update(Layer *layer, GContext *ctx) {
  GRect b = layer_get_bounds(layer);
  graphics_context_set_fill_color(ctx, PBL_IF_COLOR_ELSE(GColorDarkGray, GColorBlack));
  graphics_fill_rect(ctx, GRect(0, 0, b.size.w + 8, b.size.h), 7, GCornersLeft);
  graphics_context_set_stroke_color(ctx, GColorWhite);
  graphics_context_set_stroke_width(ctx, 2);
  int16_t cx = b.size.w / 2 + 1, cy = b.size.h / 2;
  graphics_draw_line(ctx, GPoint(cx - 4, cy), GPoint(cx + 4, cy));
  graphics_draw_line(ctx, GPoint(cx, cy - 4), GPoint(cx, cy + 4));
}
#endif

static void tab_refresh(void) {
  if (s_tab_layer) layer_set_hidden(s_tab_layer, s_count == 0);
}

// The status mark left of a title. Color watches: a colored dot. Black and white: a filled
// dot when the thread needs you, a ring while it works, nothing otherwise (the text says it).
static void draw_status_mark(GContext *ctx, GPoint c, uint8_t state, bool selected) {
#ifdef PBL_COLOR
  graphics_context_set_fill_color(ctx, state_color(state));
  graphics_fill_circle(ctx, c, 5);
  if (selected) {
    graphics_context_set_stroke_color(ctx, GColorWhite);
    graphics_draw_circle(ctx, c, 6);
  }
#else
  GColor fg = selected ? GColorWhite : GColorBlack;
  if (state == ST_WAITING) {
    graphics_context_set_fill_color(ctx, fg);
    graphics_fill_circle(ctx, c, 5);
  } else if (state == ST_WORKING) {
    graphics_context_set_stroke_color(ctx, fg);
    graphics_context_set_stroke_width(ctx, 1);
    graphics_draw_circle(ctx, c, 5);
    graphics_draw_circle(ctx, c, 4);
  }
#endif
}

static void list_draw(GContext *ctx, const Layer *cell, MenuIndex *idx, void *data) {
  GRect b = layer_get_bounds(cell);
  if (s_count == 0) {
    graphics_draw_text(ctx, s_message, F_BODY,
                       grect_inset(b, GEdgeInsets(6, PBL_IF_ROUND_ELSE(24, 8))),
                       GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
    return;
  }
  if (new_row() && idx->row == 0) {
    graphics_draw_text(ctx, "+ New chat", F_TITLE,
                       GRect(PBL_IF_ROUND_ELSE(0, 8), (b.size.h - (s_big ? 30 : 22)) / 2 - 3, b.size.w - PBL_IF_ROUND_ELSE(0, 16), 30),
                       GTextOverflowModeTrailingEllipsis, PBL_IF_ROUND_ELSE(GTextAlignmentCenter, GTextAlignmentLeft), NULL);
    return;
  }
  const Thread *t = &s_threads[idx->row - new_row()];
  char sub[40], ago[8];
  format_ago(t->updated > 0 ? (int32_t)time(NULL) - t->updated : 0, ago, sizeof(ago));
  if (t->state == ST_WORKING || t->state == ST_WAITING) {
    snprintf(sub, sizeof(sub), "%s", state_label(t->state, t->pending));
  } else {
    snprintf(sub, sizeof(sub), "%s - %s", state_label(t->state, t->pending), ago);
  }
#ifdef PBL_ROUND
  // Centered rows that fit the circle, with the status dot just left of the title.
  // Only the focused row has room for the status line.
  bool selected = menu_cell_layer_is_highlighted(cell);
  GFont tf = fonts_get_system_font(selected || s_big ? FONT_KEY_GOTHIC_24_BOLD : FONT_KEY_GOTHIC_18_BOLD);
  int16_t dot = 10, gap = 6, inset = 26;
  int16_t maxw = b.size.w - 2 * inset - dot - gap;
  int16_t lh = (selected || s_big) ? 30 : 22;
  GSize ts = graphics_text_layout_get_content_size(t->title, tf, GRect(0, 0, maxw, lh),
                                                   GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft);
  int16_t tw = ts.w < maxw ? ts.w : maxw;
  int16_t x0 = (b.size.w - (dot + gap + tw)) / 2;
  int16_t ty = selected ? 4 : (b.size.h - lh) / 2 - 2;
  GPoint c = GPoint(x0 + dot / 2, ty + lh / 2 + 3);
  draw_status_mark(ctx, c, t->state, selected);
  graphics_draw_text(ctx, t->title, tf, GRect(x0 + dot + gap, ty, tw + 2, lh),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
  if (selected) {
    graphics_draw_text(ctx, sub, fonts_get_system_font(FONT_KEY_GOTHIC_18), GRect(inset, ty + lh, b.size.w - 2 * inset, 22),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  }
#else
  bool selected = menu_cell_layer_is_highlighted(cell);
  int16_t cy = s_big ? 19 : 15;
  draw_status_mark(ctx, GPoint(11, cy), t->state, selected);
  graphics_draw_text(ctx, t->title, F_TITLE,
                     GRect(22, 2, b.size.w - TAB_ROOM, s_big ? 30 : 22), GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
  graphics_draw_text(ctx, sub, F_SUB,
                     GRect(22, s_big ? 32 : 24, b.size.w - TAB_ROOM, s_big ? 24 : 18), GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft, NULL);
#endif
}

static void list_select(MenuLayer *m, MenuIndex *idx, void *ctx) {
  if (s_count == 0) {
    snprintf(s_message, sizeof(s_message), "Refreshing...");
    menu_layer_reload_data(s_list_menu);
    send_cmd(CMD_LIST, NULL, NULL);
    return;
  }
  if (new_row() && idx->row == 0) {
    new_window_push();
    return;
  }
  detail_window_push(&s_threads[idx->row - new_row()]);
}

static void list_long_select(MenuLayer *m, MenuIndex *idx, void *ctx) {
#if defined(PBL_MICROPHONE)
  new_window_push();   // a new chat starts with a dictated message
#endif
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
#if HAS_TOUCH
  GRect rb = layer_get_bounds(root);
  int16_t tw = 15, th = 44;
  s_tab_layer = layer_create(GRect(rb.size.w - tw, (rb.size.h - th) / 2, tw, th));
  layer_set_update_proc(s_tab_layer, tab_update);
  layer_add_child(root, s_tab_layer);
  tab_refresh();
#endif
  touch_attach(window, TW_LIST);
}

static void list_unload(Window *window) {
  if (s_tab_layer) layer_destroy(s_tab_layer);
  s_tab_layer = NULL;
  menu_layer_destroy(s_list_menu);
  s_list_menu = NULL;
}

#if HAS_TOUCH
// --- touch ---
// The app opts in to touch navigation (init). The system's MenuLayer and ScrollLayer then handle
// scrolling (with fling), tapping a row, and swipe right = back on their own. We add only what
// they leave out: swipe left = new chat on the thread list and select everywhere else, and
// tap = reply on the thread screen (a ScrollLayer ignores taps). Ours run alongside the system's recognizers, never instead.

static void touch_select(TouchWin w) {
  if (w == TW_DETAIL) {
    detail_select(NULL, NULL);
    return;
  }
  if (w == TW_LIST) {
    new_window_push();
    return;
  }
  MenuLayer *m = w == TW_NEW ? s_new_menu : s_reply_menu;
  if (!m) return;
  MenuIndex idx = menu_layer_get_selected_index(m);
  if (w == TW_NEW) new_select(m, &idx, NULL);
  else reply_select(m, &idx, NULL);
}

static bool touch_alongside(const Recognizer *r, const Recognizer *other) { return true; }

#define TOUCH_CALLBACKS(NAME, W) \
  static void NAME##_swipe(const Recognizer *r, RecognizerEvent e) { \
    if (e == RecognizerEvent_Completed && swipe_recognizer_get_direction(r) == SwipeDirection_Left) \
      touch_select(W); }
TOUCH_CALLBACKS(list, TW_LIST)
TOUCH_CALLBACKS(detail, TW_DETAIL)
TOUCH_CALLBACKS(reply, TW_REPLY)
TOUCH_CALLBACKS(newchat, TW_NEW)

static void detail_tap(const Recognizer *r, RecognizerEvent e) {
  if (e == RecognizerEvent_Completed) touch_select(TW_DETAIL);
}

static void touch_attach(Window *window, TouchWin which) {
  static const RecognizerEventCb swipes[] = { list_swipe, detail_swipe, reply_swipe, newchat_swipe };
  Recognizer *swipe = swipe_recognizer_create(swipes[which], NULL, SwipeDirection_Left);
  recognizer_set_simultaneous_with(swipe, touch_alongside);
  window_attach_recognizer(window, swipe);
  if (which == TW_DETAIL) {
    Recognizer *tap = tap_recognizer_create(detail_tap, NULL);
    recognizer_set_simultaneous_with(tap, touch_alongside);
    window_attach_recognizer(window, tap);
  }
}
#endif

// --- periodic refresh ---
static bool detail_open(void) {
  return s_detail_window && window_stack_contains_window(s_detail_window);
}

// While a thread is working, reload its reply every 10 s so new output shows up.
static void detail_refresh_tick(void *data) {
  app_timer_register(10000, detail_refresh_tick, NULL);
  if (detail_open() && !s_detail_loading && s_detail.state == ST_WORKING) {
    send_cmd(CMD_DETAIL, s_detail.id, NULL);
  }
}

// Redraw the "5m ago" times once a minute.
static void minute_tick(struct tm *t, TimeUnits changed) {
  if (s_list_menu && s_count > 0) layer_mark_dirty(menu_layer_get_layer(s_list_menu));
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
    int row = sel.row - new_row();
    if (row >= 0 && row < s_count) strncpy(selected_id, s_threads[row].id, ID_LEN - 1);
  }
  bool first = s_count == 0;
  memcpy(s_threads, s_incoming, sizeof(Thread) * s_incoming_count);
  s_count = s_incoming_count;
  tab_refresh();
  s_loaded = true;
  if (s_count == 0) snprintf(s_message, sizeof(s_message), "No threads yet.");
  if (s_list_menu) {
    menu_layer_reload_data(s_list_menu);
    // Start on the first thread, not the "New chat" row.
    if (first && new_row()) menu_layer_set_selected_index(s_list_menu, (MenuIndex){ 0, 1 }, MenuRowAlignCenter, false);
    for (int i = 0; i < s_count && selected_id[0]; i++) {
      if (strcmp(s_threads[i].id, selected_id) == 0) {
        menu_layer_set_selected_index(s_list_menu, (MenuIndex){ 0, i + new_row() }, MenuRowAlignCenter, false);
        break;
      }
    }
  }
  // Keep the open thread current: reload its reply when its state or last change moves.
  for (int i = 0; i < s_count; i++) {
    if (strcmp(s_threads[i].id, s_detail.id) == 0) {
      bool changed = s_detail.state != s_threads[i].state || s_detail.pending != s_threads[i].pending ||
                     s_detail.updated != s_threads[i].updated;
      s_detail.state = s_threads[i].state;
      s_detail.pending = s_threads[i].pending;
      s_detail.updated = s_threads[i].updated;
      if (detail_open() && !s_detail_loading) {
        detail_layout();
        if (changed) send_cmd(CMD_DETAIL, s_detail.id, NULL);
      }
    }
  }
  if (vibe == 2) vibes_double_pulse();
  else if (vibe == 1) vibes_short_pulse();
}

// --- phone connection ---
static void show_list_message(const char *msg) {
  snprintf(s_message, sizeof(s_message), "%s", msg);
  s_count = 0;
  tab_refresh();
  if (s_list_menu) menu_layer_reload_data(s_list_menu);
}

static void phone_connection(bool connected) {
  if (connected) {
    show_list_message("Loading...");
    send_cmd(CMD_LIST, NULL, NULL);
    return;
  }
  show_list_message(MSG_NO_PHONE);
  if (s_detail_window && window_stack_contains_window(s_detail_window)) toast("Phone disconnected", 4000);
}

static void phone_wait_timeout(void *data) {
  if (s_heard || s_count > 0) return;
  show_list_message(connection_service_peek_pebble_app_connection() ? MSG_WAITING : MSG_NO_PHONE);
}

static void apply_prefs(bool big) {
  if (big == s_big) return;
  s_big = big;
  persist_write_bool(PERSIST_BIG, big);
  if (s_list_menu) menu_layer_reload_data(s_list_menu);
  if (s_new_menu) menu_layer_reload_data(s_new_menu);
  if (s_detail_window && window_stack_contains_window(s_detail_window)) {
    text_layer_set_font(s_header_layer, F_TITLE);
    text_layer_set_font(s_body_layer, F_BODY);
    detail_layout();
  }
}

static void inbox_received(DictionaryIterator *it, void *ctx) {
  int cmd = get_int(it, MESSAGE_KEY_Cmd, 0);
  s_heard = true;
  switch (cmd) {
    case CMD_PREFS:
      apply_prefs(get_int(it, MESSAGE_KEY_State, 0) == 1);
      break;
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
      t->updated = get_int(it, MESSAGE_KEY_Ago, 0);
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
    case CMD_PROJ_BEGIN:
      s_project_count = 0;
      break;
    case CMD_PROJ: {
      int i = get_int(it, MESSAGE_KEY_Index, -1);
      if (i < 0 || i >= MAX_PROJECTS) break;
      copy_str(it, MESSAGE_KEY_Id, s_projects[i].id, ID_LEN);
      copy_str(it, MESSAGE_KEY_Title, s_projects[i].title, PROJ_TITLE_LEN);
      if (i + 1 > s_project_count) s_project_count = i + 1;
      break;
    }
    case CMD_PROJ_END:
      if (!new_open() || s_new_state != NEW_LOADING) break;
      if (s_project_count == 0) {
        new_show(NEW_MESSAGE, "No projects to start a chat in. Start one in T3 Code first.");
      } else {
        new_show(NEW_PICK, NULL);
        if (s_project_count == 1) new_dictate(0);
      }
      break;
    case CMD_CREATED: {
      Thread t = { .state = ST_WORKING, .updated = (int32_t)time(NULL) };
      copy_str(it, MESSAGE_KEY_Id, t.id, ID_LEN);
      copy_str(it, MESSAGE_KEY_Title, t.title, TITLE_LEN);
      if (new_open()) window_stack_remove(s_new_window, false);
      detail_window_push(&t);
      vibes_short_pulse();
      break;
    }
    case CMD_RESULT: {
      char text[MSG_LEN];
      copy_str(it, MESSAGE_KEY_Text, text, sizeof(text));
      bool ok = get_int(it, MESSAGE_KEY_State, 0) != 0;
      if (new_open() && !ok) {
        new_show(NEW_MESSAGE, text);
        break;
      }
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
      if (new_open() && s_new_state != NEW_PICK) new_show(NEW_MESSAGE, s_message);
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
  app_message_open(INBOX_SIZE, OUTBOX_SIZE);
#if HAS_TOUCH
  // Without this the firmware delivers no touch to third-party apps at all.
  app_touch_navigation_enable(true);
#endif
  s_big = persist_exists(PERSIST_BIG) && persist_read_bool(PERSIST_BIG);
  connection_service_subscribe((ConnectionHandlers){ .pebble_app_connection_handler = phone_connection });
  if (!connection_service_peek_pebble_app_connection()) snprintf(s_message, sizeof(s_message), MSG_NO_PHONE);
  app_timer_register(8000, phone_wait_timeout, NULL);
  tick_timer_service_subscribe(MINUTE_UNIT, minute_tick);
  app_timer_register(10000, detail_refresh_tick, NULL);

  s_list_window = window_create();
  window_set_window_handlers(s_list_window, (WindowHandlers){ .load = list_load, .unload = list_unload });
  window_stack_push(s_list_window, true);
}

static void deinit(void) {
  if (s_dictation) dictation_session_destroy(s_dictation);
  if (s_reply_window) window_destroy(s_reply_window);
  if (s_new_window) window_destroy(s_new_window);
  if (s_detail_window) window_destroy(s_detail_window);
  window_destroy(s_list_window);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
