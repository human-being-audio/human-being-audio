// SPDX-License-Identifier: GPL-3.0-or-later
// A product's editor model over its processor, the same in every product: the host parameters with gestures and undo
// (hba/host/parameter_gestures.h); Undo, Redo and A/B over the processor's history; the presets (StudioPresetBank) and
// the save conversation (PresetSaveDialog); the player's favourites and shapes (UserLibrary); MIDI learn; the Mutate
// amount, kept in the session; and, where the product's model and processor both have them, the matrix's routes with
// the macros' names (RouteStore) and the Motion modulators' curves (CurveStore). The product's PluginModel derives from
// it and adds what is its own: what its editor draws, its own stores, its renders.
//
// The processor has `state` (the APVTS), `history` (hba::core::History<HistorySnapshot>) and `presets`, and
// `curves`, and the routes and names (its own `routes()` and `macroNames()`, or a `modulation` or `matrix` store's),
// where it keeps them. A HistorySnapshot holds `params` (each parameter's real value, by index), `depths` (the routes
// the host holds, and at what) and `presetName`, with `curves`, `routes` and `macroNames` where the processor keeps
// them; a product whose snapshot holds more wraps captureSnapshot and applySnapshot.
//
// The product's namespace names spec(id), whose key is the parameter's ID, as its parameter table does.
#pragma once

#include <hba/host/mutate_amount.h>
#include <hba/host/parameter_gestures.h>
#include <hba/host/parameters.h>
#include <hba/host/preset_save_dialog.h>
#include <hba/host/route_store.h>
#include <hba/host/studio_dialog.h>
#include <hba/host/user_library.h>
#include <hba/kit/model.h>
#include <studio/Product.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <type_traits>
#include <vector>

namespace hba::host {

namespace detail {

template <class Processor> using SnapshotOf = typename Processor::HistorySnapshot;

template <class P>
concept KeepsRoutes =
    requires(P& p) { p.setRoutes(p.routes()); } || requires(P& p) { routeStore(p).setRoutes(routeStore(p).routes()); };

template <class P>
concept KeepsMacroNames = requires(P& p) { p.setMacroNames(p.macroNames()); } ||
                          requires(P& p) { routeStore(p).setMacroNames(routeStore(p).macroNames()); };

template <KeepsRoutes P, class Routes> void setRoutesOf(P& p, const Routes& routes) {
    if constexpr (requires { p.setRoutes(routes); })
        p.setRoutes(routes);
    else
        routeStore(p).setRoutes(routes);
}

template <KeepsMacroNames P> auto macroNamesOf(P& p) {
    if constexpr (requires { p.macroNames(); })
        return p.macroNames();
    else
        return routeStore(p).macroNames();
}

template <KeepsMacroNames P, class Names> void setMacroNamesOf(P& p, const Names& names) {
    if constexpr (requires { p.setMacroNames(names); })
        p.setMacroNames(names);
    else
        routeStore(p).setMacroNames(names);
}

template <class Model, class Processor, class Id>
using GestureModelOf =
    ParameterGestureModel<Model, Id, SnapshotOf<Processor>, std::tuple_size_v<decltype(SnapshotOf<Processor>::params)>>;

template <class Model, class Processor, class Id> class StudioModelCore : public GestureModelOf<Model, Processor, Id> {
  public:
    using Snapshot = SnapshotOf<Processor>;

    // `renamedFavourites`: favourites a release renamed ("Category/Name"), read as their new keys
    // (UserLibrary::favourites).
    StudioModelCore(Processor& processor, bool (*inHistory)(Id),
                    std::span<const hba::core::Renamed> renamedFavourites = {})
        : GestureModelOf<Model, Processor, Id>(processor.history, inHistory), processor_(processor),
          renamedFavourites_(renamedFavourites) {
        for (std::size_t i = 0; i < this->params_.size(); ++i) {
            this->params_[i] = processor.state.getParameter(hba::host::toJuce(spec(static_cast<Id>(i)).key));
            jassert(this->params_[i] != nullptr);
        }
        if constexpr (requires { processor_.analysis.discard(); })
            processor_.analysis.discard();
    }

    float get(Id id) const override {
        const auto* p = this->params_[static_cast<std::size_t>(id)];
        return p != nullptr ? p->convertFrom0to1(p->getValue()) : spec(id).def;
    }

    hba::core::DepthControls* depthControls() const override {
        if constexpr (requires { processor_.midiLearn().depths; })
            return &processor_.midiLearn().depths;
        return nullptr;
    }
    ~StudioModelCore() override {
        if (auto* controls = depthControls())
            controls->finish();
    }

    void beginMatrixEdit() override { this->openEdit(matrixEdit_); }
    void endMatrixEdit() override {
        if (auto* controls = depthControls())
            controls->finish();
        this->closeEdit(matrixEdit_);
    }
    void beginCurveEdit() override { this->openEdit(curveEdit_); }
    void endCurveEdit() override { this->closeEdit(curveEdit_); }

    hba::core::MidiLearn* midiLearn() const override {
        if constexpr (requires { processor_.midiLearn().table(); })
            return &processor_.midiLearn().table();
        else
            return nullptr;
    }

    hba::core::PresetScan& presetScan() override { return processor_.presets.libraryScan; }
    std::string presetName() const override { return processor_.presets.currentName(); }
    int selectedPresetIndex() const override { return processor_.presets.selectedIndex(); }

    std::vector<hba::kit::PresetInfo> presets() const override {
        std::vector<hba::kit::PresetInfo> result;
        result.reserve(processor_.presets.all().size());
        for (const auto& preset : processor_.presets.all())
            result.push_back({preset.name, preset.category});
        return result;
    }

    // Each a step of its own, which goes again if the preset sets nothing new.
    void loadPreset(int index) override {
        if (index < 0 || index >= std::ssize(processor_.presets.all()))
            return;
        this->recordUndoBoundary();
        processor_.presets.load(index);
        restored();
        this->dropIfUnchanged();
    }

    void stepPreset(int delta) override {
        if (delta == 0 || processor_.presets.all().empty())
            return;
        this->recordUndoBoundary();
        processor_.presets.step(delta);
        restored();
        this->dropIfUnchanged();
    }

    void savePreset() override { savePresetAs({}); }

    std::vector<std::string> favourites() const override {
        return renamedFavourites_.empty() ? library_.favourites()
                                          : library_.favourites(renamedFavourites_, processor_.presets.all());
    }
    bool editFavourites(const hba::kit::Model::FavouriteEdit& edit) override {
        return library_.editFavourites([&](auto& keys) {
            if (!renamedFavourites_.empty())
                keys = hba::core::favouritesNow(std::move(keys), renamedFavourites_, processor_.presets.all());
            edit(keys);
        });
    }
    std::vector<hba::kit::Shape> userShapes() const override { return library_.shapes(); }
    hba::kit::ShapeLibrary shapeLibrary() const override { return library_.shapeLibrary(); }
    bool editShapeLibrary(const hba::kit::Model::ShapeEdit& edit) override { return library_.editShapeLibrary(edit); }

    bool canUndo() const override { return processor_.history.canUndo(); }
    bool canRedo() const override { return processor_.history.canRedo(); }
    void undo() override {
        this->moveThroughHistory([this] {
            if (const auto target = processor_.history.undo(captureSnapshot()))
                restore(*target);
        });
    }
    void redo() override {
        this->moveThroughHistory([this] {
            if (const auto target = processor_.history.redo(captureSnapshot()))
                restore(*target);
        });
    }
    bool isSlotB() const override { return processor_.history.isSlotB(); }
    void toggleAB() override {
        this->moveThroughHistory([this] { restore(processor_.history.toggleAB(captureSnapshot())); });
    }
    void copyAB() override { processor_.history.copyActiveToOther(captureSnapshot()); }

    float mutateAmount() const override { return sessionMutateAmount(processor_.state.state); }
    void setMutateAmount(float amount) override { setSessionMutateAmount(processor_.state.state, amount); }

    // The editor's component, which the product's file drags start from (hba/host/external_file_drag.h) and the save
    // conversation's dialogs open over.
    void setDragSource(juce::Component* source) noexcept { dragSource_ = source; }

  protected:
    Snapshot captureSnapshot() const override {
        Snapshot s;
        this->captureParams(s.params);
        if constexpr (requires { s.curves = processor_.curves.all(); })
            s.curves = processor_.curves.all();
        if constexpr (requires { s.routes = routesOf(processor_); })
            s.routes = routesOf(processor_);
        if constexpr (requires { s.macroNames = macroNamesOf(processor_); })
            s.macroNames = macroNamesOf(processor_);
        static_assert(
            requires { s.depths = processor_.midiLearn().depths.held(); },
            "Undo reaches a depth the host automates only if the HistorySnapshot holds it: give it "
            "`hba::host::DepthAutomation::Held depths;`");
        s.depths = processor_.midiLearn().depths.held();
        s.presetName = processor_.presets.currentName();
        return s;
    }

    // Sets only what differs, so a store that tells the host or the engine of a change tells it only of real ones.
    virtual void applySnapshot(const Snapshot& snapshot) {
        this->applyingSnapshot_ = true;
        this->restoreParams(snapshot.params);
        if constexpr (requires { processor_.curves.setAll(snapshot.curves); }) {
            if (processor_.curves.all() != snapshot.curves)
                processor_.curves.setAll(snapshot.curves);
        }
        if constexpr (requires { setRoutesOf(processor_, snapshot.routes); }) {
            if (routesOf(processor_) != snapshot.routes)
                setRoutesOf(processor_, snapshot.routes);
        }
        if constexpr (requires { setMacroNamesOf(processor_, snapshot.macroNames); }) {
            if (macroNamesOf(processor_) != snapshot.macroNames)
                setMacroNamesOf(processor_, snapshot.macroNames);
        }
        if (!snapshot.presetName.empty() && processor_.presets.currentName() != snapshot.presetName)
            processor_.presets.setCurrentName(snapshot.presetName);
        this->applyingSnapshot_ = false;
    }

    // After a preset is loaded, or Undo, Redo or A/B restores a snapshot: what the product keeps of the sound as it was
    // (a finished render) is let go.
    virtual void restored() {}

    // Asks for a name, starting from the preset the session shows, or `untitled` while it shows none.
    void savePresetAs(const std::string& untitled) {
        const auto current = processor_.presets.currentName();
        saveDialog_.open(
            current.empty() ? untitled : current,
            [this](const std::string& name, bool replace) { return processor_.presets.save(name, replace); },
            dragSource_);
    }

    // Says why something the player asked for did not happen, in a dialog over the editor.
    void tell(const juce::String& title, const juce::String& message) { dialogs_.tell(title, message, dragSource_); }

    Processor& processor_;
    juce::Component* dragSource_ = nullptr;

  private:
    void restore(const Snapshot& snapshot) {
        applySnapshot(snapshot);
        processor_.midiLearn().depths.recall(routesOf(processor_), snapshot.depths);
        restored();
    }

    bool matrixEdit_ = false, curveEdit_ = false; // open, from a press to its release
    std::span<const hba::core::Renamed> renamedFavourites_;
    UserLibrary library_{hba::product::name};
    PresetSaveDialog saveDialog_;
    StudioDialogs dialogs_;
};

// The matrix's routes and the macros' names, for a product whose model draws routes and whose processor keeps them.
template <class Base, class Processor>
concept KeepsMatrix =
    KeepsRoutes<Processor> && KeepsMacroNames<Processor> && requires(const Base& model, Processor& processor) {
        model.modRoute(0);
        routeStore(processor).revision();
    };

template <class Base, class Processor> class WithMatrix : public Base {
  protected:
    using Base::Base;
};

template <class Base, class Processor>
    requires KeepsMatrix<Base, Processor>
class WithMatrix<Base, Processor> : public Base {
    using Routes = std::remove_cvref_t<decltype(routesOf(std::declval<Processor&>()))>;
    using Names = std::remove_cvref_t<decltype(macroNamesOf(std::declval<Processor&>()))>;
    using Route = std::remove_cvref_t<decltype(std::declval<Routes&>()[0])>;

  public:
    Route modRoute(int slot) const override {
        const auto& routes = matrix().routes;
        return slot >= 0 && slot < std::ssize(routes) ? routes[static_cast<std::size_t>(slot)] : Route{};
    }

    void setModRoute(int slot, const Route& route) override {
        auto routes = routesOf(this->processor_);
        if (slot < 0 || slot >= std::ssize(routes) || routes[static_cast<std::size_t>(slot)] == route)
            return;
        routes[static_cast<std::size_t>(slot)] = route;
        setRoutesOf(this->processor_, routes);
    }

    std::string macroName(int k) const override {
        const auto& names = matrix().names;
        return k >= 0 && k < std::ssize(names) ? names[static_cast<std::size_t>(k)] : std::string{};
    }

    // Renaming is a step of its own.
    void setMacroName(int k, const std::string& name) override {
        auto names = macroNamesOf(this->processor_);
        if (k < 0 || k >= std::ssize(names) || names[static_cast<std::size_t>(k)] == name)
            return;
        this->recordUndoBoundary();
        names[static_cast<std::size_t>(k)] = name;
        setMacroNamesOf(this->processor_, names);
    }

  protected:
    using Base::Base;

  private:
    struct Matrix {
        Routes routes{};
        Names names{};
        std::optional<std::uint64_t> revision;
    };

    // The controls read the routes many times a frame, so they are read from the store only when it has changed. The
    // revision first: the store writes, then bumps it, so a write landing between these reads leaves the new routes
    // under the old revision (read again next time), never old routes under the new one.
    const Matrix& matrix() const {
        if (const auto revision = routeStore(this->processor_).revision(); revision != matrix_.revision) {
            matrix_.revision = revision;
            matrix_.routes = routesOf(this->processor_);
            matrix_.names = macroNamesOf(this->processor_);
        }
        return matrix_;
    }

    mutable Matrix matrix_;
};

// The Motion modulators' drawn curves, for a product whose model draws them and whose processor keeps them.
template <class Base, class Processor>
concept KeepsCurves = requires(const Base& model, Processor& processor) {
    model.modCurve(0);
    processor.curves.set(0, processor.curves.get(0));
};

template <class Base, class Processor> class WithCurves : public Base {
  protected:
    using Base::Base;
};

template <class Base, class Processor>
    requires KeepsCurves<Base, Processor>
class WithCurves<Base, Processor> : public Base {
    static constexpr int kLanes =
        static_cast<int>(std::tuple_size_v<std::remove_cvref_t<decltype(std::declval<Processor&>().curves.all())>>);

  public:
    hba::dsp::Curve modCurve(int mod) const override {
        return this->processor_.curves.get(std::clamp(mod, 0, kLanes - 1));
    }

    void setModCurve(int mod, const hba::dsp::Curve& curve) override {
        if (mod >= 0 && mod < kLanes)
            this->processor_.curves.set(mod, curve);
    }

  protected:
    using Base::Base;
};

} // namespace detail

template <class Model, class Processor, class Id>
class StudioPluginModel
    : public detail::WithCurves<detail::WithMatrix<detail::StudioModelCore<Model, Processor, Id>, Processor>,
                                Processor> {
  protected:
    using detail::WithCurves<detail::WithMatrix<detail::StudioModelCore<Model, Processor, Id>, Processor>,
                             Processor>::WithCurves;
};

} // namespace hba::host
