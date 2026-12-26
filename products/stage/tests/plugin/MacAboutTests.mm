// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#import <Cocoa/Cocoa.h>
#include "PluginEditor.h"
#include "fake_screen.h"
#include <catch2/catch_test_macros.hpp>

namespace {
// Lets the window come up without a modal loop (the plugin is built with JUCE_MODAL_LOOPS_PERMITTED=0):
// runs the main run loop, which carries JUCE's message queue and timers, and hands window events to NSApp.
void runMainLoopFor(double seconds) {
    NSDate* until = [NSDate dateWithTimeIntervalSinceNow:seconds];
    while (until.timeIntervalSinceNow > 0) {
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.005, true);
        while (NSEvent* event = [NSApp nextEventMatchingMask:NSEventMaskAny
                                                   untilDate:nil
                                                      inMode:NSDefaultRunLoopMode
                                                     dequeue:YES])
            [NSApp sendEvent:event];
    }
}
} // namespace

TEST_CASE("A click on the Stage wordmark reveals About inside a native Mac host") {
    const juce::ScopedJuceInitialiser_GUI gui;
    st::PluginProcessor processor(st::test::noScreen());
    juce::Component host;
    st::PluginEditor editor(processor);
    host.setSize(1100, 680);
    host.addAndMakeVisible(editor);
    editor.setBounds(30, 36, 960, 600);
    host.addToDesktop(juce::ComponentPeer::windowIsTemporary);
    host.setVisible(true);
    runMainLoopFor(0.03);

    auto* surface = dynamic_cast<juce::NSViewComponent*>(editor.findChildWithID("instrumentSurface"));
    auto* about = editor.findChildWithID("aboutSheet");
    REQUIRE(surface != nullptr);
    REQUIRE(about != nullptr);
    NSView* container = static_cast<NSView*>(surface->getView());
    REQUIRE(container.window != nil);
    NSView* renderer = container.subviews.firstObject;
    REQUIRE(renderer != nil);

    const auto scale = NSWidth(container.bounds) / st::ui::kDefaultWidth;
    NSPoint point = [container convertPoint:NSMakePoint(72 * scale, NSHeight(container.bounds) - 44 * scale)
                                     toView:nil];
    NSView* root = container.window.contentView;
    const auto hit = [&] { return [root hitTest:[root.superview convertPoint:point fromView:nil]]; };
    for (int repeat = 0; repeat < 2; ++repeat) {
        REQUIRE(hit() == renderer);
        for (const auto type : {NSEventTypeLeftMouseDown, NSEventTypeLeftMouseUp}) {
            NSEvent* event = [NSEvent mouseEventWithType:type
                                                location:point
                                           modifierFlags:0
                                               timestamp:NSProcessInfo.processInfo.systemUptime
                                            windowNumber:container.window.windowNumber
                                                 context:nil
                                             eventNumber:0
                                              clickCount:1
                                                pressure:1.0];
            if (type == NSEventTypeLeftMouseDown)
                [renderer mouseDown:event];
            else
                [renderer mouseUp:event];
        }
        REQUIRE(about->isShowing());
        REQUIRE([renderer isHiddenOrHasHiddenAncestor]);
        REQUIRE(hit() != renderer);

        REQUIRE(about->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
        REQUIRE_FALSE([renderer isHiddenOrHasHiddenAncestor]);
        REQUIRE(container.subviews.firstObject == renderer);
    }
}
