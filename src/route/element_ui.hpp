// ElementHunt: element groups with an expandable list of monster species.
struct HuntElementName {
    const char* key;
    const char* english;
};

constexpr std::array<HuntElementName, 10> kHuntElementNames{{
    {"element.0", "None"},    {"element.1", "Fire"},     {"element.2", "Wind"},
    {"element.3", "Earth"},   {"element.4", "Wood"},     {"element.5", "Ice"},
    {"element.6", "Water"},   {"element.7", "Thunder"},  {"element.8", "Light"},
    {"element.9", "Dark"},
}};

struct HuntElementSpecies {
    int species{};
    std::string name;
    std::uint32_t elements{};
    int points{};
};

bool HuntSingleElement(std::uint32_t elements) {
    return elements != 0 && (elements & (elements - 1)) == 0;
}

std::string HuntElementTypes(const Context& c, std::uint32_t elements) {
    std::string types;
    for (int element = 1; element <= 9; ++element) {
        if ((elements & (1u << element)) == 0) continue;
        if (!types.empty()) types += '/';
        types += c.w.Text(kHuntElementNames[element].key, kHuntElementNames[element].english);
    }
    return types;
}

std::vector<HuntElementSpecies> HuntElementSpeciesOnMap(const Context& c, std::int32_t world, int element) {
    const auto maps = HuntMaps(c.settings, world);
    std::map<int, HuntElementSpecies> rows;
    for (const auto& point : c.catalog.Points()) {
        if (!HuntMapListed(maps, point.scene) || !HuntPoint(point) || (point.elements & (1u << element)) == 0) continue;
        auto& row = rows[point.species];
        row.species = point.species;
        row.elements |= point.elements;
        ++row.points;
        if (row.name.empty()) row.name = point.name_zh.empty() ? point.name_ja : point.name_zh;
    }
    std::vector<HuntElementSpecies> result;
    result.reserve(rows.size());
    for (auto& [species, row] : rows) result.push_back(std::move(row));
    // Single-element species first; multi-element species stay in the group for individual selection.
    std::stable_partition(result.begin(), result.end(),
        [](const HuntElementSpecies& row) { return HuntSingleElement(row.elements); });
    return result;
}

void SetHuntSpecies(std::vector<int>& list, int species, bool selected) {
    const auto found = std::find(list.begin(), list.end(), species);
    if (selected) {
        if (found == list.end() && list.size() < kMaximumHuntSpecies) list.push_back(species);
    } else if (found != list.end()) {
        list.erase(found);
    }
}

void SetHuntElementGroup(std::vector<int>& list, const std::vector<HuntElementSpecies>& species, bool selected) {
    for (const auto& row : species) SetHuntSpecies(list, row.species, selected);
}

void DrawElementSelection(Context& c) {
    auto& s = c.settings;
    if (!c.shown.world_ready) return;
    const auto world = c.shown.world;
    if (HuntAvailableSpecies(c, world).empty()) {
        Wrapped(c, c.w.Text("hunt.no_enemies", "The selected maps have no small monsters to hunt"));
        return;
    }

    for (int element = 1; element <= 9; ++element) {
        const auto species = HuntElementSpeciesOnMap(c, world, element);
        if (species.empty()) continue;
        std::vector<HuntElementSpecies> single;
        for (const auto& row : species)
            if (HuntSingleElement(row.elements)) single.push_back(row);
        std::size_t selected{};
        for (const auto& row : single) if (HuntPicked(s, row.species)) ++selected;
        std::size_t multi_selected{};
        for (const auto& row : species)
            if (!HuntSingleElement(row.elements) && HuntPicked(s, row.species)) ++multi_selected;
        const bool all = !single.empty() && selected == single.size();
        const auto name = c.w.Text(kHuntElementNames[element].key, kHuntElementNames[element].english);
        const auto label = c.w.Format("hunt.group", "{0}: single {1}/{2} · multi {3}",
            {name, std::to_string(selected), std::to_string(single.size()), std::to_string(multi_selected)}) +
            "##hunt-group-" + std::to_string(element);
        int checked = all ? 1 : 0;
        Check(c, label, checked);
        if ((checked != 0) != all) SetHuntElementGroup(s.huntSpecies, single, checked != 0);
        SameLine(c);
        if (Button(c, (c.element_open[element] ? c.w.Text("hunt.collapse", "Collapse") : c.w.Text("hunt.expand", "Expand")) +
                          "##hunt-open-" + std::to_string(element))) {
            c.element_open[element] = !c.element_open[element];
        }
        if (!c.element_open[element]) continue;
        for (const auto& row : species) {
            const bool picked = HuntPicked(s, row.species);
            int pick = picked ? 1 : 0;
            const auto types = HuntElementTypes(c, row.elements);
            const auto text = c.w.Format("hunt.species", "  - {0}  ({1})",
                {row.name, types}) + "##hunt-species-" + std::to_string(element) + "-" +
                std::to_string(row.species);
            Check(c, text, pick);
            if ((pick != 0) != picked) SetHuntSpecies(s.huntSpecies, row.species, pick != 0);
        }
    }

    if (Button(c, c.w.Text("hunt.clear_selection", "Clear ticks") + "##hunt-clear", !s.huntSpecies.empty()))
        s.huntSpecies.clear();
}

void DrawElementSettings(Context& c) {
    auto& s = c.settings;
    Text(c, c.w.Text("hunt.group.travel", "Teleport and scan"));
    Slider(c, c.w.Text("set.tp_delay", "Wait after teleport (s)"), s.tpDelay, 0, 15);
    Slider(c, c.w.Text("set.tp_load_seconds", "Longest wait for the target area to load (s)"), s.tpLoadSeconds, 2, 30);
    SliderInt(c, c.w.Text("set.tp_retries", "Teleports per stop until arrived"), s.tpRetries, 1, 100);
    Slider(c, c.w.Text("set.tp_retry_gap", "Wait before teleporting again (s)"), s.tpRetryGap, 0, 15);
    SliderInt(c, c.w.Text("set.spot_settle_seconds", "Wait for monsters to load at a stop (s)"), s.spotSettleSeconds, 2, 30);
    SliderInt(c, c.w.Text("set.spot_radius", "Search radius at a stop (m)"), s.spotRadius, 5, 200);
    c.ui->separator(c.ui->user);
    Text(c, c.w.Text("hunt.group.kill", "Kill"));
    Slider(c, c.w.Text("set.spot_kill_radius", "Kill radius at a stop (m)"), s.spotKillRadius, 5, 120);
    SliderInt(c, c.w.Text("set.spot_kill_hits", "Hits per kill attempt"), s.spotKillHits, 1, 64);
    Check(c, c.w.Text("hunt.god", "Take no damage while hunting"), s.huntGod);
    c.ui->separator(c.ui->user);
    Text(c, c.w.Text("hunt.group.stop", "Stop conditions"));
    SliderInt(c, c.w.Text("set.hunt_drop_limit", "Stop after new elemental particles (0 = off)"), s.huntDropLimit, 0, 9999);
    SliderInt(c, c.w.Text("set.hunt_kill_limit", "Stop after kills (0 = off)"), s.huntKillLimit, 0, 9999);
    SliderInt(c, c.w.Text("set.hunt_rounds", "Rounds (0 = repeat until stopped)"), s.huntRounds, 0, 99);
    SliderInt(c, c.w.Text("set.respawn_seconds", "Respawn wait after a round (s)"), s.respawnSeconds, 0, 7200);
}

template <class Tab>
void DrawElementTabs(Context& c, const Json&, Tab&& tab) {
    tab(c.w.Text("tab.hunt", "Elements"), [&] { DrawElementSelection(c); });
    tab(c.w.Text("tab.settings", "Settings"), [&] { DrawElementSettings(c); });
}
