// SPDX-License-Identifier: GPL-3.0-or-later
// Cross-platform native surface bridging a JUCE AudioProcessorEditor to Visage.
#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include <functional>
#include <vector>

#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commctrl.h>
#include <ole2.h>

#include <functional>
#endif

namespace hba::host {

#if JUCE_MAC
struct VisageSurface : juce::NSViewComponent {
    VisageSurface();
    void useHostFileDropTarget();
    void* nativeHandle(juce::ComponentPeer* /*peer*/) { return getView(); }
};
#elif JUCE_IOS
struct VisageSurface : juce::UIViewComponent {
    VisageSurface();
    void* nativeHandle(juce::ComponentPeer* /*peer*/) { return getView(); }
    // How far the window's own controls (an iPadOS window's close and resize buttons) reach in from the surface's
    // top-left corner, in points, and a call each time UIKit lays the surface out, when that can change.
    float cornerInset() const;
    std::function<void()> onLayout;
};

// Laid over the whole editor, unseen and untouched, to read what of it the system covers or bends. UIKit lays it out
// again whenever either changes, with the editor's own bounds changed or not.
struct ScreenRegions : juce::UIViewComponent {
    ScreenRegions();
    ~ScreenRegions() override;
    // The part of it clear of the camera, the home indicator and the system's bars, in its own coordinates.
    juce::Rectangle<int> clearArea() const;
    // `area` widened to the edges the system keeps clear of only for a camera or a clock in a corner, where those are
    // elsewhere: a folded iPhone Duo's whole side is kept clear for a corner of it.
    juce::Rectangle<int> widened(juce::Rectangle<int> area) const;
    // Where a folding screen is bent, in the same coordinates: empty while it is flat.
    juce::Rectangle<int> fold() const { return fold_; }
    std::function<void()> onChange;

    // UIKit's: reads the regions, and calls onChange when one moved.
    void read();

  private:
    juce::BorderSize<int> covered_;
    juce::Rectangle<int> fold_;
    std::vector<juce::Rectangle<int>> corners_;
};
#elif JUCE_LINUX
struct VisageSurface : juce::XEmbedComponent {
    VisageSurface() : juce::XEmbedComponent(juce::XEmbedComponentOptions{}) {}
    void* nativeHandle(juce::ComponentPeer* /*peer*/) { return reinterpret_cast<void*>(getHostWindowID()); }
};
#elif JUCE_WINDOWS
struct VisageSurface : juce::HWNDComponent {
    std::function<void(int, int)> onNativeResize;

    void* nativeHandle(juce::ComponentPeer* peer) {
        if (getHWND() == nullptr && peer != nullptr) {
            auto window = CreateWindowExW(0, L"STATIC", nullptr, WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, 0,
                                          0, static_cast<HWND>(peer->getNativeHandle()), nullptr, nullptr, nullptr);
            if (window == nullptr)
                return nullptr;
            if (!SetWindowSubclass(window, parentWindowProc, 0, reinterpret_cast<DWORD_PTR>(this))) {
                DestroyWindow(window);
                return nullptr;
            }
            setHWND(window); // HWNDComponent owns and destroys the window.
        }
        return getHWND();
    }

    void useHostFileDropTarget() {
        // OLE searches ancestor HWNDs after the embedded renderer releases its target.
        if (auto* child = GetWindow(static_cast<HWND>(getHWND()), GW_CHILD))
            RevokeDragDrop(child);
    }

    juce::Rectangle<int> clientBounds() const {
        RECT bounds{};
        GetClientRect(static_cast<HWND>(getHWND()), &bounds);
        return {0, 0, static_cast<int>(bounds.right), static_cast<int>(bounds.bottom)};
    }

    ~VisageSurface() override {
        if (auto* window = static_cast<HWND>(getHWND()))
            RemoveWindowSubclass(window, parentWindowProc, 0);
    }

  private:
    static LRESULT CALLBACK parentWindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR,
                                             DWORD_PTR context) {
        if (message == WM_NCDESTROY) {
            RemoveWindowSubclass(window, parentWindowProc, 0);
            return DefSubclassProc(window, message, wParam, lParam);
        }
        auto& surface = *reinterpret_cast<VisageSurface*>(context);
        if (message == WM_SIZE && surface.getHWND() == window && surface.onNativeResize)
            surface.onNativeResize(LOWORD(lParam), HIWORD(lParam));
        return DefSubclassProc(window, message, wParam, lParam);
    }
};
#endif

} // namespace hba::host
