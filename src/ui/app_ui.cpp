#include <Arduino.h>
#include "ui/app_ui.h"
#include "app_state.h"
#include "ble/obd_ble.h"
#include "obd/pid_table.h"
#include "storage/nvs_prefs.h"
#include "storage/app_log.h"

#include <lvgl.h>
#include "fonts/ui_fonts.h"
#include <cstring>

static lv_obj_t* tabview = nullptr;
static lv_obj_t* lbl_status = nullptr;
static lv_obj_t* list_ble = nullptr;
static lv_obj_t* btn_scan = nullptr;
static lv_obj_t* btn_reconnect = nullptr;
static lv_obj_t* panels_dropdown = nullptr;
static lv_obj_t* panels_scroll = nullptr;
static lv_obj_t* panels_grid = nullptr;
static lv_obj_t* panels_placeholder = nullptr;
static lv_obj_t* table_pids = nullptr;
static lv_obj_t* pids_scroll = nullptr;
static lv_obj_t* list_dtcs = nullptr;
static lv_obj_t* lbl_vin = nullptr;
static lv_obj_t* lbl_adapter = nullptr;
static lv_obj_t* sw_sd_log = nullptr;
static lv_obj_t* sw_err_log = nullptr;
static lv_obj_t* lbl_sd = nullptr;
static lv_obj_t* lbl_protocol = nullptr;
static lv_obj_t* lbl_obd_raw = nullptr;
static lv_obj_t* lbl_ecu = nullptr;
static uint32_t last_ui_ms = 0;
static size_t pid_target_count = static_cast<size_t>(-1);
static size_t pid_built_count = 0;

static constexpr size_t kPidListBuildChunk = 10;
static constexpr size_t kPanelsBuildChunk = 4;
static constexpr size_t kMaxPanelSlots = 32;
static constexpr size_t kPidListUnset = static_cast<size_t>(-1);

struct PanelSlot {
    uint8_t pid;
    lv_obj_t* value_lbl;
};

static PanelSlot panel_slots[kMaxPanelSlots];
static size_t panel_slot_count = 0;
static uint16_t panels_selected_section = 0;
static size_t panels_layout_pid_count = kPidListUnset;
static uint16_t panels_layout_section = 999;
static uint8_t panels_build_pids[kMaxPanelSlots];
static size_t panels_build_total = 0;
static size_t panels_build_index = 0;
static bool panels_build_active = false;

static void btn_make_clickable(lv_obj_t* btn) {
    lv_obj_add_flag(btn, LV_OBJ_FLAG_CLICKABLE);
    const uint32_t n = lv_obj_get_child_count(btn);
    for (uint32_t i = 0; i < n; i++) {
        lv_obj_t* ch = lv_obj_get_child(btn, i);
        lv_obj_remove_flag(ch, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(ch, LV_OBJ_FLAG_EVENT_BUBBLE);
    }
}

static void tab_use_column(lv_obj_t* tab) {
    lv_obj_set_style_pad_all(tab, 8, 0);
    lv_obj_set_flex_flow(tab, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(tab, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(tab, 8, 0);
}

static void post_scan() {
    ObdBleCommand cmd{ObdBleCommand::Scan};
    obdBlePostCommand(cmd);
}

static void post_reconnect() {
    ObdBleCommand cmd{ObdBleCommand::ConnectLast};
    obdBlePostCommand(cmd);
}

static void post_disconnect() {
    ObdBleCommand cmd{ObdBleCommand::Disconnect};
    obdBlePostCommand(cmd);
}

static void on_scan_clicked(lv_event_t* e) {
    (void)e;
    post_scan();
}

static void on_reconnect_clicked(lv_event_t* e) {
    (void)e;
    post_reconnect();
}

static void on_disconnect_clicked(lv_event_t* e) {
    (void)e;
    post_disconnect();
}

static void on_ble_list_clicked(lv_event_t* e) {
    const auto idx = static_cast<size_t>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    std::vector<BleDeviceInfo> devices;
    g_app.getBleDevices(devices);
    if (idx >= devices.size()) {
        return;
    }
    ObdBleCommand cmd{};
    cmd.type = ObdBleCommand::Connect;
    strncpy(cmd.address, devices[idx].address, sizeof(cmd.address) - 1);
    obdBlePostCommand(cmd);
}

static void on_sd_switch(lv_event_t* e) {
    const bool on = lv_obj_has_state(static_cast<lv_obj_t*>(lv_event_get_target(e)), LV_STATE_CHECKED);
    g_app.setSdLogging(on);
    nvsSaveSdLogging(on);
}

static void on_err_log_switch(lv_event_t* e) {
    const bool on = lv_obj_has_state(static_cast<lv_obj_t*>(lv_event_get_target(e)), LV_STATE_CHECKED);
    nvsSaveErrLogging(on);
    appLogSetSdEnabled(on);
    APP_LOG_I("config", "Log de erros no SD %s", on ? "ligado" : "desligado");
}

static lv_obj_t* make_card(lv_obj_t* parent, const char* title, lv_obj_t** value_lbl) {
    lv_obj_t* card = lv_obj_create(parent);
    lv_obj_set_width(card, lv_pct(48));
    lv_obj_set_height(card, 88);
    lv_obj_set_style_bg_color(card, lv_color_hex(0x1E2430), 0);
    lv_obj_set_style_border_color(card, lv_color_hex(0x2A3344), 0);
    lv_obj_set_style_radius(card, 12, 0);
    lv_obj_set_style_pad_all(card, 8, 0);

    lv_obj_t* t = lv_label_create(card);
    lv_label_set_text(t, title);
    lv_obj_set_style_text_color(t, lv_color_hex(0x9AA4B2), 0);
    lv_obj_set_style_text_font(t, &lv_font_pt_12, 0);

    *value_lbl = lv_label_create(card);
    lv_label_set_text(*value_lbl, "--");
    lv_obj_align(*value_lbl, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    lv_obj_set_style_text_color(*value_lbl, lv_color_hex(0xF4F7FB), 0);
    lv_obj_set_style_text_font(*value_lbl, &lv_font_pt_18, 0);
    return card;
}

static void build_connect_tab(lv_obj_t* tab) {
    tab_use_column(tab);

    lbl_status = lv_label_create(tab);
    lv_label_set_text(lbl_status, "Desconectado");
    lv_obj_set_width(lbl_status, lv_pct(100));
    lv_obj_set_style_text_color(lbl_status, lv_color_hex(0xC8D0DC), 0);

    btn_scan = lv_button_create(tab);
    lv_obj_set_width(btn_scan, lv_pct(100));
    lv_obj_add_event_cb(btn_scan, on_scan_clicked, LV_EVENT_CLICKED, nullptr);
    lv_obj_t* scan_lbl = lv_label_create(btn_scan);
    lv_label_set_text(scan_lbl, "Buscar adaptadores");
    btn_make_clickable(btn_scan);

    btn_reconnect = lv_button_create(tab);
    lv_obj_set_width(btn_reconnect, lv_pct(100));
    lv_obj_add_event_cb(btn_reconnect, on_reconnect_clicked, LV_EVENT_CLICKED, nullptr);
    lv_obj_t* recon_lbl = lv_label_create(btn_reconnect);
    lv_label_set_text(recon_lbl, "Reconectar ao último");
    btn_make_clickable(btn_reconnect);

    list_ble = lv_list_create(tab);
    lv_obj_set_width(list_ble, lv_pct(100));
    lv_obj_set_flex_grow(list_ble, 1);
}

static void on_panels_section_changed(lv_event_t* e) {
    (void)e;
    if (!panels_dropdown) {
        return;
    }
    panels_selected_section = lv_dropdown_get_selected(panels_dropdown);
    panels_layout_section = 999;
}

static void build_panels_tab(lv_obj_t* tab) {
    tab_use_column(tab);

    panels_dropdown = lv_dropdown_create(tab);
    lv_obj_set_width(panels_dropdown, lv_pct(100));
    lv_dropdown_set_options(panels_dropdown, pidUiDropdownOptions());
    lv_obj_add_event_cb(panels_dropdown, on_panels_section_changed, LV_EVENT_VALUE_CHANGED, nullptr);

    panels_scroll = lv_obj_create(tab);
    lv_obj_set_width(panels_scroll, lv_pct(100));
    lv_obj_set_flex_grow(panels_scroll, 1);
    lv_obj_set_style_bg_opa(panels_scroll, LV_OPA_0, 0);
    lv_obj_set_style_border_width(panels_scroll, 0, 0);
    lv_obj_set_style_pad_all(panels_scroll, 0, 0);
    lv_obj_add_flag(panels_scroll, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(panels_scroll, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_flex_flow(panels_scroll, LV_FLEX_FLOW_COLUMN);

    panels_grid = lv_obj_create(panels_scroll);
    lv_obj_set_width(panels_grid, lv_pct(100));
    lv_obj_set_height(panels_grid, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(panels_grid, LV_OPA_0, 0);
    lv_obj_set_style_border_width(panels_grid, 0, 0);
    lv_obj_set_style_pad_all(panels_grid, 0, 0);
    lv_obj_set_flex_flow(panels_grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(panels_grid, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_START,
                          LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_column(panels_grid, 8, 0);
    lv_obj_set_style_pad_row(panels_grid, 8, 0);

    panels_placeholder = lv_label_create(panels_scroll);
    lv_label_set_text(panels_placeholder, "Conecte e aguarde leituras");
    lv_obj_set_width(panels_placeholder, lv_pct(100));
    lv_obj_set_style_text_color(panels_placeholder, lv_color_hex(0x9AA4B2), 0);
    lv_label_set_long_mode(panels_placeholder, LV_LABEL_LONG_WRAP);
}

static void style_pids_table(lv_obj_t* table) {
    lv_obj_set_style_bg_color(table, lv_color_hex(0x0E1116), LV_PART_MAIN);
    lv_obj_set_style_border_width(table, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(table, 0, LV_PART_MAIN);
    lv_obj_set_style_text_font(table, &lv_font_pt_12, LV_PART_ITEMS);
    lv_obj_set_style_text_color(table, lv_color_hex(0xE8ECF1), LV_PART_ITEMS);
    lv_obj_set_style_bg_color(table, lv_color_hex(0x0E1116), LV_PART_ITEMS);
    lv_obj_set_style_border_side(table, LV_BORDER_SIDE_BOTTOM, LV_PART_ITEMS);
    lv_obj_set_style_border_color(table, lv_color_hex(0x2A3344), LV_PART_ITEMS);
    lv_obj_set_style_border_width(table, 1, LV_PART_ITEMS);
    lv_obj_set_style_pad_top(table, 6, LV_PART_ITEMS);
    lv_obj_set_style_pad_bottom(table, 6, LV_PART_ITEMS);
    lv_obj_set_style_pad_left(table, 4, LV_PART_ITEMS);
    lv_obj_set_style_pad_right(table, 4, LV_PART_ITEMS);
}

static void build_pids_tab(lv_obj_t* tab) {
    tab_use_column(tab);
    lv_obj_set_style_pad_all(tab, 6, 0);

    lv_obj_t* hdr = lv_obj_create(tab);
    lv_obj_set_width(hdr, lv_pct(100));
    lv_obj_set_height(hdr, 30);
    lv_obj_set_style_bg_color(hdr, lv_color_hex(0x1E2430), 0);
    lv_obj_set_style_border_width(hdr, 0, 0);
    lv_obj_set_style_radius(hdr, 6, 0);
    lv_obj_set_style_pad_hor(hdr, 8, 0);
    lv_obj_set_flex_flow(hdr, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(hdr, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t* hdr_name = lv_label_create(hdr);
    lv_label_set_text(hdr_name, "Parâmetro");
    lv_obj_set_style_text_font(hdr_name, &lv_font_pt_12, 0);
    lv_obj_set_style_text_color(hdr_name, lv_color_hex(0x9AA4B2), 0);
    lv_obj_set_width(hdr_name, 164);

    lv_obj_t* hdr_val = lv_label_create(hdr);
    lv_label_set_text(hdr_val, "Valor");
    lv_obj_set_style_text_font(hdr_val, &lv_font_pt_12, 0);
    lv_obj_set_style_text_color(hdr_val, lv_color_hex(0x9AA4B2), 0);
    lv_obj_set_width(hdr_val, 140);
    lv_obj_set_style_text_align(hdr_val, LV_TEXT_ALIGN_RIGHT, 0);

    pids_scroll = lv_obj_create(tab);
    lv_obj_set_width(pids_scroll, lv_pct(100));
    lv_obj_set_flex_grow(pids_scroll, 1);
    lv_obj_set_style_bg_opa(pids_scroll, LV_OPA_0, 0);
    lv_obj_set_style_border_width(pids_scroll, 0, 0);
    lv_obj_set_style_pad_all(pids_scroll, 0, 0);
    lv_obj_add_flag(pids_scroll, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(pids_scroll, LV_SCROLLBAR_MODE_AUTO);

    table_pids = lv_table_create(pids_scroll);
    lv_obj_set_width(table_pids, lv_pct(100));
    lv_table_set_column_count(table_pids, 2);
    lv_table_set_column_width(table_pids, 0, 164);
    lv_table_set_column_width(table_pids, 1, 140);
    style_pids_table(table_pids);
    lv_table_set_row_count(table_pids, 1);
    lv_table_set_cell_value(table_pids, 0, 0, "Aguardando leitura");
    lv_table_set_cell_value(table_pids, 0, 1, "");
}

static void build_faults_tab(lv_obj_t* tab) {
    lbl_vin = lv_label_create(tab);
    lv_label_set_text(lbl_vin, "VIN: --");
    lv_obj_set_width(lbl_vin, lv_pct(100));
    lv_obj_set_style_text_color(lbl_vin, lv_color_hex(0x9AA4B2), 0);

    list_dtcs = lv_list_create(tab);
    lv_obj_set_size(list_dtcs, lv_pct(100), lv_pct(88));
    lv_obj_align(list_dtcs, LV_ALIGN_BOTTOM_MID, 0, 0);
}

static void build_config_tab(lv_obj_t* tab) {
    tab_use_column(tab);

    lbl_adapter = lv_label_create(tab);
    lv_label_set_text(lbl_adapter, "Adaptador: --");
    lv_obj_set_width(lbl_adapter, lv_pct(100));

    lbl_sd = lv_label_create(tab);
    lv_label_set_text(lbl_sd, "Cartao SD: --");
    lv_obj_set_width(lbl_sd, lv_pct(100));

    lbl_protocol = lv_label_create(tab);
    lv_label_set_text(lbl_protocol, "Protocolo: --");
    lv_obj_set_width(lbl_protocol, lv_pct(100));
    lv_obj_set_style_text_color(lbl_protocol, lv_color_hex(0x9AA4B2), 0);

    lbl_ecu = lv_label_create(tab);
    lv_label_set_text(lbl_ecu, "ECU: --");
    lv_obj_set_width(lbl_ecu, lv_pct(100));

    lv_obj_t* row = lv_obj_create(tab);
    lv_obj_set_width(row, lv_pct(100));
    lv_obj_set_height(row, 40);
    lv_obj_set_style_bg_opa(row, LV_OPA_0, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t* log_lbl = lv_label_create(row);
    lv_label_set_text(log_lbl, "Gravar PIDs (CSV) no SD");
    sw_sd_log = lv_switch_create(row);
    lv_obj_add_event_cb(sw_sd_log, on_sd_switch, LV_EVENT_VALUE_CHANGED, nullptr);
    if (nvsLoadSdLogging()) {
        lv_obj_add_state(sw_sd_log, LV_STATE_CHECKED);
        g_app.setSdLogging(true);
    }

    lv_obj_t* row_err = lv_obj_create(tab);
    lv_obj_set_width(row_err, lv_pct(100));
    lv_obj_set_height(row_err, 40);
    lv_obj_set_style_bg_opa(row_err, LV_OPA_0, 0);
    lv_obj_set_style_border_width(row_err, 0, 0);
    lv_obj_set_style_pad_all(row_err, 0, 0);
    lv_obj_set_flex_flow(row_err, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row_err, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t* err_lbl = lv_label_create(row_err);
    lv_label_set_text(err_lbl, "Log de erros no SD");
    sw_err_log = lv_switch_create(row_err);
    lv_obj_add_event_cb(sw_err_log, on_err_log_switch, LV_EVENT_VALUE_CHANGED, nullptr);
    if (nvsLoadErrLogging()) {
        lv_obj_add_state(sw_err_log, LV_STATE_CHECKED);
    }

    lv_obj_t* btn = lv_button_create(tab);
    lv_obj_set_width(btn, lv_pct(100));
    lv_obj_add_event_cb(btn, on_disconnect_clicked, LV_EVENT_CLICKED, nullptr);
    lv_obj_t* bl = lv_label_create(btn);
    lv_label_set_text(bl, "Desconectar Bluetooth");
    btn_make_clickable(btn);

    lv_obj_t* footer_spacer = lv_obj_create(tab);
    lv_obj_set_width(footer_spacer, lv_pct(100));
    lv_obj_set_flex_grow(footer_spacer, 1);
    lv_obj_set_style_bg_opa(footer_spacer, LV_OPA_0, 0);
    lv_obj_set_style_border_width(footer_spacer, 0, 0);

    lbl_obd_raw = lv_label_create(tab);
    lv_label_set_text(lbl_obd_raw, "Ultima resp.: --");
    lv_obj_set_width(lbl_obd_raw, lv_pct(100));
    lv_obj_set_style_text_color(lbl_obd_raw, lv_color_hex(0x6B7380), 0);
    lv_label_set_long_mode(lbl_obd_raw, LV_LABEL_LONG_WRAP);

    lv_obj_t* ver = lv_label_create(tab);
    lv_label_set_text(ver, "Firmware OBD2 v1.0");
    lv_obj_set_width(ver, lv_pct(100));
    lv_obj_set_style_text_color(ver, lv_color_hex(0x6B7380), 0);
}

void appUiInit() {
    lv_obj_t* scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x0E1116), 0);
    lv_obj_set_style_text_font(scr, &lv_font_pt_14, 0);

    tabview = lv_tabview_create(scr);
    lv_tabview_set_tab_bar_position(tabview, LV_DIR_BOTTOM);
    lv_tabview_set_tab_bar_size(tabview, 56);
    lv_obj_set_size(tabview, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(tabview, lv_color_hex(0x0E1116), 0);

    lv_obj_t* t1 = lv_tabview_add_tab(tabview, "Conectar");
    lv_obj_t* t2 = lv_tabview_add_tab(tabview, "Painéis");
    lv_obj_t* t3 = lv_tabview_add_tab(tabview, "PIDs");
    lv_obj_t* t4 = lv_tabview_add_tab(tabview, "Falhas");
    lv_obj_t* t5 = lv_tabview_add_tab(tabview, "Config");

    build_connect_tab(t1);
    build_panels_tab(t2);
    build_pids_tab(t3);
    build_faults_tab(t4);
    build_config_tab(t5);
}

static const char* linkStateText(LinkState s) {
    switch (s) {
    case LinkState::Scanning:
        return "Buscando...";
    case LinkState::Connecting:
        return "Conectando...";
    case LinkState::InitializingElm:
        return "Inicializando ELM...";
    case LinkState::Ready:
        return "Lendo dados do veículo";
    case LinkState::Error:
        return "Erro";
    default:
        return "Desconectado";
    }
}

static void refresh_ble_list(const AppSnapshot& snap) {
    static uint32_t last_rev = 0;
    if (snap.ble_list_revision == last_rev) {
        return;
    }
    last_rev = snap.ble_list_revision;
    const auto& devices = snap.ble_devices;
    lv_obj_clean(list_ble);
    for (size_t i = 0; i < devices.size(); i++) {
        char line[64];
        snprintf(line, sizeof(line), "%s  (%d dBm)", devices[i].name, devices[i].rssi);
        lv_obj_t* btn = lv_list_add_button(list_ble, nullptr, line);
        lv_obj_add_event_cb(btn, on_ble_list_clicked, LV_EVENT_CLICKED,
                            reinterpret_cast<void*>(static_cast<intptr_t>(i)));
        btn_make_clickable(btn);
    }
}

static const char* pid_text_in_snap(const AppSnapshot& snap, uint8_t pid) {
    for (size_t i = 0; i < snap.pid_count; i++) {
        if (snap.pids[i].pid == pid) {
            return snap.pids[i].text;
        }
    }
    return "--";
}

static void panels_show_placeholder(const char* message) {
    panel_slot_count = 0;
    panels_build_active = false;
    panels_build_total = 0;
    panels_build_index = 0;
    if (panels_grid) {
        lv_obj_clean(panels_grid);
        lv_obj_add_flag(panels_grid, LV_OBJ_FLAG_HIDDEN);
    }
    if (panels_placeholder) {
        lv_obj_remove_flag(panels_placeholder, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(panels_placeholder, message);
    }
}

static void panels_collect_section_pids(const AppSnapshot& snap) {
    panels_build_total = 0;
    for (size_t i = 0; i < snap.pid_count && panels_build_total < kMaxPanelSlots; i++) {
        const uint8_t pid = snap.pids[i].pid;
        if (pidBelongsToUiSection(pid, panels_selected_section)) {
            panels_build_pids[panels_build_total++] = pid;
        }
    }
}

static void panels_start_layout(const AppSnapshot& snap) {
    panels_layout_pid_count = snap.pid_count;
    panels_layout_section = panels_selected_section;
    panel_slot_count = 0;
    panels_build_index = 0;
    if (panels_grid) {
        lv_obj_clean(panels_grid);
    }

    panels_collect_section_pids(snap);
    if (panels_build_total == 0) {
        panels_show_placeholder("Nenhum parâmetro nesta seção");
        return;
    }

    if (panels_placeholder) {
        lv_obj_add_flag(panels_placeholder, LV_OBJ_FLAG_HIDDEN);
    }
    if (panels_grid) {
        lv_obj_remove_flag(panels_grid, LV_OBJ_FLAG_HIDDEN);
    }
    panels_build_active = true;
}

static void panels_continue_build(const AppSnapshot& snap) {
    if (!panels_build_active || !panels_grid) {
        return;
    }
    size_t added = 0;
    while (panels_build_index < panels_build_total && panel_slot_count < kMaxPanelSlots &&
           added < kPanelsBuildChunk) {
        const uint8_t pid = panels_build_pids[panels_build_index++];
        const PidMeta* meta = pidMetaFor(pid);
        char title[40];
        if (meta) {
            snprintf(title, sizeof(title), "%s", meta->name_pt);
        } else {
            snprintf(title, sizeof(title), "PID 0x%02X", pid);
        }
        lv_obj_t* value_lbl = nullptr;
        make_card(panels_grid, title, &value_lbl);
        lv_label_set_text(value_lbl, pid_text_in_snap(snap, pid));
        panel_slots[panel_slot_count].pid = pid;
        panel_slots[panel_slot_count].value_lbl = value_lbl;
        panel_slot_count++;
        added++;
    }
    if (panels_build_index >= panels_build_total) {
        panels_build_active = false;
    }
}

static void panels_refresh_values(const AppSnapshot& snap) {
    if (panels_build_active) {
        return;
    }
    for (size_t i = 0; i < panel_slot_count; i++) {
        const char* text = pid_text_in_snap(snap, panel_slots[i].pid);
        if (panel_slots[i].value_lbl) {
            lv_label_set_text(panel_slots[i].value_lbl, text);
        }
    }
}

static void refresh_panels(const AppSnapshot& snap) {
    if (!panels_grid) {
        return;
    }
    if (snap.link_state != LinkState::Ready || snap.pid_count == 0) {
        if (panels_layout_pid_count != kPidListUnset) {
            panels_layout_pid_count = kPidListUnset;
            panels_show_placeholder("Conecte e aguarde leituras");
        }
        return;
    }

    const bool layout_stale = panels_layout_pid_count != snap.pid_count ||
                              panels_layout_section != panels_selected_section;
    if (layout_stale) {
        panels_start_layout(snap);
    }
    if (panels_build_active) {
        panels_continue_build(snap);
    } else {
        panels_refresh_values(snap);
    }
}

static void pids_show_placeholder() {
    pid_target_count = kPidListUnset;
    pid_built_count = 0;
    lv_table_set_row_count(table_pids, 1);
    lv_table_set_cell_value(table_pids, 0, 0, "Aguardando leitura");
    lv_table_set_cell_value(table_pids, 0, 1, "");
}

static void refresh_pids_table(const AppSnapshot& snap) {
    const size_t count = snap.pid_count;
    if (snap.link_state != LinkState::Ready || count == 0) {
        if (pid_target_count != kPidListUnset) {
            pids_show_placeholder();
        }
        return;
    }
    if (count != pid_target_count) {
        pid_target_count = count;
        pid_built_count = 0;
        lv_table_set_row_count(table_pids, 0);
    }
    size_t added = 0;
    while (pid_built_count < pid_target_count && added < kPidListBuildChunk) {
        lv_table_set_row_count(table_pids, pid_built_count + 1);
        const PidReading& r = snap.pids[pid_built_count];
        const PidMeta* meta = pidMetaFor(r.pid);
        char name[40];
        snprintf(name, sizeof(name), "%s", meta ? meta->name_pt : "PID");
        lv_table_set_cell_value(table_pids, static_cast<uint32_t>(pid_built_count), 0, name);
        lv_table_set_cell_value(table_pids, static_cast<uint32_t>(pid_built_count), 1, "--");
        lv_table_set_cell_ctrl(table_pids, static_cast<uint32_t>(pid_built_count), 1,
                               LV_TABLE_CELL_CTRL_TEXT_CROP);
        pid_built_count++;
        added++;
    }
    const size_t update_until = pid_built_count < count ? pid_built_count : count;
    for (size_t i = 0; i < update_until; i++) {
        const PidReading& r = snap.pids[i];
        const char* cur = lv_table_get_cell_value(table_pids, static_cast<uint32_t>(i), 1);
        if (!cur || strcmp(cur, r.text) != 0) {
            lv_table_set_cell_value(table_pids, static_cast<uint32_t>(i), 1, r.text);
        }
    }
}

static void refresh_dtcs(const AppSnapshot& snap) {
    static size_t last = 999;
    if (snap.dtc_count == last) {
        return;
    }
    last = snap.dtc_count;
    lv_obj_clean(list_dtcs);
    if (snap.dtc_count == 0) {
        lv_list_add_text(list_dtcs, "Nenhum código armazenado");
        return;
    }
    for (size_t i = 0; i < snap.dtc_count; i++) {
        char line[96];
        snprintf(line, sizeof(line), "%s — %s", snap.dtcs[i].code, snap.dtcs[i].description);
        lv_list_add_text(list_dtcs, line);
    }
}

void appUiTick() {
    const uint32_t now = millis();
    if (now - last_ui_ms < 200) {
        return;
    }
    last_ui_ms = now;

    // AppSnapshot tem ~8 KB (lista de PIDs); nao colocar na pilha do loopTask.
    static AppSnapshot snap;
    g_app.snapshot(snap);

    char status[160];
    snprintf(status, sizeof(status), "%s\n%s", linkStateText(snap.link_state), snap.status_message);
    lv_label_set_text(lbl_status, status);

    refresh_ble_list(snap);
    refresh_panels(snap);

    char vin_line[32];
    snprintf(vin_line, sizeof(vin_line), "VIN: %s", snap.vin[0] ? snap.vin : "--");
    lv_label_set_text(lbl_vin, vin_line);
    refresh_dtcs(snap);
    refresh_pids_table(snap);

    char adapter[80];
    snprintf(adapter, sizeof(adapter), "Adaptador: %s\n%s", snap.adapter_name[0] ? snap.adapter_name : "--",
             snap.adapter_address);
    lv_label_set_text(lbl_adapter, adapter);
    lv_label_set_text(lbl_sd, snap.sd_present ? "Cartao SD: presente" : "Cartao SD: ausente");

    char proto_line[80];
    snprintf(proto_line, sizeof(proto_line), "Protocolo: %s",
             snap.obd_protocol[0] ? snap.obd_protocol : "--");
    lv_label_set_text(lbl_protocol, proto_line);

    char ecu_line[48];
    snprintf(ecu_line, sizeof(ecu_line), "ECU: %s%s", snap.ecu_responding ? "respondendo" : "sem resposta",
             snap.pid_discovery_fallback ? " (lista padrao)" : "");
    lv_label_set_text(lbl_ecu, ecu_line);

    char raw_line[110];
    snprintf(raw_line, sizeof(raw_line), "Ultima resp.: %s",
             snap.last_obd_raw[0] ? snap.last_obd_raw : "--");
    lv_label_set_text(lbl_obd_raw, raw_line);
}