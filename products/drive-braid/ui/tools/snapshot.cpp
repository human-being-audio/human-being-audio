// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Renders or drives the editor without a window, with the real engine playing. The script language is the kit's
// (hba/kit/script.h); its `note on` plays the test material through Drive Braid with a note (F2) held, `note off`
// stops it.
#include "../src/pictures.h"
#include "fake_model.h"
#include "xd/ui/editor.h"

#include <hba/kit/snapshot_main.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace {
float probePeakError(const xd::Params& p) {
    const xd::Circuit circuit(p);
    const auto peak = [&](int points) {
        double level = 0;
        for (int i = 0; i < points; ++i) {
            const auto in = xd::ui::probeInput(i, points);
            const auto stems = circuit.process(in[0], in[1], in[2]);
            for (std::size_t j = 3; j < stems.size(); ++j)
                level = std::max(level, std::abs(stems[j]));
        }
        return level;
    };
    return static_cast<float>(std::abs(peak(xd::ui::kProbePoints) / peak(40961) - 1.));
}

float transferError(const xd::Params& p) {
    const xd::Circuit circuit(p);
    xd::ui::TransferPlot plot;
    plot.set(circuit);
    double worst = 0;
    for (int i = 0; i <= 32768; ++i) {
        const float u = static_cast<float>(i) / 32768;
        const double expected = circuit.shape((2.0 * u - 1.0) * circuit.drive);
        const double drawn = plot.at(u);
        if (!std::isfinite(drawn))
            return std::numeric_limits<float>::infinity();
        worst = std::max(worst, std::abs(drawn - expected));
    }
    return static_cast<float>(worst);
}
} // namespace

int main(int argc, char** argv) {
    xd::ui::FakeModel model;
    return hba::kit::runSnapshotMain<xd::ui::Editor>(
        argc, argv, model,
        {.name = "xd-ui-snapshot",
         .note = [&model](bool on) { model.play(on); },
         .value = [&model](const std::string& key) -> std::optional<float> {
             if (key == "harmonic.1" || key == "harmonic.2" || key == "harmonic.3")
                 return xd::ui::sineHarmonics(model.restParams())[static_cast<std::size_t>(key.back() - '1')];
             if (key == "probe.peakError")
                 return probePeakError(model.restParams());
             if (key == "transfer.maxError")
                 return transferError(model.restParams());
             return std::nullopt;
         }});
}
