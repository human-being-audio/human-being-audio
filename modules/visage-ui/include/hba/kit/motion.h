// SPDX-License-Identifier: GPL-3.0-or-later
// Modulation pages. The curve editor draws a modulator's shape on its own musical grid (bars, beats and
// sixteenths of its length; points snap to the grid across and to `valueSteps` levels up and down), with
// the playhead and the value it is at now, what it sends after its depth, and a timeline of the next bars as
// it plays them (speed, swing and phase included). Its tools: points, a pencil that draws held steps, a
// line; and whole-shape edits (invert, reverse, mirror, repeat, nudge, randomise). The shapes: factory
// banks and the player's own, browsed over the page, stepped through from the strip, saved, renamed,
// starred and deleted. The matrix: every slot as source, destination and a bipolar amount, with a live dot
// while it sounds.
#pragma once

#include "context.h"

#include <hba/dsp/curve.h>

#include <functional>
#include <memory>
#include <string_view>
#include <vector>

namespace hba::kit {

class Page;

std::unique_ptr<Panel> makeCurveEditor(Context& context, int curve, int valueSteps = 8);
std::unique_ptr<Panel> makeMatrixEditor(Context& context);

// A bank of factory shapes.
struct ShapeBank {
    std::string_view name;
    std::vector<Shape> shapes;
};
// The factory banks, in the order they are shown: basics, pumps and ducks, gates, rhythms, wobbles, risers
// and falls, bounces, stutters, Euclidean rhythms, random.
const std::vector<ShapeBank>& factoryBanks();
// Every factory shape, bank after bank.
const std::vector<Shape>& factoryShapes();
// A favourite's key: "Gates/Trance". The player's own shapes are in the bank called "Yours".
inline constexpr std::string_view kUserBank = "Yours";
std::string shapeKey(std::string_view bank, std::string_view name);

// The shape library over a page: banks down the left, the shapes as tiles, the one playing lit with its
// playhead. A click plays a shape (one undo step: the curve, the modulator switched to it, and its length if
// it was made for one) and leaves the browser open to try the next; a double click plays it and closes.
// Save, rename, star and delete from here. `close` is called when it should be hidden.
std::unique_ptr<Panel> makeShapeBrowser(Context& context, int curve, std::function<void()> close);

// The shape a modulator plays, by name, with the previous and next shapes of its bank a click away, a star,
// Save and Browse. `browse` opens the browser.
std::unique_ptr<Panel> makeShapeStrip(Context& context, int curve, std::function<void()> browse);

// Saves the curve as a new shape of the player's own ("Shape 3", or `name`), with its length if the product
// reports one. Returns the name it was saved under, or empty when it could not be saved.
std::string saveShape(Context& context, int curve, std::string name = {});

// The kit's half of a modulator page: the editor in the centre, the shape strip under the values on the
// right (its fourth row) and the browser over the whole page, opened from the strip. A product puts its
// choices on the left and its values (length, speed, phase, swing, depth...) in the right column's first
// three rows.
struct MotionParts {
    Panel* editor = nullptr;
    Panel* strip = nullptr;
    Panel* browser = nullptr;
};
MotionParts addMotion(Page& page, int curve, int valueSteps = 8);

// A modulator page's values, the same in every product, in the right-hand column's first three rows: the
// cycle (its LENGTH in note values, or its RATE in Hz when it runs free) and SPEED; its FEEL and PHASE; its
// SWING (its SUSTAIN when it is an envelope) and DEPTH. -1 for a value the product does not have.
struct MotionValues {
    int length = -1, hz = -1, feel = -1, speed = -1, phase = -1, swing = -1, sustain = -1, depth = -1;
};
void addMotionValues(Page& page, int curve, const MotionValues& ids);

// The matrix page, the same in every product: its caption over the matrix in the centre and right ("SIXTEEN
// ROUTES"), and the Responses button in the left column at `responsesY` (design px; below whatever the product
// puts there first). Chains onto the page's onDraw.
struct MatrixParts {
    Panel* editor = nullptr;
    visage::Frame* responses = nullptr;
};
MatrixParts addMatrix(Page& page, float responsesY = 110.0f);

// Kept for products that place a shelf of tiles themselves: the browser's tiles alone, without its banks.
std::unique_ptr<Panel> makeShapeShelf(Context& context, int curve);

} // namespace hba::kit
