// SPDX-License-Identifier: GPL-3.0-or-later
#include "official_xml_importer.hpp"
#include <array>
#include <fstream>
#include <iostream>
#include <sstream>
#include <vector>

using namespace deluge::core;
using namespace deluge::adapters::persistence;

int main() {
    const std::string path = std::string(DELUGE_FIXTURES_DIR) + "/song_official_414.xml";
    std::ifstream in(path, std::ios::binary);
    if (!in.good()) {
        std::cerr << "Failed to open fixture: " << path << "\n";
        return 1;
    }
    std::ostringstream ss;
    ss << in.rdbuf();

    auto imported = importOfficialSongXml(ss.str());
    if (!imported) {
        std::cerr << "Import failed\n";
        return 2;
    }

    // Schedule the imported official 4.1.4 project through the zero-allocation RT multi-track scheduler!
    auto sched = RtProjectScheduler::create(imported->project, 16, 64);
    if (!sched) return 3;
    if (!sched->startFromStopped(*AbsoluteTick::create(0), *SectionId::create(0))) return 4;

    const TrackTimedEvent dummy{*TrackId::create(1), *ClipId::create(1), std::nullopt,
                                TimedEvent{*AbsoluteTick::create(0), EventKind::Off,
                                           {*ActivationId::create(1), *NoteId::create(1), *AbsoluteTick::create(0)},
                                           *Pitch::create(0), *Velocity::create(1)}};
    std::vector<TrackTimedEvent> out(128, dummy);
    const std::array<int, 8> tickets = {5, 12, 3, 18, 7, 14, 1, 9};

    auto step = sched->stepInto(*AbsoluteTick::create(0), *AbsoluteTick::create(36), tickets, out, {64, 16, 64});
    if (!step || step->eventCount == 0) return 5;

    // Verify independent Kit row 2 (length 18, 2-of-2 iteration) fired at tick 18!
    bool hatFiredAt18 = false;
    for (std::size_t i = 0; i < step->eventCount; ++i) {
        const auto& ev = out[i];
        if (ev.drumRow == DrumRowId::create(2) && ev.event.kind == EventKind::On &&
            ev.event.tick == AbsoluteTick::create(18)) {
            hatFiredAt18 = true;
        }
    }
    if (!hatFiredAt18) {
        std::cerr << "Expected independent kit row 2 (2-of-2, len 18) onset at tick 18\n";
        return 6;
    }

    std::cout << "CorePersistencePlay OK: imported 4.1.4 song, scheduled "
              << step->eventCount << " multi-track events\n";
    return 0;
}
