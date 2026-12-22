/* SPDX-License-Identifier: Apache-2.0
 *
 * Home screen: the app bar and the launch pad of com.webos.app.home, as the
 * webOS OSE UI guide describes them, drawn with LVGL. */
#include <lvgl-webos/lw_app.h>
#include <lvgl-webos/lw_apps.h>
#include <lvgl-webos/lw_store.h>
#include <lvgl-webos/lw_ui.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

/* APP_ID and WINDOW_TYPE come from the build. */
#define SYSTEM_HOME (strcmp(WINDOW_TYPE, "_WEBOS_WINDOW_TYPE_SYSTEM_UI") == 0)
#define SETTINGS_ID "com.palm.app.settings"
#define COLUMNS 6
#define ROWS 2
#define PINNED_MAX 3
#define ADDED_MAX 5
#define HISTORY_MAX 10

/* The default apps of the app bar, which cannot be changed. */
static const char *const pinned[PINNED_MAX] = {
    "com.webos.app.videocall", "com.webos.app.enactbrowser", SETTINGS_ID,
};

/* Kept between runs. */
static char *added[ADDED_MAX];
static size_t added_count;
static char *history[HISTORY_MAX];
static size_t history_count;
static bool align_right;

typedef enum { EDIT_NONE, EDIT_PAD, EDIT_BAR } edit_t;

static edit_t editing;
static bool reverse_order;

/* The names com.webos.app.home gives its settings: one set for each display.
 * ("aligh" is its spelling.) */
static const char *setting(const char *name)
{
    static char key[32];
    const char *display = getenv("DISPLAY_ID");
    snprintf(key, sizeof(key), "%s%d", name, display ? atoi(display) : 0);
    return key;
}

static lv_obj_t *bar, *bar_fixed, *bar_running;
static lv_obj_t *pad, *search, *keyboard, *empty_label, *history_panel, *history_chips;
static lw_ui_pager_t *pager;

/* Where the pictures are installed: next to the program. */
static const char *asset(const char *name)
{
    static char path[4][512];
    static int next;
    const char *directory = getenv("HOME_LVGL_ASSETS");
    char *out = path[next = (next + 1) % 4];
    snprintf(out, sizeof(path[0]), "A:%s/%s",
             directory ? directory : "/usr/palm/applications/" APP_ID "/assets", name);
    return out;
}

static lv_obj_t *picture(lv_obj_t *parent, const char *name, int32_t width, int32_t height)
{
    lv_obj_t *image = lv_image_create(parent);
    lv_obj_set_size(image, width, height);
    lv_image_set_inner_align(image, LV_IMAGE_ALIGN_COVER);
    lv_image_set_src(image, asset(name));
    return image;
}

/* Itself and the system's own surfaces, as com.webos.app.home leaves them out. */
static bool listed(const lw_app_info_t *app)
{
    static const char *const hidden[] = { "com.webos.app.home", "com.webos.app.volume",
                                          "com.webos.app.notification", "bareapp" };
    for (size_t i = 0; i < sizeof(hidden) / sizeof(hidden[0]); i++)
        if (!strcmp(app->id, hidden[i]))
            return false;
    return strcmp(app->id, lw_app_id()) != 0;
}

/* Settings is a hidden app, so it has no launch point. com.webos.app.home
 * shows it all the same. */
static const lw_app_info_t *find_app(const char *id)
{
    static lw_app_info_t settings = {
        .id = SETTINGS_ID,
        .title = "Settings Application",
        .icon = "/usr/palm/applications/" SETTINGS_ID "/icon.png",
    };
    const lw_app_info_t *app = lw_apps_find(id);
    if (app || strcmp(id, SETTINGS_ID))
        return app;
    return access("/usr/palm/applications/" SETTINGS_ID, F_OK) == 0 ? &settings : NULL;
}

static bool is_pinned(const char *id)
{
    for (size_t i = 0; i < PINNED_MAX; i++)
        if (!strcmp(id, pinned[i]))
            return true;
    return false;
}

static int added_index(const char *id)
{
    for (size_t i = 0; i < added_count; i++)
        if (!strcmp(id, added[i]))
            return (int)i;
    return -1;
}

/* ----- rebuilding ----- */

static void fill_bar(void);
static void fill_pad(void);

static void do_refresh(void *unused)
{
    (void)unused;
    uint32_t page = lw_ui_pager_page(pager);
    fill_bar();
    fill_pad();
    lw_ui_pager_set_page(pager, page);
}

/* Deferred: the widget whose event asked for it is rebuilt too. */
static void refresh(void)
{
    lv_async_call_cancel(do_refresh, NULL);
    lv_async_call(do_refresh, NULL);
}

static void set_editing(edit_t mode)
{
    if (editing == mode)
        return;
    editing = mode;
    refresh();
}

/* ----- launch pad visibility ----- */

static void show_pad(bool show)
{
    lw_ui_popup_close();
    lv_obj_add_flag(keyboard, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(history_panel, LV_OBJ_FLAG_HIDDEN);
    set_editing(EDIT_NONE);
    if (show) {
        /* Open with no search, on the first page. */
        lv_textarea_set_text(search, "");
        lv_obj_remove_flag(pad, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(pad, LV_OBJ_FLAG_HIDDEN);
    }
}

/* ----- editing apps ----- */

static void save_added(void)
{
    lw_store_set(setting("appbar_names_"), (const char *const *)added, added_count);
}

static void remove_added(const char *id)
{
    int at = added_index(id);
    if (at < 0)
        return;
    free(added[at]);
    memmove(&added[at], &added[at + 1], (added_count - at - 1) * sizeof(added[0]));
    added_count--;
    save_added();
}

/* The popup's callbacks all work on the app it was opened for. */
static char menu_id[256];

static void on_toggle_added(lv_event_t *e)
{
    lv_obj_t *toggle = lv_event_get_current_target_obj(e);
    if (!lv_obj_has_state(toggle, LV_STATE_CHECKED)) {
        remove_added(menu_id);
    } else if (added_count < ADDED_MAX) {
        if (added_index(menu_id) < 0) {
            added[added_count++] = strdup(menu_id);
            save_added();
        }
    } else {
        lv_obj_remove_state(toggle, LV_STATE_CHECKED);
        lw_ui_confirm("Added apps limit", "Maximum 5 apps can be added to the App bar",
                      NULL, NULL);
    }
    lw_ui_popup_close();
    set_editing(EDIT_NONE);
    refresh();
}

static void do_delete(void *user)
{
    char *id = user;
    remove_added(id);
    lw_apps_remove(id);
    free(id);
    refresh();
}

static void on_toggle_delete(lv_event_t *e)
{
    (void)e;
    const lw_app_info_t *app = find_app(menu_id);
    lw_ui_popup_close();
    set_editing(EDIT_NONE);
    if (!app)
        return;
    lw_ui_confirm(app->title, "Are you sure you want to delete this app ?",
                  do_delete, strdup(app->id));
}

static void on_toggle_remove(lv_event_t *e)
{
    (void)e;
    remove_added(menu_id);
    lw_ui_popup_close();
    set_editing(EDIT_NONE);
    refresh();
}

static void open_app_menu(lv_obj_t *icon, edit_t where)
{
    const lw_app_info_t *app = find_app(lw_ui_app_icon_id(icon));
    if (!app)
        return;
    snprintf(menu_id, sizeof(menu_id), "%s", app->id);
    lv_obj_t *content = lw_ui_popup(icon, app->title, false);
    if (where == EDIT_BAR) {
        lw_ui_switch_row(content, "Delete from App Bar", false, on_toggle_remove, NULL);
    } else {
        lw_ui_switch_row(content, "Add to App Bar", added_index(app->id) >= 0,
                         on_toggle_added, NULL);
        /* Only apps that were installed later can be deleted. */
        if (app->removable)
            lw_ui_switch_row(content, "Delete App", false, on_toggle_delete, NULL);
    }
}

/* ----- app icons ----- */

/* The system home steps aside once the app is up, as the web home does: an
 * app that was running already, minimized, adds no window, and the
 * compositor would leave the home screen over it. */
static void on_launched(void *user)
{
    (void)user;
    if (SYSTEM_HOME)
        lw_app_hide();
}

static void on_app_clicked(lv_event_t *e)
{
    lw_apps_launch_then(lw_ui_app_icon_id(lv_event_get_current_target_obj(e)),
                        on_launched, NULL);
    show_pad(false);
}

static void on_edit_clicked(lv_event_t *e)
{
    lv_obj_t *icon = lv_event_get_user_data(e);
    open_app_menu(icon, editing);
}

static void on_long_pressed(lv_event_t *e)
{
    edit_t mode = (edit_t)(intptr_t)lv_event_get_user_data(e);
    /* The press must not also launch an app when it is released. */
    lv_indev_wait_release(lv_indev_active());
    set_editing(mode);
}

static void on_background_clicked(lv_event_t *e)
{
    (void)e;
    lv_obj_add_flag(keyboard, LV_OBJ_FLAG_HIDDEN);
    set_editing(EDIT_NONE);
}

/* A long press on obj starts editing; a click leaves it. */
static void edit_surface(lv_obj_t *obj, edit_t mode)
{
    lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(obj, on_long_pressed, LV_EVENT_LONG_PRESSED, (void *)(intptr_t)mode);
    lv_obj_add_event_cb(obj, on_background_clicked, LV_EVENT_SHORT_CLICKED, NULL);
}

/* editable: whether the app gets a badge in the edit mode of its area. */
static lv_obj_t *add_app(lv_obj_t *parent, const lw_app_info_t *app, int32_t size,
                         bool label, edit_t area, bool editable)
{
    lv_obj_t *icon = lw_ui_app_icon(parent, app, size, label);
    lv_obj_add_event_cb(icon, on_long_pressed, LV_EVENT_LONG_PRESSED, (void *)(intptr_t)area);
    if (editing == area && editable) {
        lv_obj_add_event_cb(icon, on_edit_clicked, LV_EVENT_SHORT_CLICKED, icon);
        lv_obj_t *badge = lw_ui_app_icon_badge(icon, area == EDIT_BAR);
        lv_obj_add_event_cb(badge, on_edit_clicked, LV_EVENT_CLICKED, icon);
    } else {
        lv_obj_add_event_cb(icon, on_app_clicked, LV_EVENT_SHORT_CLICKED, NULL);
    }
    return icon;
}

/* ----- app bar ----- */

static void fill_bar(void)
{
    lv_flex_flow_t flow = align_right ? LV_FLEX_FLOW_ROW_REVERSE : LV_FLEX_FLOW_ROW;
    lv_obj_set_flex_flow(bar, flow);
    lv_obj_set_flex_flow(bar_fixed, flow);
    lv_obj_set_flex_flow(bar_running, flow);
    lv_obj_clean(bar_fixed);
    lv_obj_clean(bar_running);

    for (size_t i = 0; i < PINNED_MAX; i++) {
        const lw_app_info_t *app = find_app(pinned[i]);
        if (app)
            add_app(bar_fixed, app, lw_px(72), false, EDIT_BAR, false);
    }
    for (size_t i = 0; i < added_count; i++) {
        const lw_app_info_t *app = find_app(added[i]);
        if (app)
            add_app(bar_fixed, app, lw_px(72), false, EDIT_BAR, true);
    }
    for (size_t i = 0; i < lw_apps_count(); i++) {
        const lw_app_info_t *app = lw_apps_get(i);
        if (app->running && listed(app) && !is_pinned(app->id) && added_index(app->id) < 0)
            add_app(bar_running, app, lw_px(72), false, EDIT_BAR, false);
    }
}

/* ----- launch pad ----- */

static int by_title(const void *a, const void *b)
{
    const lw_app_info_t *x = *(const lw_app_info_t *const *)a;
    const lw_app_info_t *y = *(const lw_app_info_t *const *)b;
    int order = strcasecmp(x->title, y->title);
    return reverse_order ? -order : order;
}

static void fill_pad(void)
{
    const char *filter = lv_textarea_get_text(search);
    size_t length = strlen(filter);
    const lw_app_info_t **apps = calloc(lw_apps_count() + 1, sizeof(*apps));
    size_t count = 0;

    for (size_t i = 0; i < lw_apps_count(); i++)
        if (listed(lw_apps_get(i)))
            apps[count++] = lw_apps_get(i);
    if (!lw_apps_find(SETTINGS_ID) && find_app(SETTINGS_ID))
        apps[count++] = find_app(SETTINGS_ID);
    qsort(apps, count, sizeof(*apps), by_title);

    lw_ui_pager_clear(pager);
    lv_obj_t *page = NULL;
    size_t shown = 0;
    for (size_t i = 0; i < count; i++) {
        if (strncasecmp(apps[i]->title, filter, length))
            continue;
        if (shown % (COLUMNS * ROWS) == 0) {
            page = lw_ui_pager_add_page(pager);
            edit_surface(page, EDIT_PAD);
            lv_obj_set_flex_flow(page, LV_FLEX_FLOW_ROW_WRAP);
            lv_obj_set_style_pad_hor(page, (lw_app_width() - COLUMNS * lw_px(160)) / 2, 0);
            lv_obj_set_style_pad_row(page, lw_px(14), 0);
            lv_obj_set_style_pad_column(page, 0, 0);
            lv_obj_set_style_pad_top(page, lw_px(12), 0);
        }
        /* Each app sits in a cell of fixed width, so that rows line up. */
        lv_obj_t *cell = lw_ui_box(page);
        lv_obj_set_size(cell, lw_px(160), lw_px(170));
        lv_obj_add_flag(cell, LV_OBJ_FLAG_SCROLL_CHAIN | LV_OBJ_FLAG_OVERFLOW_VISIBLE);
        lv_obj_remove_flag(cell, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_t *icon = add_app(cell, apps[i], lw_px(100), true, EDIT_PAD, !is_pinned(apps[i]->id));
        lv_obj_align(icon, LV_ALIGN_TOP_MID, 0, 0);
        shown++;
    }
    free(apps);

    if (shown)
        lv_obj_add_flag(empty_label, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_remove_flag(empty_label, LV_OBJ_FLAG_HIDDEN);
}

/* ----- search history ----- */

static void fill_history(void);

static void save_history(void)
{
    lw_store_set(setting("search_string_"), (const char *const *)history, history_count);
}

/* The newest search comes first, and each appears once. */
static void remember_search(void)
{
    const char *text = lv_textarea_get_text(search);
    if (!*text)
        return;
    size_t at = 0;
    while (at < history_count && strcmp(history[at], text))
        at++;
    if (at == history_count) {
        if (history_count == HISTORY_MAX)
            free(history[--at]);
        else
            history_count++;
    } else {
        free(history[at]);
    }
    memmove(&history[1], &history[0], at * sizeof(history[0]));
    history[0] = strdup(text);
    save_history();
}

static void show_history(bool show)
{
    if (show) {
        lv_obj_add_flag(keyboard, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(lw_ui_pager_obj(pager), LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(empty_label, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(history_panel, LV_OBJ_FLAG_HIDDEN);
        fill_history();
    } else {
        lv_obj_add_flag(history_panel, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(lw_ui_pager_obj(pager), LV_OBJ_FLAG_HIDDEN);
    }
}

static void on_history_picked(lv_event_t *e)
{
    size_t at = (size_t)(intptr_t)lv_event_get_user_data(e);
    if (at >= history_count)
        return;
    lv_textarea_set_text(search, history[at]);
    show_history(false);
}

static void do_history_refill(void *unused)
{
    (void)unused;
    fill_history();
}

static void on_history_removed(lv_event_t *e)
{
    size_t at = (size_t)(intptr_t)lv_event_get_user_data(e);
    if (at >= history_count)
        return;
    free(history[at]);
    memmove(&history[at], &history[at + 1], (history_count - at - 1) * sizeof(history[0]));
    history_count--;
    save_history();
    lv_async_call(do_history_refill, NULL);
}

static void on_history_cleared(lv_event_t *e)
{
    (void)e;
    while (history_count)
        free(history[--history_count]);
    save_history();
    fill_history();
}

static void fill_history(void)
{
    lv_obj_clean(history_chips);
    for (size_t i = 0; i < history_count; i++) {
        lv_obj_t *chip = lw_ui_box(history_chips);
        lv_obj_set_size(chip, LV_SIZE_CONTENT, lw_px(39));
        lv_obj_add_flag(chip, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_bg_color(chip, lv_color_black(), 0);
        lv_obj_set_style_bg_opa(chip, LV_OPA_30, 0);
        lv_obj_set_style_radius(chip, lw_px(5), 0);
        lv_obj_set_style_pad_hor(chip, lw_px(16), 0);
        lv_obj_set_style_pad_column(chip, lw_px(24), 0);
        lv_obj_set_flex_flow(chip, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(chip, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_label_set_text(lv_label_create(chip), history[i]);
        lv_obj_add_event_cb(chip, on_history_picked, LV_EVENT_CLICKED, (void *)(intptr_t)i);

        lv_obj_t *remove = lv_label_create(chip);
        lv_label_set_text(remove, LV_SYMBOL_CLOSE);
        lv_obj_add_flag(remove, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_ext_click_area(remove, lw_px(12));
        lv_obj_add_event_cb(remove, on_history_removed, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
}

/* ----- controls ----- */

static void on_apps_changed(void *user)
{
    (void)user;
    refresh();
}

static void on_launchpad_button(lv_event_t *e)
{
    (void)e;
    show_pad(lv_obj_has_flag(pad, LV_OBJ_FLAG_HIDDEN));
}

static void on_search_changed(lv_event_t *e)
{
    (void)e;
    show_history(false);
    fill_pad();
}

static void on_search_clicked(lv_event_t *e)
{
    (void)e;
    show_history(false);
    lv_obj_remove_flag(keyboard, LV_OBJ_FLAG_HIDDEN);
}

static void on_search_done(lv_event_t *e)
{
    remember_search();
    if (lv_event_get_current_target_obj(e) == keyboard)
        lv_obj_add_flag(keyboard, LV_OBJ_FLAG_HIDDEN);
}

/* The text area inserts any key it does not handle as a character, Escape and
 * Tab included, and the search would then match nothing. Escape closes the
 * on-screen keyboard instead. */
static void on_search_insert(lv_event_t *e)
{
    const unsigned char *text = lv_event_get_param(e);
    if (!text || (text[0] >= ' ' && text[0] != 0x7f))
        return;
    lv_textarea_set_insert_replace(lv_event_get_current_target_obj(e), "");
    if (text[0] == LV_KEY_ESC)
        lv_obj_add_flag(keyboard, LV_OBJ_FLAG_HIDDEN);
}

static void on_keyboard_cancel(lv_event_t *e)
{
    (void)e;
    lv_obj_add_flag(keyboard, LV_OBJ_FLAG_HIDDEN);
}

static void on_history_button(lv_event_t *e)
{
    (void)e;
    bool shown = !lv_obj_has_flag(history_panel, LV_OBJ_FLAG_HIDDEN);
    show_history(!shown);
    if (shown)
        fill_pad();
}

static void on_sort_selected(lv_event_t *e)
{
    reverse_order = (intptr_t)lv_event_get_user_data(e);
    /* This one has no underscore before the display, again as the web app. */
    lw_store_set_string(setting("sort_type"), reverse_order ? "z_to_a" : "a_to_z");
    lw_ui_popup_close();
    fill_pad();
}

static void on_sort_button(lv_event_t *e)
{
    lv_obj_t *content = lw_ui_popup(lv_event_get_current_target_obj(e), "App Sorting", false);
    lw_ui_item(content, "Alphabetical[A.Z]", !reverse_order, on_sort_selected, (void *)0);
    lw_ui_item(content, "Alphabetical[Z.A]", reverse_order, on_sort_selected, (void *)1);
}

static void on_align_selected(lv_event_t *e)
{
    align_right = (intptr_t)lv_event_get_user_data(e);
    lw_store_set_string(setting("appbar_aligh_"), align_right ? "right" : "left");
    lw_ui_popup_close();
    refresh();
}

static void on_options_button(lv_event_t *e)
{
    lv_obj_t *content = lw_ui_popup(lv_event_get_current_target_obj(e),
                                    "App Bar Options Settings", true);
    lv_label_set_text(lv_label_create(content), "Align Select");
    lv_obj_t *group = lw_ui_radio_group(content);
    lw_ui_radio(group, "left", !align_right, on_align_selected, (void *)0);
    lw_ui_radio(group, "right", align_right, on_align_selected, (void *)1);
}

/* ----- construction ----- */

static lv_obj_t *picture_button(lv_obj_t *parent, const char *name, int32_t size,
                                lv_event_cb_t cb)
{
    lv_obj_t *image = picture(parent, name, size, size);
    lv_image_set_inner_align(image, LV_IMAGE_ALIGN_CONTAIN);
    lv_obj_add_flag(image, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_opa(image, LV_OPA_70, LV_STATE_PRESSED);
    lv_obj_add_event_cb(image, cb, LV_EVENT_CLICKED, NULL);
    return image;
}

static lv_obj_t *divider(lv_obj_t *parent)
{
    lv_obj_t *line = lw_ui_box(parent);
    lv_obj_set_size(line, 1, lw_px(68));
    lv_obj_set_style_bg_color(line, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(line, LV_OPA_40, 0);
    return line;
}

static lv_obj_t *app_row(lv_obj_t *parent)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_remove_style_all(row);
    /* Room above and beside the icons for the badges of the edit mode. */
    lv_obj_set_height(row, lw_px(104));
    
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    /* The icons bring 8 of their own on each side. */
    lv_obj_set_style_pad_column(row, lw_px(2), 0);
    lv_obj_add_flag(row, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_obj_set_scrollbar_mode(row, LV_SCROLLBAR_MODE_OFF);
    edit_surface(row, EDIT_BAR);
    return row;
}

static void create_home(void)
{
    lv_obj_t *screen = lv_screen_active();
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *wallpaper = picture(screen, "app_bg.bin", lw_app_width(), lw_app_height());
    edit_surface(wallpaper, EDIT_BAR);

    /* The pad is created first so that the bar stays above it. */
    pad = lw_ui_box(screen);
}

static void create_bar(void)
{
    lv_obj_t *screen = lv_screen_active();
    bar = lw_ui_box(screen);
    lv_obj_set_size(bar, lw_app_width() - lw_px(64), lw_px(104));
    lv_obj_align(bar, LV_ALIGN_BOTTOM_MID, 0, -lw_px(28));
    lv_obj_set_style_bg_color(bar, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(bar, 38, 0); /* 15% */
    lv_obj_set_style_radius(bar, lw_px(12), 0);
    lv_obj_set_style_pad_hor(bar, lw_px(14), 0);
    lv_obj_set_style_pad_column(bar, lw_px(10), 0);
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_add_flag(bar, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    edit_surface(bar, EDIT_BAR);

    picture_button(bar, "launchpad.png", lw_px(72), on_launchpad_button);
    bar_fixed = app_row(bar);
    lv_obj_set_width(bar_fixed, LV_SIZE_CONTENT);
    divider(bar);
    /* Scrolls sideways when the running apps do not fit. */
    bar_running = app_row(bar);
    lv_obj_set_flex_grow(bar_running, 1);
    lv_obj_remove_flag(bar_running, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_obj_set_scroll_dir(bar_running, LV_DIR_HOR);
    divider(bar);
    picture_button(bar, "settings.png", lw_px(52), on_options_button);

    lv_obj_t *handle = lw_ui_box(screen);
    lv_obj_set_size(handle, lw_px(255), lw_px(4));
    lv_obj_set_style_bg_color(handle, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(handle, LV_OPA_50, 0);
    lv_obj_align(handle, LV_ALIGN_BOTTOM_MID, 0, -lw_px(11));
}

static lv_obj_t *light_box(lv_obj_t *obj, int32_t width, int32_t height)
{
    lv_obj_set_size(obj, width, height);
    lv_obj_set_style_bg_color(obj, lv_color_hex(0xf0edf2), 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(obj, lw_px(8), 0);
    lv_obj_set_style_text_color(obj, lv_color_hex(0x202020), 0);
    return obj;
}

static void create_pad(void)
{
    lv_obj_set_size(pad, lw_app_width(), lw_app_height());
    edit_surface(pad, EDIT_PAD);
    lv_obj_t *wallpaper = picture(pad, "launchpad_bg.bin", lw_app_width(), lw_app_height());
    lv_obj_remove_flag(wallpaper, LV_OBJ_FLAG_CLICKABLE);

    search = lv_textarea_create(pad);
    /* Blinking would redraw all the time, and keep a second frame buffer. */
    lv_obj_set_style_anim_duration(search, 0, LV_PART_CURSOR | LV_STATE_FOCUSED);
    light_box(search, lw_px(476), lw_px(54));
    lv_textarea_set_one_line(search, true);
    lv_textarea_set_placeholder_text(search, "Search");
    lv_obj_set_style_border_width(search, 0, 0);
    lv_obj_set_style_text_font(search, lw_font(24), 0);
    lv_obj_set_style_pad_ver(search, lw_px(13), 0);
    lv_obj_align(search, LV_ALIGN_TOP_MID, -lw_px(38), lw_px(36));
    lv_obj_add_event_cb(search, on_search_changed, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(search, on_search_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(search, on_search_done, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(search, on_search_insert, LV_EVENT_INSERT, NULL);

    lv_obj_update_layout(search);

    lv_obj_t *sort = light_box(lw_ui_box(pad), lw_px(44), lw_px(54));
    lv_obj_add_flag(sort, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align_to(sort, search, LV_ALIGN_RIGHT_MID, 0, 0);
    /* Only the dots show: they sit inside the search box. */
    lv_obj_set_style_bg_opa(sort, LV_OPA_TRANSP, 0);
    lv_obj_add_event_cb(sort, on_sort_button, LV_EVENT_CLICKED, NULL);
    for (int i = 0; i < 3; i++) {
        lv_obj_t *dot = lw_ui_box(sort);
        lv_obj_remove_flag(dot, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(dot, lw_px(5), lw_px(5));
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(dot, lv_color_hex(0x202020), 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        lv_obj_align(dot, LV_ALIGN_CENTER, 0, lw_px(9) * (i - 1));
    }

    lv_obj_t *recent = light_box(lw_ui_box(pad), lw_px(54), lw_px(54));
    lv_obj_add_flag(recent, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align_to(recent, search, LV_ALIGN_OUT_RIGHT_MID, lw_px(16), 0);
    lv_obj_add_event_cb(recent, on_history_button, LV_EVENT_CLICKED, NULL);
    lv_obj_t *clock = picture(recent, "historysearch.png", lw_px(34), lw_px(34));
    lv_image_set_inner_align(clock, LV_IMAGE_ALIGN_CONTAIN);
    lv_obj_center(clock);

    pager = lw_ui_pager_create(pad);
    lv_obj_set_size(lw_ui_pager_obj(pager), lw_app_width(), lw_app_height() - lw_px(250));
    lv_obj_align(lw_ui_pager_obj(pager), LV_ALIGN_TOP_MID, 0, lw_px(100));

    history_panel = lw_ui_box(pad);
    lv_obj_set_size(history_panel, lw_app_width() * 4 / 5, lw_app_height() - lw_px(320));
    lv_obj_align(history_panel, LV_ALIGN_TOP_MID, 0, lw_px(132));
    lv_obj_set_style_text_font(history_panel, lw_font(18), 0);
    lv_obj_set_style_text_color(history_panel, lv_color_hex(0xe6e6e6), 0);
    lv_obj_t *heading = lv_label_create(history_panel);
    lv_label_set_text(heading, "Recent Search History");
    lv_obj_set_style_text_font(heading, lw_font(24), 0);
    lv_obj_t *clear = lv_label_create(history_panel);
    lv_label_set_text(clear, "Clear All");
    lv_obj_set_style_text_font(clear, lw_font(24), 0);
    lv_obj_add_flag(clear, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_ext_click_area(clear, lw_px(12));
    lv_obj_align(clear, LV_ALIGN_TOP_RIGHT, 0, 0);
    lv_obj_add_event_cb(clear, on_history_cleared, LV_EVENT_CLICKED, NULL);
    lv_obj_t *line = lw_ui_box(history_panel);
    lv_obj_set_size(line, lv_pct(100), 1);
    lv_obj_set_style_bg_color(line, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(line, LV_OPA_50, 0);
    lv_obj_align(line, LV_ALIGN_TOP_MID, 0, lw_px(42));
    history_chips = lw_ui_box(history_panel);
    lv_obj_set_size(history_chips, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(history_chips, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_row(history_chips, lw_px(16), 0);
    lv_obj_set_style_pad_column(history_chips, lw_px(32), 0);
    lv_obj_align(history_chips, LV_ALIGN_TOP_MID, 0, lw_px(72));

    empty_label = lv_label_create(pad);
    lv_label_set_text(empty_label, "No apps found");
    lv_obj_set_style_text_font(empty_label, lw_font(24), 0);
    lv_obj_center(empty_label);

    keyboard = lv_keyboard_create(lv_screen_active());
    lv_obj_set_size(keyboard, lw_app_width(), lw_app_height() * 2 / 5);
    lv_keyboard_set_textarea(keyboard, search);
    lv_obj_add_event_cb(keyboard, on_search_done, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(keyboard, on_keyboard_cancel, LV_EVENT_CANCEL, NULL);
}

/* Runs when the settings have been read, some time after the start. */
static void on_settings(void *user)
{
    (void)user;
    added_count = lw_store_get(setting("appbar_names_"), added, ADDED_MAX);
    history_count = lw_store_get(setting("search_string_"), history, HISTORY_MAX);
    char *align = lw_store_get_string(setting("appbar_aligh_"));
    align_right = align && !strcmp(align, "right");
    free(align);
    char *sort = lw_store_get_string(setting("sort_type"));
    reverse_order = sort && !strcmp(sort, "z_to_a");
    free(sort);
    refresh();
}

/* Home is asked for again while it runs: go back to the plain home screen. */
static void on_relaunch(void *user)
{
    (void)user;
    show_pad(false);
}

int main(void)
{
    const lw_app_config_t config = {
        .id = APP_ID,
        .title = "Home",
        .window_type = WINDOW_TYPE,
        /* The system home stays running behind the other apps, as the web
         * home does; the home that is an ordinary app closes like one. */
        .keep_alive = SYSTEM_HOME,
        .on_relaunch = on_relaunch,
    };
    if (!lw_app_init(&config))
        return 1;
    create_home();
    create_pad();
    create_bar();
    lv_obj_move_foreground(keyboard);
    show_pad(false);
    lw_apps_watch(on_apps_changed, NULL);
    lw_store_open(on_settings, NULL);
    lw_app_run();
    return 0;
}
