#include <Geode/Geode.hpp>
#include <Geode/modify/CCScheduler.hpp>
#include <Geode/ui/OverlayManager.hpp>

#ifdef GEODE_IS_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#endif

#include <climits>
#include <string_view>

using namespace geode::prelude;

namespace {
    // Cursor height in cocos points at size = 1.0
    // (GD's window is ~320 points tall, so ~12 points is a normal cursor size).
    constexpr float BASE_HEIGHT = 12.f;

    // Arrow tip inside the texture (0..1, cocos anchor: y goes up).
    constexpr float HOTSPOT_X = 0.072f;
    constexpr float HOTSPOT_Y = 0.94f;

    CCSprite* g_cursor = nullptr;
    std::string g_currentSkin;
    bool g_hideOsCursor = false;

    std::string skinFile(std::string const& skin) {
        if (skin == "Yellow") return "cursor_yellow.png"_spr;
        if (skin == "Blue") return "cursor_blue.png"_spr;
        return "cursor_green.png"_spr;
    }

    void applySkin(std::string const& skin) {
        if (!g_cursor || skin == g_currentSkin) return;
        auto tex = CCTextureCache::sharedTextureCache()->addImage(skinFile(skin).c_str(), false);
        if (!tex) return;
        tex->setAliasTexParameters(); // keep pixel art sharp
        g_cursor->setTexture(tex);
        g_cursor->setTextureRect(CCRect(CCPointZero, tex->getContentSize()));
        g_currentSkin = skin;
    }

#ifdef GEODE_IS_WINDOWS
    HWND g_hwnd = nullptr;
    WNDPROC g_origProc = nullptr;

    LRESULT CALLBACK cursorWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_SETCURSOR && LOWORD(lp) == HTCLIENT && g_hideOsCursor) {
            SetCursor(nullptr);
            return TRUE;
        }
        return CallWindowProcW(g_origProc, hwnd, msg, wp, lp);
    }

    BOOL CALLBACK findWindowProc(HWND hwnd, LPARAM) {
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid != GetCurrentProcessId() || !IsWindowVisible(hwnd)) return TRUE;
        wchar_t cls[64] {};
        GetClassNameW(hwnd, cls, 64);
        if (std::wstring_view(cls).starts_with(L"GLFW")) {
            g_hwnd = hwnd;
            return FALSE;
        }
        return TRUE;
    }

    void ensureWindowHook() {
        if (g_hwnd) return;
        EnumWindows(findWindowProc, 0);
        if (!g_hwnd) return;
        g_origProc = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(cursorWndProc))
        );
        if (!g_origProc) {
            log::warn("Failed to hook game window, system cursor will stay visible");
        }
    }

    bool mouseInsideWindow() {
        if (!g_hwnd) return true;
        POINT pt;
        if (!GetCursorPos(&pt) || !ScreenToClient(g_hwnd, &pt)) return true;
        RECT rc;
        GetClientRect(g_hwnd, &rc);
        return pt.x >= rc.left && pt.x < rc.right && pt.y >= rc.top && pt.y < rc.bottom;
    }
#endif

    bool hasDirectChild(CCNode* parent, auto pred) {
        if (!parent || !parent->getChildren()) return false;
        for (auto child : CCArrayExt<CCNode*>(parent->getChildren())) {
            if (pred(child)) return true;
        }
        return false;
    }

    // In a level the cursor is hidden while playing (unless the setting allows it),
    // but shown in the pause menu, end screen and popups.
    bool gameplayAllowsCursor() {
        auto pl = PlayLayer::get();
        if (!pl) return true;
        if (Mod::get()->getSettingValue<bool>("show-in-gameplay")) return true;

        auto scene = CCDirector::sharedDirector()->getRunningScene();
        auto isMenu = [](CCNode* n) {
            return typeinfo_cast<PauseLayer*>(n) || typeinfo_cast<FLAlertLayer*>(n) || typeinfo_cast<EndLevelLayer*>(n);
        };
        return hasDirectChild(scene, isMenu) || hasDirectChild(pl, isMenu);
    }

    void tickCursor() {
        auto overlay = OverlayManager::get();
        if (!overlay) return;

        if (!g_cursor) {
            g_cursor = CCSprite::create(skinFile("Green").c_str());
            if (!g_cursor) return;
            g_cursor->setID("custom-cursor"_spr);
            g_cursor->setAnchorPoint({ HOTSPOT_X, HOTSPOT_Y });
            g_cursor->setZOrder(INT_MAX);
            overlay->addChild(g_cursor);
            g_currentSkin = "Green";
            g_cursor->getTexture()->setAliasTexParameters();
        }
        else if (g_cursor->getParent() != overlay) {
            g_cursor->removeFromParentAndCleanup(false);
            overlay->addChild(g_cursor);
        }

        auto mod = Mod::get();
        bool enabled = mod->getSettingValue<bool>("enabled");

#ifdef GEODE_IS_WINDOWS
        ensureWindowHook();
        bool inside = mouseInsideWindow();
#else
        bool inside = true;
#endif

        bool visible = enabled && inside && gameplayAllowsCursor();
        g_hideOsCursor = enabled;

#ifdef GEODE_IS_WINDOWS
        // GLFW may set the arrow back directly (e.g. when GD toggles cursor visibility),
        // so keep it hidden every frame while the mouse is over the game.
        if (enabled && inside) SetCursor(nullptr);
#endif

        g_cursor->setVisible(visible);
        if (!visible) return;

        applySkin(mod->getSettingValue<std::string>("skin"));

        float size = static_cast<float>(mod->getSettingValue<double>("size"));
        float h = g_cursor->getContentSize().height;
        if (h > 0.f) g_cursor->setScale(BASE_HEIGHT * size / h);

        g_cursor->setPosition(geode::cocos::getMousePos());
    }
}

class $modify(CursorSchedulerHook, CCScheduler) {
    void update(float dt) {
        CCScheduler::update(dt);
        tickCursor();
    }
};
