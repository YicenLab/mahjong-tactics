#include "ui/theme.hpp"
#include "ui/chinese_glyph_ranges.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace mt::ui {

namespace {

ImVec4 hex(uint32_t rgb, float a = 1.0f) {
    return ImVec4(
        static_cast<float>((rgb >> 16) & 0xFF) / 255.0f,
        static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
        static_cast<float>(rgb & 0xFF) / 255.0f,
        a);
}

bool g_system_dark_mode = true;
mt::StealthConfig g_stealth_cfg;

TileVisualStyle resolve_stealth_tile_style(const mt::StealthConfig& cfg) {
    return cfg.tile_style == mt::StealthTileStyle::PlainChinese
               ? TileVisualStyle::StealthChinese
               : TileVisualStyle::StealthMinimal;
}

Palette build_stealth_dark_palette(TileVisualStyle style) {
    Palette p;
    p.is_dark            = true;
    p.stealth_mode       = true;
    p.tile_style         = style;
    p.floating_island_stage = false;

    p.felt_bg            = hex(0x1E1E1E);
    p.felt_inner         = hex(0x222222, 0.96f);
    p.felt_card_bg       = hex(0x252526, 0.96f);
    p.felt_card_hover    = hex(0x2D2D30);
    p.felt_card_active   = hex(0x333337);
    p.felt_hud_bg        = hex(0x252526, 0.88f);
    p.felt_hud_hover     = hex(0x323236, 0.95f);
    p.felt_border        = hex(0x454549, 0.55f);
    p.felt_border_active = hex(0x6D7885, 0.80f);
    p.felt_text_main     = hex(0xCCCCCC);
    p.felt_text_muted    = hex(0x8E9299);

    p.drawer_bg          = hex(0x1E1E1E, 0.98f);
    p.rail_bg            = hex(0x181818);
    p.card_bg            = hex(0x252526);
    p.card_hover         = hex(0x2E2E32);
    p.card_active        = hex(0x37373D);
    p.overlay_scrim      = hex(0x101012, 0.72f);
    p.hairline           = hex(0x3E3E42, 0.65f);
    p.ink_primary        = hex(0xCCCCCC);
    p.ink_secondary      = hex(0x8E9299);

    p.accent_primary     = hex(0x5A6673);
    p.accent_hover       = hex(0x6B7887);
    p.accent_active      = hex(0x4C5763);
    p.accent_ink         = hex(0xECEEF2);

    p.tile_back_rim      = hex(0x252526);
    p.tile_face          = hex(0x252526);
    p.tile_face_dim      = hex(0x1E1E20);
    p.tile_base_3d       = hex(0x252526);
    p.tile_shadow        = hex(0x000000, 0.00f);
    p.tile_border        = hex(0x46464A, 0.90f);
    p.tile_ink_dark      = hex(0xB8B8BC);
    p.tile_ink_red       = hex(0xB08282);
    p.tile_ink_green     = hex(0x7E9C8B);
    p.tile_ink_navy      = hex(0x7F93A8);
    p.tile_ink_highlight = hex(0x252526);

    p.sem_optimal        = hex(0x6C9A7F);
    p.sem_optimal_bg     = hex(0x202C25);
    p.sem_acceptable     = hex(0x738CA6);
    p.sem_accept_bg      = hex(0x212932);
    p.sem_flaw           = hex(0xA69168);
    p.sem_flaw_bg        = hex(0x2D281E);
    p.sem_danger         = hex(0xAD7373);
    p.sem_danger_bg      = hex(0x2E2020);
    p.kb_personal        = hex(0xA69168);
    p.kb_general         = hex(0x738CA6);
    return p;
}

Palette build_stealth_light_palette(TileVisualStyle style) {
    Palette p;
    p.is_dark            = false;
    p.stealth_mode       = true;
    p.tile_style         = style;
    p.floating_island_stage = false;

    p.felt_bg            = hex(0xF7F7F7);
    p.felt_inner         = hex(0xF0F0F0, 0.96f);
    p.felt_card_bg       = hex(0xFFFFFF, 0.98f);
    p.felt_card_hover    = hex(0xF3F4F6);
    p.felt_card_active   = hex(0xE8EAEF);
    p.felt_hud_bg        = hex(0xEFEFEF, 0.90f);
    p.felt_hud_hover     = hex(0xE4E6EA, 0.96f);
    p.felt_border        = hex(0xC8CCD2, 0.85f);
    p.felt_border_active = hex(0x7B8490, 0.85f);
    p.felt_text_main     = hex(0x2E3136);
    p.felt_text_muted    = hex(0x6D727B);

    p.drawer_bg          = hex(0xFAFAFA, 0.99f);
    p.rail_bg            = hex(0xF2F2F2);
    p.card_bg            = hex(0xF3F4F6);
    p.card_hover         = hex(0xE9EBEF);
    p.card_active        = hex(0xDFE2E8);
    p.overlay_scrim      = hex(0x202226, 0.36f);
    p.hairline           = hex(0xD2D5DC, 0.80f);
    p.ink_primary        = hex(0x2E3136);
    p.ink_secondary      = hex(0x6D727B);

    p.accent_primary     = hex(0x5F6975);
    p.accent_hover       = hex(0x505964);
    p.accent_active      = hex(0x434B54);
    p.accent_ink         = hex(0xFAFAFA);

    p.tile_back_rim      = hex(0xFAFAFA);
    p.tile_face          = hex(0xFAFAFA);
    p.tile_face_dim      = hex(0xECEEF1);
    p.tile_base_3d       = hex(0xFAFAFA);
    p.tile_shadow        = hex(0x000000, 0.00f);
    p.tile_border        = hex(0xCFCFD4, 0.95f);
    p.tile_ink_dark      = hex(0x45474C);
    p.tile_ink_red       = hex(0x996B6B);
    p.tile_ink_green     = hex(0x5E7D6B);
    p.tile_ink_navy      = hex(0x5B7087);
    p.tile_ink_highlight = hex(0xFAFAFA);

    p.sem_optimal        = hex(0x4E785F);
    p.sem_optimal_bg     = hex(0xEAF0EC);
    p.sem_acceptable     = hex(0x506B87);
    p.sem_accept_bg      = hex(0xEAEFF4);
    p.sem_flaw           = hex(0x8A754A);
    p.sem_flaw_bg        = hex(0xF3EFE6);
    p.sem_danger         = hex(0x965858);
    p.sem_danger_bg      = hex(0xF4EAEA);
    p.kb_personal        = hex(0x8A754A);
    p.kb_general         = hex(0x506B87);
    return p;
}

Palette build_stealth_palette() {
    const TileVisualStyle style = resolve_stealth_tile_style(g_stealth_cfg);
    return resolve_stealth_is_dark(g_stealth_cfg, g_system_dark_mode)
               ? build_stealth_dark_palette(style)
               : build_stealth_light_palette(style);
}

std::vector<ThemePreset> build_presets() {
    std::vector<ThemePreset> list;

    // 1. 青花曜夜 (Default): Tournament indigo-blue baize + obsidian slate + warm gold
    {
        Palette p;
        p.is_dark            = true;
        p.felt_bg            = hex(0x0F2135);
        p.felt_inner         = hex(0x0A1828, 0.94f);
        p.felt_card_bg       = hex(0x132941, 0.96f);
        p.felt_card_hover    = hex(0x193554);
        p.felt_card_active   = hex(0x1E4066);
        p.felt_hud_bg        = hex(0x091524, 0.78f);
        p.felt_hud_hover     = hex(0x162F4A, 0.95f);
        p.felt_border        = hex(0x7BA4D4, 0.28f);
        p.felt_border_active = hex(0xE4AE45, 0.78f);
        p.felt_text_main     = hex(0xF1F5FA);
        p.felt_text_muted    = hex(0x96B5D6);

        p.drawer_bg          = hex(0x11161F, 0.98f);
        p.rail_bg            = hex(0x0C1017);
        p.card_bg            = hex(0x19212E);
        p.card_hover         = hex(0x222D3E);
        p.card_active        = hex(0x2A384D);
        p.overlay_scrim      = hex(0x050910, 0.78f);
        p.hairline           = hex(0x3D4F68, 0.48f);
        p.ink_primary        = hex(0xEEF2F7);
        p.ink_secondary      = hex(0x9AA9BE);

        p.accent_primary     = hex(0xE4AE45);
        p.accent_hover       = hex(0xF0BF5C);
        p.accent_active      = hex(0xCA9737);
        p.accent_ink         = hex(0x11161F);

        p.tile_back_rim      = hex(0x1F5488);
        p.tile_face          = hex(0xFAFBFD);
        p.tile_face_dim      = hex(0xD0D7E0);
        p.tile_base_3d       = hex(0xCFD6E0);
        p.tile_shadow        = hex(0x000000, 0.32f);

        p.sem_optimal        = hex(0x32AF5A);
        p.sem_optimal_bg     = hex(0x133624);
        p.sem_acceptable     = hex(0x4896FE);
        p.sem_accept_bg      = hex(0x142846);
        p.sem_flaw           = hex(0xE0A42B);
        p.sem_flaw_bg        = hex(0x3D2E14);
        p.sem_danger         = hex(0xF85852);
        p.sem_danger_bg      = hex(0x431B1E);
        p.kb_personal        = hex(0xE8B849);
        p.kb_general         = hex(0x5EACFF);

        list.push_back({"indigo_night", "青花曜夜", "深蓝竞技雀桌 · 曜石复盘抽屉 · 暖金焦点", p});
    }

    // 2. 宣纸茶席 (Light Warm): Song-era paper & tea mat, ultra-comfortable daytime study
    {
        Palette p;
        p.is_dark            = false;
        p.felt_bg            = hex(0xEFE8D9);
        p.felt_inner         = hex(0xE4DBC7, 0.96f);
        p.felt_card_bg       = hex(0xF8F4EC, 0.98f);
        p.felt_card_hover    = hex(0xFFFFFF);
        p.felt_card_active   = hex(0xF3E6D8);
        p.felt_hud_bg        = hex(0xE2D8C4, 0.88f);
        p.felt_hud_hover     = hex(0xD8CCB5, 0.96f);
        p.felt_border        = hex(0x8C7D66, 0.32f);
        p.felt_border_active = hex(0xB83A2A, 0.78f);
        p.felt_text_main     = hex(0x22201C);
        p.felt_text_muted    = hex(0x63594B);

        p.drawer_bg          = hex(0xF8F4EC, 0.99f);
        p.rail_bg            = hex(0xEDE6D7);
        p.card_bg            = hex(0xEFE8DA);
        p.card_hover         = hex(0xE6DDCC);
        p.card_active        = hex(0xDDD1BC);
        p.overlay_scrim      = hex(0x241F18, 0.45f);
        p.hairline           = hex(0xA69882, 0.42f);
        p.ink_primary        = hex(0x1F1D19);
        p.ink_secondary      = hex(0x5E564A);

        p.accent_primary     = hex(0xB83A2A); // Cinnabar seal red
        p.accent_hover       = hex(0xCC4635);
        p.accent_active      = hex(0x9E2F21);
        p.accent_ink         = hex(0xFFFDF8);

        p.tile_back_rim      = hex(0x266B52);
        p.tile_face          = hex(0xFFFFFF);
        p.tile_face_dim      = hex(0xDFD8CA);
        p.tile_base_3d       = hex(0xD4C7AF);
        p.tile_shadow        = hex(0x2A2216, 0.20f);

        p.sem_optimal        = hex(0x1A7F4B);
        p.sem_optimal_bg     = hex(0xDFEFE5);
        p.sem_acceptable     = hex(0x1D63B8);
        p.sem_accept_bg      = hex(0xE0EAF6);
        p.sem_flaw           = hex(0x9E6706);
        p.sem_flaw_bg        = hex(0xF5EAD2);
        p.sem_danger         = hex(0xC62828);
        p.sem_danger_bg      = hex(0xF8E1E1);
        p.kb_personal        = hex(0x9A6300);
        p.kb_general         = hex(0x1A62B5);

        list.push_back({"xuanzhi", "宣纸茶席", "米麻宣纸日间护眼 · 朱砂印章红焦点", p});
    }

    // 3. 胡桃木阁 (Dark Warm): Chengdu walnut parlor + bronze gold
    {
        Palette p;
        p.is_dark            = true;
        p.felt_bg            = hex(0x261C17);
        p.felt_inner         = hex(0x1C1410, 0.94f);
        p.felt_card_bg       = hex(0x31241E, 0.96f);
        p.felt_card_hover    = hex(0x3E2E26);
        p.felt_card_active   = hex(0x49362D);
        p.felt_hud_bg        = hex(0x1A130F, 0.80f);
        p.felt_hud_hover     = hex(0x362821, 0.95f);
        p.felt_border        = hex(0xCFA87C, 0.28f);
        p.felt_border_active = hex(0xDC9E42, 0.78f);
        p.felt_text_main     = hex(0xF6EFE6);
        p.felt_text_muted    = hex(0xC2AC97);

        p.drawer_bg          = hex(0x191411, 0.98f);
        p.rail_bg            = hex(0x130F0D);
        p.card_bg            = hex(0x241D19);
        p.card_hover         = hex(0x302721);
        p.card_active        = hex(0x3B3029);
        p.overlay_scrim      = hex(0x0E0906, 0.78f);
        p.hairline           = hex(0x695446, 0.48f);
        p.ink_primary        = hex(0xF4ECE2);
        p.ink_secondary      = hex(0xB8A390);

        p.accent_primary     = hex(0xDC9E42);
        p.accent_hover       = hex(0xEAAF54);
        p.accent_active      = hex(0xC28833);
        p.accent_ink         = hex(0x1A130F);

        p.tile_back_rim      = hex(0x7A3826);
        p.tile_face          = hex(0xFBF6EC);
        p.tile_face_dim      = hex(0xD9CFC0);
        p.tile_base_3d       = hex(0xD6C4A8);
        p.tile_shadow        = hex(0x000000, 0.34f);

        p.sem_optimal        = hex(0x38A866);
        p.sem_optimal_bg     = hex(0x183424);
        p.sem_acceptable     = hex(0x5299F2);
        p.sem_accept_bg      = hex(0x19293D);
        p.sem_flaw           = hex(0xE2A434);
        p.sem_flaw_bg        = hex(0x3B2B14);
        p.sem_danger         = hex(0xF25F58);
        p.sem_danger_bg      = hex(0x411C1B);
        p.kb_personal        = hex(0xE5B24C);
        p.kb_general         = hex(0x63ABFA);

        list.push_back({"walnut", "胡桃木阁", "成都茶馆深胡桃暖棕 · 赤铜金焦点", p});
    }

    // 4. 青岚浅黛 (Light Cool): Crisp modern slate-mist desktop software aesthetic
    {
        Palette p;
        p.is_dark            = false;
        p.felt_bg            = hex(0xE3EBEF);
        p.felt_inner         = hex(0xD6E1E7, 0.96f);
        p.felt_card_bg       = hex(0xF6F9FA, 0.98f);
        p.felt_card_hover    = hex(0xFFFFFF);
        p.felt_card_active   = hex(0xDCEAE8);
        p.felt_hud_bg        = hex(0xD2DFE6, 0.88f);
        p.felt_hud_hover     = hex(0xC5D5DF, 0.96f);
        p.felt_border        = hex(0x6A8294, 0.30f);
        p.felt_border_active = hex(0x1B6B63, 0.78f);
        p.felt_text_main     = hex(0x16212B);
        p.felt_text_muted    = hex(0x4E6070);

        p.drawer_bg          = hex(0xF6F9FA, 0.99f);
        p.rail_bg            = hex(0xEAF0F3);
        p.card_bg            = hex(0xE7EEF2);
        p.card_hover         = hex(0xDCE6EC);
        p.card_active        = hex(0xD0DEE6);
        p.overlay_scrim      = hex(0x0E1A24, 0.44f);
        p.hairline           = hex(0x94A7B5, 0.42f);
        p.ink_primary        = hex(0x15202B);
        p.ink_secondary      = hex(0x4F6070);

        p.accent_primary     = hex(0x1B6B63); // Deep celadon teal
        p.accent_hover       = hex(0x237F76);
        p.accent_active      = hex(0x145750);
        p.accent_ink         = hex(0xFFFFFF);

        p.tile_back_rim      = hex(0x256670);
        p.tile_face          = hex(0xFFFFFF);
        p.tile_face_dim      = hex(0xD5DFE6);
        p.tile_base_3d       = hex(0xC8D3DC);
        p.tile_shadow        = hex(0x10202C, 0.18f);

        p.sem_optimal        = hex(0x1A7F4B);
        p.sem_optimal_bg     = hex(0xDDF0E5);
        p.sem_acceptable     = hex(0x1C64B8);
        p.sem_accept_bg      = hex(0xDFEAF7);
        p.sem_flaw           = hex(0xA16608);
        p.sem_flaw_bg        = hex(0xF4E9D2);
        p.sem_danger         = hex(0xC9302C);
        p.sem_danger_bg      = hex(0xF8E2E2);
        p.kb_personal        = hex(0x9A6300);
        p.kb_general         = hex(0x1C64B8);

        list.push_back({"qinglan", "青岚浅黛", "极简浅灰蓝现代分析风 · 青黛绿焦点", p});
    }

    // 5. 翡翠雀桌 (Classic Dark Green): Traditional deep emerald cloth
    {
        Palette p;
        p.is_dark            = true;
        p.felt_bg            = hex(0x12362C);
        p.felt_inner         = hex(0x0E2C24, 0.94f);
        p.felt_card_bg       = hex(0x102F26, 0.96f);
        p.felt_card_hover    = hex(0x184135);
        p.felt_card_active   = hex(0x1D4C3E);
        p.felt_hud_bg        = hex(0x0A211A, 0.78f);
        p.felt_hud_hover     = hex(0x153B30, 0.95f);
        p.felt_border        = hex(0xC7A35B, 0.30f);
        p.felt_border_active = hex(0xD8AB50, 0.78f);
        p.felt_text_main     = hex(0xF3F1E8);
        p.felt_text_muted    = hex(0x9EC6B7);

        p.drawer_bg          = hex(0x141920, 0.98f);
        p.rail_bg            = hex(0x0F141A);
        p.card_bg            = hex(0x1C232D);
        p.card_hover         = hex(0x242E3B);
        p.card_active        = hex(0x2C3848);
        p.overlay_scrim      = hex(0x060E0B, 0.76f);
        p.hairline           = hex(0x364454, 0.50f);
        p.ink_primary        = hex(0xECF0F5);
        p.ink_secondary      = hex(0xA0AFC2);

        p.accent_primary     = hex(0xD8AB50);
        p.accent_hover       = hex(0xE9BE63);
        p.accent_active      = hex(0xC29642);
        p.accent_ink         = hex(0x161B18);

        p.tile_back_rim      = hex(0x1E7A56);
        p.tile_face          = hex(0xFAF6EE);
        p.tile_face_dim      = hex(0xD1CCC2);
        p.tile_base_3d       = hex(0xD4C9B2);
        p.tile_shadow        = hex(0x000000, 0.28f);

        p.sem_optimal        = hex(0x2EA043);
        p.sem_optimal_bg     = hex(0x183A25);
        p.sem_acceptable     = hex(0x388BFD);
        p.sem_accept_bg      = hex(0x152841);
        p.sem_flaw           = hex(0xD29922);
        p.sem_flaw_bg        = hex(0x3B2D13);
        p.sem_danger         = hex(0xF85149);
        p.sem_danger_bg      = hex(0x411A1B);
        p.kb_personal        = hex(0xE3B341);
        p.kb_general         = hex(0x58A6FF);

        list.push_back({"emerald", "翡翠雀桌", "经典深翡翠绒布 · 暖金焦点", p});
    }

    // 6. 墨蓝夜航 (Winc Ink Blue): Minimalist Winc dark ink-blue frame + floating island stage
    {
        Palette p;
        p.is_dark            = true;
        p.floating_island_stage = true;
        p.stage_frame_bg     = hex(0x101114);
        p.stage_grad_top     = hex(0x1C2029);
        p.stage_grad_bottom  = hex(0x14171D);

        p.felt_bg            = hex(0x181A1E);
        p.felt_inner         = hex(0x121419, 0.94f);
        p.felt_card_bg       = hex(0x1B1E25, 0.96f);
        p.felt_card_hover    = hex(0x222630);
        p.felt_card_active   = hex(0x21365A);
        p.felt_hud_bg        = hex(0x121419, 0.86f);
        p.felt_hud_hover     = hex(0x21242C, 0.96f);
        p.felt_border        = hex(0x3B4252, 0.52f);
        p.felt_border_active = hex(0x548AF7, 0.85f);
        p.felt_text_main     = hex(0xDFE1E5);
        p.felt_text_muted    = hex(0x8C9098);

        p.drawer_bg          = hex(0x14161A, 0.99f);
        p.rail_bg            = hex(0x101114);
        p.card_bg            = hex(0x181A1E);
        p.card_hover         = hex(0x212328);
        p.card_active        = hex(0x214283, 0.72f);
        p.overlay_scrim      = hex(0x090A0D, 0.78f);
        p.hairline           = hex(0x343944, 0.56f);
        p.ink_primary        = hex(0xDFE1E5);
        p.ink_secondary      = hex(0x8C9098);

        p.accent_primary     = hex(0x3E79EE);
        p.accent_hover       = hex(0x548AF7);
        p.accent_active      = hex(0x2F65D4);
        p.accent_ink         = hex(0xF8FAFF);

        p.tile_back_rim      = hex(0x3C72D8);          // Winc 清蓝瓷背顶边
        p.tile_face          = hex(0x243148);          // 深海墨蓝瓷质牌面（清晰浮于 #14171D~#1C2029 舞台之上）
        p.tile_face_dim      = hex(0x1A2334);          // 暗淡态（4选1非候选/已选满4张）
        p.tile_base_3d       = hex(0x151E2E);          // 牌底3D暗部厚边
        p.tile_shadow        = hex(0x060910, 0.55f);   // 深墨投影
        p.tile_border        = hex(0x527EC9, 0.48f);   // Winc 墨蓝细描边，防边缘融入深色舞台
        p.tile_ink_dark      = hex(0xEDF2FA);          // 冰白万字数字（高对比）
        p.tile_ink_red       = hex(0xFF7B86);          // 珊瑚朱红（万/红筒/红条）
        p.tile_ink_green     = hex(0x63D992);          // 翡翠薄荷绿（条子/绿筒）
        p.tile_ink_navy      = hex(0x72AEFF);          // 晴空天蓝（蓝筒/九条蓝竹）
        p.tile_ink_highlight = hex(0x243148);          // 与暗色牌面一致的内圈底色（保证一筒六瓣绿花与竹节刻痕高对比）

        p.sem_optimal        = hex(0x5FB865);
        p.sem_optimal_bg     = hex(0x172D1C);
        p.sem_acceptable     = hex(0x548AF7);
        p.sem_accept_bg      = hex(0x172742);
        p.sem_flaw           = hex(0xF2C55C);
        p.sem_flaw_bg        = hex(0x382E16);
        p.sem_danger         = hex(0xF75464);
        p.sem_danger_bg      = hex(0x3E1B21);
        p.kb_personal        = hex(0xD6AE58);
        p.kb_general         = hex(0x56A8F5);

        list.push_back({"ink_blue", "墨蓝夜航", "Winc 极简浮岛墨蓝 · 清蓝焦点 · 沉稳护眼", p});
    }

    // 7. 幕紫烟霞 (Winc Dusk Violet): Slate-violet floating island + soft lavender-purple focal tone
    {
        Palette p;
        p.is_dark            = true;
        p.floating_island_stage = true;
        p.stage_frame_bg     = hex(0x1B1D24);
        p.stage_grad_top     = hex(0x2A2B38);
        p.stage_grad_bottom  = hex(0x20222C);

        p.felt_bg            = hex(0x252732);
        p.felt_inner         = hex(0x1D1F28, 0.94f);
        p.felt_card_bg       = hex(0x282B36, 0.96f);
        p.felt_card_hover    = hex(0x313443);
        p.felt_card_active   = hex(0x3F3952);
        p.felt_hud_bg        = hex(0x1C1E26, 0.86f);
        p.felt_hud_hover     = hex(0x2E313E, 0.96f);
        p.felt_border        = hex(0x5B5773, 0.46f);
        p.felt_border_active = hex(0xC678DD, 0.84f);
        p.felt_text_main     = hex(0xE2E4EC);
        p.felt_text_muted    = hex(0x989DB0);

        p.drawer_bg          = hex(0x20222B, 0.99f);
        p.rail_bg            = hex(0x1A1C23);
        p.card_bg            = hex(0x272A35);
        p.card_hover         = hex(0x313544);
        p.card_active        = hex(0x413954);
        p.overlay_scrim      = hex(0x101118, 0.78f);
        p.hairline           = hex(0x484A5E, 0.52f);
        p.ink_primary        = hex(0xDCDEE8);
        p.ink_secondary      = hex(0x969CAF);

        p.accent_primary     = hex(0xB47CE4);
        p.accent_hover       = hex(0xC692F0);
        p.accent_active      = hex(0x9E64CF);
        p.accent_ink         = hex(0x171420);

        p.tile_back_rim      = hex(0x694A8E);
        p.tile_face          = hex(0xF1F2F7);
        p.tile_face_dim      = hex(0xC0C3CF);
        p.tile_base_3d       = hex(0xC4C6D3);
        p.tile_shadow        = hex(0x0C0B14, 0.40f);

        p.sem_optimal        = hex(0x98C379);
        p.sem_optimal_bg     = hex(0x213225);
        p.sem_acceptable     = hex(0x61AFEF);
        p.sem_accept_bg      = hex(0x1E2E40);
        p.sem_flaw           = hex(0xE5C07B);
        p.sem_flaw_bg        = hex(0x3A311E);
        p.sem_danger         = hex(0xE06C75);
        p.sem_danger_bg      = hex(0x3E2328);
        p.kb_personal        = hex(0xE5C07B);
        p.kb_general         = hex(0x61AFEF);

        list.push_back({"dusk_violet", "幕紫烟霞", "Winc 暮紫浮岛灰蓝 · 紫韵焦点 · 柔和对比", p});
    }

    // 8. 潜影隐墨 (Stealth Adaptive): Auto-adapts to dark/light host backdrop with low-contrast minimal or plain-Chinese tiles
    list.push_back({"stealth", "潜影隐墨", "自适应深浅背景 · 半透明隐身 · 低饱和/纯中文牌面", build_stealth_palette()});

    return list;
}

std::vector<ThemePreset>& presets_storage() {
    static std::vector<ThemePreset> s = build_presets();
    return s;
}

std::string g_active_theme_id = "indigo_night";
Palette g_palette = presets_storage().front().palette;
Fonts g_fonts;
float g_ui_scale = 1.0f;

void refresh_stealth_preset() {
    const Palette stealth_pal = build_stealth_palette();
    for (auto& preset : presets_storage()) {
        if (preset.id == "stealth") {
            preset.palette = stealth_pal;
            break;
        }
    }
    if (g_active_theme_id == "stealth") {
        g_palette = stealth_pal;
        apply_game_theme();
    }
}

} // namespace

const Palette& palette() { return g_palette; }
const std::string& current_theme_id() { return g_active_theme_id; }
const std::vector<ThemePreset>& list_themes() { return presets_storage(); }
Fonts& fonts() { return g_fonts; }
float ui_scale() { return g_ui_scale; }

bool resolve_stealth_is_dark(const mt::StealthConfig& cfg, bool system_dark) {
    switch (cfg.tone_mode) {
        case mt::StealthToneMode::Dark:  return true;
        case mt::StealthToneMode::Light: return false;
        case mt::StealthToneMode::Auto:  return system_dark;
    }
    return system_dark;
}

void set_system_dark_mode(bool is_dark) {
    if (g_system_dark_mode == is_dark) return;
    g_system_dark_mode = is_dark;
    refresh_stealth_preset();
}

void apply_stealth_config(const mt::StealthConfig& cfg) {
    g_stealth_cfg = cfg;
    refresh_stealth_preset();
}

void set_theme(const std::string& theme_id) {
    if (theme_id == "stealth") {
        g_active_theme_id = "stealth";
        refresh_stealth_preset();
        return;
    }
    for (const auto& preset : presets_storage()) {
        if (preset.id == theme_id) {
            g_active_theme_id = preset.id;
            g_palette = preset.palette;
            apply_game_theme();
            return;
        }
    }
    // Fallback to default Indigo Night
    g_active_theme_id = presets_storage().front().id;
    g_palette = presets_storage().front().palette;
    apply_game_theme();
}

void apply_game_theme() {
    if (ImGui::GetCurrentContext() == nullptr) return;
    ImGuiStyle& st = ImGui::GetStyle();
    const auto& p = g_palette;
    float s = std::clamp(g_ui_scale, 0.90f, 1.50f);

    st.WindowPadding = ImVec2(16.0f * s, 16.0f * s);
    st.FramePadding = ImVec2(12.0f * s, 8.0f * s);
    st.ItemSpacing = ImVec2(10.0f * s, 10.0f * s);
    st.ItemInnerSpacing = ImVec2(8.0f * s, 6.0f * s);
    st.ScrollbarSize = std::ceil(11.0f * s);
    st.GrabMinSize = 10.0f * s;

    st.WindowRounding = 0.0f;
    st.ChildRounding = p.stealth_mode ? 6.0f : 12.0f;
    st.FrameRounding = p.stealth_mode ? 4.0f : 8.0f;
    st.PopupRounding = p.stealth_mode ? 6.0f : 12.0f;
    st.ScrollbarRounding = p.stealth_mode ? 4.0f : 8.0f;
    st.GrabRounding = p.stealth_mode ? 4.0f : 8.0f;
    st.TabRounding = p.stealth_mode ? 4.0f : 8.0f;

    st.WindowBorderSize = 0.0f;
    st.ChildBorderSize = 0.0f;
    st.FrameBorderSize = (p.stealth_mode || !p.is_dark) ? 1.0f : 0.0f;
    st.PopupBorderSize = 1.0f;

    ImVec4* c = st.Colors;
    c[ImGuiCol_Text]                 = p.ink_primary;
    c[ImGuiCol_TextDisabled]         = p.ink_secondary;
    c[ImGuiCol_WindowBg]             = p.felt_bg;
    c[ImGuiCol_ChildBg]              = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_PopupBg]              = p.drawer_bg;
    c[ImGuiCol_Border]               = p.hairline;
    c[ImGuiCol_FrameBg]              = p.card_bg;
    c[ImGuiCol_FrameBgHovered]       = p.card_hover;
    c[ImGuiCol_FrameBgActive]        = p.card_active;
    c[ImGuiCol_Button]               = p.card_bg;
    c[ImGuiCol_ButtonHovered]        = p.card_hover;
    c[ImGuiCol_ButtonActive]         = p.card_active;
    c[ImGuiCol_Header]               = p.card_bg;
    c[ImGuiCol_HeaderHovered]        = p.card_hover;
    c[ImGuiCol_HeaderActive]         = p.card_active;
    c[ImGuiCol_Separator]            = p.hairline;
    c[ImGuiCol_ScrollbarBg]          = p.is_dark ? ImVec4(0.04f, 0.05f, 0.08f, 0.35f) : ImVec4(0, 0, 0, 0.05f);
    c[ImGuiCol_ScrollbarGrab]        = p.is_dark ? ImVec4(0.35f, 0.42f, 0.52f, 0.62f) : ImVec4(0.42f, 0.46f, 0.50f, 0.40f);
    c[ImGuiCol_ScrollbarGrabHovered] = p.is_dark ? ImVec4(0.46f, 0.54f, 0.65f, 0.85f) : ImVec4(0.35f, 0.39f, 0.43f, 0.62f);
    c[ImGuiCol_ScrollbarGrabActive]  = p.accent_primary;
    c[ImGuiCol_CheckMark]            = p.accent_primary;
    c[ImGuiCol_SliderGrab]           = p.accent_primary;
    c[ImGuiCol_SliderGrabActive]     = p.accent_hover;
    c[ImGuiCol_TableHeaderBg]        = p.rail_bg;
    c[ImGuiCol_TableRowBg]           = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_TableRowBgAlt]        = p.is_dark ? ImVec4(1, 1, 1, 0.025f) : ImVec4(0, 0, 0, 0.028f);
    c[ImGuiCol_TableBorderLight]     = ImVec4(p.hairline.x, p.hairline.y, p.hairline.z, 0.32f);
    c[ImGuiCol_TableBorderStrong]    = p.hairline;
}

namespace {

std::string path_utf8(const std::filesystem::path& p) {
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

void add_utf8_text_from_dirs(ImFontGlyphRangesBuilder& builder, const std::vector<std::filesystem::path>& dirs) {
    std::error_code ec;
    for (const auto& dir : dirs) {
        if (dir.empty() || !std::filesystem::exists(dir, ec)) continue;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(dir, ec)) {
            if (ec) break;
            if (!entry.is_regular_file(ec) || entry.path().extension() != ".md") continue;
            std::string fn = path_utf8(entry.path().filename());
            if (!fn.empty()) builder.AddText(fn.c_str());

            std::ifstream ifs(entry.path(), std::ios::binary);
            if (!ifs.is_open()) continue;
            std::ostringstream oss;
            oss << ifs.rdbuf();
            std::string txt = oss.str();
            if (!txt.empty()) builder.AddText(txt.c_str());
        }
    }
}

bool decode_utf8_next(const std::string& s, size_t& i, uint32_t& cp) {
    if (i >= s.size()) return false;
    unsigned char c = static_cast<unsigned char>(s[i]);
    if (c < 0x80) {
        cp = c;
        i += 1;
        return true;
    } else if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) {
        cp = ((c & 0x1F) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3F);
        i += 2;
        return true;
    } else if ((c & 0xF0) == 0xE0 && i + 2 < s.size()) {
        cp = ((c & 0x0F) << 12) |
             ((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 6) |
             (static_cast<unsigned char>(s[i + 2]) & 0x3F);
        i += 3;
        return true;
    } else if ((c & 0xF8) == 0xF0 && i + 3 < s.size()) {
        cp = ((c & 0x07) << 18) |
             ((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 12) |
             ((static_cast<unsigned char>(s[i + 2]) & 0x3F) << 6) |
             (static_cast<unsigned char>(s[i + 3]) & 0x3F);
        i += 4;
        return true;
    }
    i += 1;
    cp = '?';
    return true;
}

bool font_missing_any_glyph(ImFont* f, const std::string& utf8_text) {
    if (!f || !f->IsLoaded()) return false;
    size_t i = 0;
    uint32_t cp = 0;
    while (decode_utf8_next(utf8_text, i, cp)) {
        if (cp < 0x20 || cp == 0x7F || cp == 0xFEFF) continue; // control / BOM
        if (cp > 0xFFFF) continue; // BMP ImWchar16 limit
        if (f->FindGlyphNoFallback(static_cast<ImWchar>(cp)) == nullptr) {
            return true;
        }
    }
    return false;
}

} // namespace

bool fonts_missing_glyphs_in_dirs(const std::vector<std::filesystem::path>& dirs) {
    ImFont* check_fonts[4] = {g_fonts.body, g_fonts.bold, g_fonts.heading, g_fonts.small};
    std::error_code ec;
    for (const auto& dir : dirs) {
        if (dir.empty() || !std::filesystem::exists(dir, ec)) continue;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(dir, ec)) {
            if (ec) break;
            if (!entry.is_regular_file(ec) || entry.path().extension() != ".md") continue;
            std::string fn = path_utf8(entry.path().filename());
            std::ifstream ifs(entry.path(), std::ios::binary);
            std::string txt;
            if (ifs.is_open()) {
                std::ostringstream oss;
                oss << ifs.rdbuf();
                txt = oss.str();
            }
            for (ImFont* f : check_fonts) {
                if (font_missing_any_glyph(f, fn) || font_missing_any_glyph(f, txt)) {
                    return true;
                }
            }
        }
    }
    return false;
}

namespace {

bool is_font_file(const std::filesystem::path& path) {
    std::error_code ec;
    return std::filesystem::is_regular_file(path, ec);
}

FontSources bundled_faces(const std::filesystem::path& dir) {
    if (dir.empty()) return {};
    auto regular = dir / "TacticsSansSC-Regular.otf";
    if (!is_font_file(regular)) return {};
    auto bold = dir / "TacticsSansSC-Bold.otf";
    return {regular, is_font_file(bold) ? bold : regular};
}

FontSources system_faces() {
#ifdef _WIN32
    const char* reg_candidates[] = {
        "C:\\Windows\\Fonts\\msyh.ttc",
        "C:\\Windows\\Fonts\\Deng.ttf",
        "C:\\Windows\\Fonts\\simhei.ttf"
    };
    const char* bold_candidates[] = {
        "C:\\Windows\\Fonts\\msyhbd.ttc",
        "C:\\Windows\\Fonts\\Dengb.ttf",
        "C:\\Windows\\Fonts\\msyh.ttc",
        "C:\\Windows\\Fonts\\simhei.ttf"
    };
#elif defined(__APPLE__)
    const char* reg_candidates[] = {
        "/System/Library/Fonts/PingFang.ttc",
        "/System/Library/Fonts/STHeiti Medium.ttc",
        "/System/Library/Fonts/Hiragino Sans GB.ttc"
    };
    const char* bold_candidates[] = {
        "/System/Library/Fonts/PingFang.ttc",
        "/System/Library/Fonts/STHeiti Medium.ttc",
        "/System/Library/Fonts/Hiragino Sans GB.ttc"
    };
#else
    const char* reg_candidates[] = {
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc",
        "/usr/share/fonts/truetype/wqy/wqy-microhei.ttc"
    };
    const char* bold_candidates[] = {
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc",
        "/usr/share/fonts/noto-cjk/NotoSansCJK-Bold.ttc",
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc"
    };
#endif
    FontSources paths;
    for (const char* p : reg_candidates) {
        if (is_font_file(p)) { paths.regular = p; break; }
    }
    if (paths.regular.empty()) return {};
    paths.bold = paths.regular;
    for (const char* p : bold_candidates) {
        if (is_font_file(p)) { paths.bold = p; break; }
    }
    return paths;
}

FontSources choose_faces(const std::filesystem::path& dir, FontProfile profile) {
    if (profile == FontProfile::Mobile4096) {
        auto bundled = bundled_faces(dir);
        return bundled.regular.empty() ? system_faces() : bundled;
    }
    auto system = system_faces();
    return system.regular.empty() ? bundled_faces(dir) : system;
}

} // namespace

FontSources load_chinese_fonts(float total_scale, const std::vector<std::filesystem::path>& extra_scan_dirs,
                               const std::filesystem::path& bundled_font_dir, FontProfile profile) {
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();
    const bool mobile = profile == FontProfile::Mobile4096;
    // Use one capped size for native widgets and manual DrawList text, so their measurements agree.
    const float s = std::clamp(total_scale, 0.85f, mobile ? 1.45f : 2.20f);
    g_ui_scale = s;
    io.Fonts->TexDesiredWidth = (!mobile && s > 1.15f) ? 8192 : 4096;
    const FontSources paths = choose_faces(bundled_font_dir, profile);
    if (paths.regular.empty()) {
        g_fonts.body = io.Fonts->AddFontDefault();
        g_fonts.bold = g_fonts.body;
        g_fonts.heading = g_fonts.body;
        g_fonts.display = g_fonts.body;
        g_fonts.small = g_fonts.body;
        g_fonts.tile_large = g_fonts.body;
        g_fonts.tile_mini = g_fonts.body;
        io.FontDefault = g_fonts.body;
        return paths;
    }

    static ImVector<ImWchar> s_body_ranges;
    static ImVector<ImWchar> s_common_ranges;
    static ImVector<ImWchar> s_display_ranges;
    static ImVector<ImWchar> s_tile_ranges;
    s_body_ranges.clear();
    s_common_ranges.clear();
    s_display_ranges.clear();
    s_tile_ranges.clear();

    // Verified symbols (100% present in msyh.ttc & msyhbd.ttc) + extra mahjong/theme/post-GB2312 colloquial chars
    static constexpr const char* kVerifiedExtras =
        "·•—…→←↑↓★☆×÷±≤≥≠≈°℃‰△▲●○√◆◇■□"
        "①②③④⑤⑥⑦⑧⑨⑩"
        "、，。！？；：（）【】《》“”‘’「」『』〔〕～￥"
        "単岚幺曜瑕翡耦萬騎黛弈阱浏铳尴尬癞阈"
        "啰懵怼哒喽呗飙靓炫囧咦嗨喔噢嘞咧咯呐嘛嗯啥咋咱"
        "口诀抽屉模拟综合频率逻辑清晰引擎契约鉴权令牌";

    {
        ImFontGlyphRangesBuilder b;
        b.AddRanges(io.Fonts->GetGlyphRangesChineseSimplifiedCommon());
        b.AddRanges(kGb2312Level1Ranges); // All 3,755 primary Simplified Chinese chars (99.9% UI & notes)
        b.AddText(kVerifiedExtras);
        // The fixed mobile atlas is for shipped text; arbitrary external note
        // directories cannot be allowed to grow its texture without bound.
        if (!mobile) add_utf8_text_from_dirs(b, extra_scan_dirs);
        b.BuildRanges(&s_common_ranges);

        // Body font (used for AI Coach streaming, Coach Drawer prose, Memory Dojo, Table Audit, inputs)
        // additionally includes all 3,008 GB2312 Level-2 chars -> full 6,763-character GB2312 coverage
        // while keeping the GPU texture atlas half the size!
        b.AddRanges(kGb2312Level2Ranges);
        b.BuildRanges(&s_body_ranges);
    }
    {
        ImFontGlyphRangesBuilder b;
        b.AddRanges(io.Fonts->GetGlyphRangesDefault());
        b.AddText("雀理破局·牌效精算与博弈进阶");
        b.BuildRanges(&s_display_ranges);
    }
    {
        ImFontGlyphRangesBuilder b;
        b.AddRanges(io.Fonts->GetGlyphRangesDefault());
        b.AddText("一二三四五六七八九万筒条缺摸最优你选高危");
        b.BuildRanges(&s_tile_ranges);
    }

    ImFontConfig cfg;
    cfg.OversampleH = 1;
    cfg.OversampleV = 1;
    cfg.PixelSnapH = true;

    const std::string regular = path_utf8(paths.regular);
    const std::string bold = path_utf8(paths.bold);
    const auto add = [&](const std::string& path, float base_size, const ImVector<ImWchar>& ranges) {
        return io.Fonts->AddFontFromFileTTF(path.c_str(), std::round(base_size * s), &cfg, ranges.Data);
    };
    g_fonts.body       = add(regular, 19.0f, s_body_ranges);
    g_fonts.bold       = add(bold,    19.0f, s_common_ranges);
    g_fonts.heading    = add(bold,    25.0f, s_common_ranges);
    g_fonts.display    = add(bold,    40.0f, s_display_ranges);
    g_fonts.small      = add(regular, 16.0f, s_common_ranges);
    g_fonts.tile_large = add(bold,    26.0f, s_tile_ranges);
    g_fonts.tile_mini  = add(bold,    15.0f, s_tile_ranges);
    io.FontDefault = g_fonts.body;
    return paths;
}

void draw_icon_gear(ImDrawList* dl, ImVec2 center, float r, ImU32 col) {
    dl->AddCircle(center, r * 0.44f, col, 16, 1.8f);
    dl->AddCircle(center, r * 0.78f, col, 16, 1.6f);
    for (int i = 0; i < 8; ++i) {
        float ang = i * 3.14159265f * 0.25f;
        ImVec2 p1(center.x + std::cos(ang) * r * 0.74f, center.y + std::sin(ang) * r * 0.74f);
        ImVec2 p2(center.x + std::cos(ang) * r * 1.05f, center.y + std::sin(ang) * r * 1.05f);
        dl->AddLine(p1, p2, col, 2.0f);
    }
}

void draw_icon_back(ImDrawList* dl, ImVec2 center, float size, ImU32 col) {
    float h = size * 0.45f;
    ImVec2 p1(center.x + h * 0.5f, center.y - h);
    ImVec2 p2(center.x - h * 0.5f, center.y);
    ImVec2 p3(center.x + h * 0.5f, center.y + h);
    dl->AddLine(p1, p2, col, 2.0f);
    dl->AddLine(p2, p3, col, 2.0f);
}

void draw_icon_star(ImDrawList* dl, ImVec2 center, float r, ImU32 col, bool filled) {
    ImVec2 pts[10];
    for (int i = 0; i < 10; ++i) {
        float ang = -3.14159265f * 0.5f + i * 3.14159265f / 5.0f;
        float rad = (i % 2 == 0) ? r : r * 0.46f;
        pts[i] = ImVec2(center.x + std::cos(ang) * rad, center.y + std::sin(ang) * rad);
    }
    if (filled) {
        for (int i = 0; i < 5; ++i) {
            dl->AddTriangleFilled(center, pts[i * 2], pts[i * 2 + 1], col);
            dl->AddTriangleFilled(center, pts[i * 2 + 1], pts[(i * 2 + 2) % 10], col);
        }
    } else {
        dl->AddPolyline(pts, 10, col, ImDrawFlags_Closed, 1.6f);
    }
}

void draw_icon_warn(ImDrawList* dl, ImVec2 center, float r, ImU32 col) {
    ImVec2 top(center.x, center.y - r);
    ImVec2 bl(center.x - r * 0.92f, center.y + r * 0.78f);
    ImVec2 br(center.x + r * 0.92f, center.y + r * 0.78f);
    dl->AddTriangle(top, br, bl, col, 1.8f);
    dl->AddLine(ImVec2(center.x, center.y - r * 0.35f), ImVec2(center.x, center.y + r * 0.22f), col, 1.8f);
    dl->AddCircleFilled(ImVec2(center.x, center.y + r * 0.50f), 1.3f, col);
}

void draw_icon_check(ImDrawList* dl, ImVec2 center, float r, ImU32 col) {
    ImVec2 p1(center.x - r * 0.75f, center.y + r * 0.05f);
    ImVec2 p2(center.x - r * 0.15f, center.y + r * 0.65f);
    ImVec2 p3(center.x + r * 0.85f, center.y - r * 0.55f);
    dl->AddLine(p1, p2, col, 2.2f);
    dl->AddLine(p2, p3, col, 2.2f);
}

void draw_pill_badge(const char* text, ImVec4 accent_col, float bg_alpha) {
    ImFont* f = fonts().small ? fonts().small : ImGui::GetFont();
    ImGui::PushFont(f);
    ImVec2 ts = ImGui::CalcTextSize(text);
    ImVec2 pad(8.0f, 3.0f);
    ImVec2 pos = ImGui::GetCursorScreenPos();
    ImVec2 sz(ts.x + pad.x * 2.0f, ts.y + pad.y * 2.0f);

    ImGui::Dummy(sz);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec4 bg = accent_col;
    bg.w = bg_alpha;
    dl->AddRectFilled(pos, ImVec2(pos.x + sz.x, pos.y + sz.y), ImGui::ColorConvertFloat4ToU32(bg), sz.y * 0.5f);
    dl->AddText(ImVec2(pos.x + pad.x, pos.y + pad.y), ImGui::ColorConvertFloat4ToU32(accent_col), text);
    ImGui::PopFont();
}

void draw_stage_backdrop(ImDrawList* dl, ImVec2 pos, ImVec2 size, float inset, float rounding) {
    if (!dl || !g_palette.floating_island_stage ||
        size.x <= inset * 2.0f + 8.0f || size.y <= inset * 2.0f + 8.0f) {
        return;
    }

    const ImVec2 full1(pos.x + size.x, pos.y + size.y);
    dl->AddRectFilled(pos, full1, ImGui::ColorConvertFloat4ToU32(g_palette.stage_frame_bg));

    const ImVec2 p0(pos.x + inset, pos.y + inset);
    const ImVec2 p1(full1.x - inset, full1.y - inset);
    const float span_x = std::max(1.0f, p1.x - p0.x);
    const float span_y = std::max(1.0f, p1.y - p0.y);

    const int vtx_start = dl->VtxBuffer.Size;
    dl->AddRectFilled(p0, p1, 0xFFFFFFFFu, rounding);
    const int vtx_end = dl->VtxBuffer.Size;

    const ImVec4& top = g_palette.stage_grad_top;
    const ImVec4& bot = g_palette.stage_grad_bottom;
    for (int i = vtx_start; i < vtx_end; ++i) {
        ImDrawVert& v = dl->VtxBuffer[i];
        const float ty = std::clamp((v.pos.y - p0.y) / span_y, 0.0f, 1.0f);
        const float cx = 1.0f - std::abs(((v.pos.x - p0.x) / span_x) * 2.0f - 1.0f);
        const float lift = cx * 0.014f;
        const float a = static_cast<float>((v.col & IM_COL32_A_MASK) >> IM_COL32_A_SHIFT) / 255.0f;
        const ImVec4 c(
            std::clamp(top.x + (bot.x - top.x) * ty + lift, 0.0f, 1.0f),
            std::clamp(top.y + (bot.y - top.y) * ty + lift, 0.0f, 1.0f),
            std::clamp(top.z + (bot.z - top.z) * ty + lift * 1.15f, 0.0f, 1.0f),
            a);
        v.col = ImGui::ColorConvertFloat4ToU32(c);
    }

    dl->AddLine(ImVec2(p0.x + rounding, p0.y + 1.0f),
                ImVec2(p1.x - rounding, p0.y + 1.0f),
                ImGui::ColorConvertFloat4ToU32(ImVec4(1.0f, 1.0f, 1.0f, 0.045f)), 1.0f);
    dl->AddRect(p0, p1, ImGui::ColorConvertFloat4ToU32(g_palette.felt_border), rounding, 0, 1.0f);
}

} // namespace mt::ui
