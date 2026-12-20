// ElementHunt: fixed stops are the enemy spawn points of the ticked species.
#pragma once

// Elemental particles are currency-wallet entries, not common bag items. Their currency
// ids are grouped by the game's element order (1 fire ... 9 dark).
constexpr std::array<std::int32_t, 10> kHuntParticleCurrency{{0, 702, 703, 700, 706, 704, 701, 705, 707, 708}};
constexpr std::array<std::string_view, 10> kHuntParticleElementKeys{{
    "element.0", "element.1", "element.2", "element.3", "element.4",
    "element.5", "element.6", "element.7", "element.8", "element.9"}};
constexpr std::array<std::string_view, 10> kHuntParticleElementEnglish{{
    "None", "Fire", "Wind", "Earth", "Wood", "Ice", "Water", "Thunder", "Light", "Dark"}};

std::array<int, 10> HuntParticleCounts(native::Runtime& r) {
    xlua::Values values(r);
    auto* stores = values.Get(values.GetGlobal("L_StoreManager"), "_stores");
    auto* player = values.Get(stores, "L_PlayerStore");
    native::Require(values.IsTable(player), "Game player store is unavailable");
    std::array<int, 10> counts{};
    for (int element = 1; element <= 9; ++element) {
        const auto id = kHuntParticleCurrency[element];
        const auto result = values.CallMethod(player, "getCurrencyNum", {values.Box<std::int32_t>(id)});
        native::Require(!result.empty() && result.front() != nullptr,
            "Elemental particle currency is unavailable: " + std::to_string(id));
        const auto amount = values.Number(result.front());
        native::Require(amount >= 0 && amount <= 2147483647.0, "Elemental particle count is invalid");
        counts[element] = static_cast<int>(amount);
    }
    return counts;
}

bool HuntPicked(const Settings& s, int species) {
    return std::find(s.huntSpecies.begin(), s.huntSpecies.end(), species) != s.huntSpecies.end();
}

// Regular map monsters only: wild kibo, random spawns and bosses are separate kinds.
bool HuntPoint(const azur::KiboPoint& point) {
    return point.kind == azur::kKiboFixed || point.kind == azur::kKiboRandom;
}

// The maps a run covers: the current map plus the other large map for the two-map sweep.
std::vector<std::int32_t> HuntMaps(const Settings& s, std::int32_t world) {
    std::vector<std::int32_t> maps{world};
    if (s.dualMap && Transferable(world))
        for (const auto map : kRotation)
            if (map != world) maps.push_back(map);
    return maps;
}

bool HuntMapListed(const std::vector<std::int32_t>& maps, std::int32_t map) {
    return std::find(maps.begin(), maps.end(), map) != maps.end();
}

std::vector<int> HuntAvailableSpecies(const Context& c, std::int32_t world) {
    const auto maps = HuntMaps(c.settings, world);
    std::set<int> species;
    for (const auto& point : c.catalog.Points())
        if (HuntMapListed(maps, point.scene) && HuntPoint(point)) species.insert(point.species);
    return {species.begin(), species.end()};
}

std::vector<int> HuntSelectedSpecies(const Context& c, std::int32_t world) {
    const auto maps = HuntMaps(c.settings, world);
    std::set<int> species;
    for (const auto& point : c.catalog.Points())
        if (HuntMapListed(maps, point.scene) && HuntPoint(point) && HuntPicked(c.settings, point.species))
            species.insert(point.species);
    return {species.begin(), species.end()};
}

std::vector<std::size_t> HuntSelection(const Context& c, const Settings& s, std::int32_t map) {
    std::vector<std::size_t> selected;
    const auto& points = c.catalog.Points();
    for (std::size_t index{}; index < points.size(); ++index) {
        const auto& point = points[index];
        if (point.scene == map && HuntPoint(point) && HuntPicked(s, point.species)) selected.push_back(index);
    }
    return selected;
}

std::size_t HuntStopsOnMap(const Context& c, std::int32_t world) {
    std::size_t total{};
    for (const auto map : HuntMaps(c.settings, world)) {
        total += HuntSelection(c, c.settings, map).size();
        if (total >= kMaximumSpots) return kMaximumSpots;
    }
    return total;
}

// Game thread: the round-level baselines for the sweep that starts now. The session-level limit
// baseline and kill baseline are deliberately not reset here.
bool BeginHuntRound(Context& c, native::Runtime& r) {
    c.hunt_bag_before.reset();
    try { c.hunt_bag_before = BagItems(r); }
    catch (const std::exception& error) {
        Log(c, CABBIRD_CORE_LOG_LEVEL_V1_WARNING, std::string("Bag before hunt: ") + error.what());
    }
    c.hunt_particles_before = {};
    c.hunt_particles_ready = false;
    c.hunt_particle_failures = 0;
    try {
        c.hunt_particles_before = HuntParticleCounts(r);
        c.hunt_particles_ready = true;
    } catch (const std::exception& error) {
        Log(c, CABBIRD_CORE_LOG_LEVEL_V1_WARNING, std::string("Elemental particles before hunt: ") + error.what());
        c.local.error = c.w.Text("hunt.error_particles", "▲ Elemental particle balances are unavailable; try starting again");
        return false;
    }
    c.hunt_next_limit_check = Clock::now();
    c.hunt_done_maps.clear();
    return true;
}

// Game thread: the stops of the run that starts now. One sweep, then the caller stops the run.
bool ElementRun(Context& c, std::int32_t world, native::Runtime& r) {
    const bool fresh = !std::exchange(c.work_planned, true);
    if (!fresh && StopCount(c.s, world) > 0) return true;
    if (c.s.huntSpecies.empty()) {
        c.local.error = c.w.Text("hunt.blocked.empty", "▲ Tick at least one monster in the Elements tab");
        return false;
    }

    const auto maps = HuntMaps(c.s, world);
    const auto& all_points = c.catalog.Points();
    std::set<int> active_set;
    std::vector<Spot> spots;
    for (const auto map : maps) {
        const auto selected = HuntSelection(c, c.s, map);
        if (selected.empty()) continue;
        const auto start = map == world
            ? azur::Vec3{c.local.position.x, c.local.position.y, c.local.position.z}
            : all_points[selected.front()].position;
        for (const auto index : c.catalog.Route(selected, start)) {
            if (spots.size() >= kMaximumSpots) break;
            const auto& point = all_points[index];
            spots.push_back({map, point.position.x, point.position.y, point.position.z});
            active_set.insert(point.species);
        }
        if (spots.size() >= kMaximumSpots) break;
    }
    if (spots.empty()) {
        c.local.error = c.w.Text("hunt.blocked.map", "▲ None of the ticked monsters spawn on the selected maps");
        return false;
    }
    std::vector<int> active(active_set.begin(), active_set.end());
    if (fresh) {
        if (!BeginHuntRound(c, r)) return false;
        c.local.boss_pass = 0;
        c.hunt_limit_particles = c.hunt_particles_before;
        c.hunt_kill_start = c.engine.KillTotal();
        c.hunt_pass = 0;
        c.hunt_waiting = false;
        c.hunt_wait_until = {};
        c.boss_done.clear();
        c.plan = {};
        c.round_wait_until = {};
        c.engine.Resume();
    }
    if (spots == c.s.spots && active == c.s.huntActive) return true;
    c.s.spots = std::move(spots);
    c.s.huntActive = std::move(active);
    {
        std::scoped_lock guard(c.lock);
        c.published.spots = c.s.spots;
        c.published.huntActive = c.s.huntActive;
        c.edits.spots = c.published.spots;
        c.edits.hunt_active = c.published.huntActive;
        PersistDesired(c);
    }
    return true;
}

std::string ElementBlocked(const Context& c) {
    if (c.settings.huntSpecies.empty())
        return c.w.Text("hunt.blocked.empty", "▲ Tick at least one monster in the Elements tab");
    if (HuntStopsOnMap(c, c.shown.world) == 0)
        return c.w.Text("hunt.blocked.map", "▲ None of the ticked monsters spawn on the selected maps");
    return {};
}

// ElementHunt: what the run added to the bag, as the bag looked when the run started.
// Bag items only: currencies and experience are not part of BagManager.getAllItem.
std::optional<std::string> HuntFinishedGains(Context& c, native::Runtime& r) {
    if (!c.hunt_bag_before) return std::nullopt;
    auto before = std::move(*c.hunt_bag_before);
    c.hunt_bag_before.reset();
    std::string gained;
    try {
        for (const auto& [id, count] : BagItems(r)) {
            const auto found = before.find(id);
            const auto more = count - (found == before.end() ? 0 : found->second);
            if (more > 0)
                gained += (gained.empty() ? "" : ", ") + ItemName(r, id) + " x" + std::to_string(more);
        }
    } catch (const std::exception& error) {
        Log(c, CABBIRD_CORE_LOG_LEVEL_V1_WARNING, std::string("Bag after hunt: ") + error.what());
        return std::nullopt;
    }
    return gained;
}

// Elemental particles live in the currency wallet, separate from BagManager common items.
std::uint64_t HuntParticleGain(const std::array<int, 10>& before, const std::array<int, 10>& current) {
    std::uint64_t gained{};
    for (int element = 1; element <= 9; ++element)
        if (current[element] > before[element])
            gained += static_cast<std::uint64_t>(current[element] - before[element]);
    return gained;
}

std::optional<std::string> HuntFinishedParticles(Context& c, native::Runtime& r) {
    if (!c.hunt_particles_ready) return std::nullopt;
    c.hunt_particles_ready = false;
    std::array<int, 10> current{};
    try { current = HuntParticleCounts(r); }
    catch (const std::exception& error) {
        Log(c, CABBIRD_CORE_LOG_LEVEL_V1_WARNING, std::string("Elemental particles after hunt: ") + error.what());
        return std::nullopt;
    }
    std::string gained;
    for (int element = 1; element <= 9; ++element) {
        const int more = current[element] - c.hunt_particles_before[element];
        if (more <= 0) continue;
        const auto element_name = c.w.Text(kHuntParticleElementKeys[element], kHuntParticleElementEnglish[element]);
        const auto particle_name = c.w.Format("hunt.particle_name", "{0} elemental particle", {element_name});
        gained += (gained.empty() ? "" : ", ") + particle_name + " x" + std::to_string(more);
    }
    return gained;
}

void FinishHuntGains(Context& c, native::Runtime& r) noexcept {
    c.hunt_waiting = false;
    c.hunt_wait_until = {};
    try {
        const auto gains = HuntFinishedGains(c, r);
        const bool had_particles = c.hunt_particles_ready;
        const auto particles = HuntFinishedParticles(c, r);
        c.hunt_particle_failures = 0;
        c.hunt_done_maps.clear();
        if (gains) {
            const auto note = gains->empty()
                ? c.w.Text("log.hunt_bag_none", "Round finished; no new bag items")
                : c.w.Format("log.hunt_bag", "Round finished; new bag items: {0}", {*gains});
            c.engine.AddNote(note);
            Log(c, CABBIRD_CORE_LOG_LEVEL_V1_INFO, std::string(kName) + ": " + note);
        }
        if (had_particles && !particles) {
            const auto note = c.w.Text("log.hunt_particles_unavailable",
                "Round finished; elemental particle gains could not be read");
            c.engine.AddNote(note);
            Log(c, CABBIRD_CORE_LOG_LEVEL_V1_WARNING, std::string(kName) + ": " + note);
        } else if (particles) {
            const auto note = particles->empty()
                ? c.w.Text("log.hunt_particles_none", "Round finished; no elemental particles gained")
                : c.w.Format("log.hunt_particles", "Round finished; elemental particles gained: {0}", {*particles});
            c.engine.AddNote(note);
            Log(c, CABBIRD_CORE_LOG_LEVEL_V1_INFO, std::string(kName) + ": " + note);
        }
    } catch (const std::exception& error) {
        c.hunt_done_maps.clear();
        Log(c, CABBIRD_CORE_LOG_LEVEL_V1_WARNING, std::string("Hunt gain summary: ") + error.what());
    } catch (...) {
        c.hunt_done_maps.clear();
    }
}

// Stop conditions for a run: new elemental particles or kills in this run. The wallet is only
// read when a particle limit is configured, at most once per second.
std::optional<std::string> HuntLimitReached(Context& c, native::Runtime& r, Clock::time_point now) {
    if (c.s.huntDropLimit <= 0 && c.s.huntKillLimit <= 0) return std::nullopt;
    if (now < c.hunt_next_limit_check) return std::nullopt;
    c.hunt_next_limit_check = now + 1s;
    if (c.s.huntDropLimit > 0) {
        try {
            const auto current = HuntParticleCounts(r);
            c.hunt_particle_failures = 0;
            if (HuntParticleGain(c.hunt_limit_particles, current) >=
                static_cast<std::uint64_t>(c.s.huntDropLimit))
                return c.w.Format("status.hunt_drop_limit", "Hunt stopped: new elemental particles reached {0}",
                    {std::to_string(c.s.huntDropLimit)});
        } catch (const std::exception& error) {
            ++c.hunt_particle_failures;
            Log(c, CABBIRD_CORE_LOG_LEVEL_V1_WARNING,
                std::string("Elemental particles while checking hunt limits (") +
                std::to_string(c.hunt_particle_failures) + "/3): " + error.what());
            if (c.hunt_particle_failures >= 3)
                return c.w.Text("status.hunt_particles_unavailable",
                    "Hunt stopped: elemental particle balances could not be read");
        }
    }
    if (c.s.huntKillLimit > 0) {
        const auto kills = c.engine.KillTotal();
        if (kills >= c.hunt_kill_start &&
            kills - c.hunt_kill_start >= static_cast<std::uint64_t>(c.s.huntKillLimit))
            return c.w.Format("status.hunt_kill_limit", "Hunt stopped: kills reached {0}",
                {std::to_string(c.s.huntKillLimit)});
    }
    return std::nullopt;
}

void DrawElementSummary(Context& c) {
    const auto species = HuntSelectedSpecies(c, c.shown.world);
    if (species.empty()) return;
    Text(c, c.w.Format("hunt.summary", "Selected: {0} monsters, {1} spawn points",
        {std::to_string(species.size()), std::to_string(HuntStopsOnMap(c, c.shown.world))}));
}

// ElementHunt: the hero takes no damage while the sweep runs; the game's own state comes back after it.
void Invincible(Context& c, native::Runtime& r, bool on) {
    if (!on && !c.god_before) return;
    constexpr std::string_view entities = "Lens.Gameplay.Modules.BigWorld.EntityManager";
    const auto current = r.Value<bool>(r.Invoke(r.Method(entities, "get_IsHeroIgnoreHurt", "System.Boolean", {}, true)));
    const auto* set = r.Method(entities, "SetHeroIgnoreHurt", "System.Void", {"System.Boolean"}, true);
    if (on) {
        if (!c.god_before) c.god_before = current;
        if (!current) { bool value = true; r.Invoke(set, nullptr, {&value}); }
        return;
    }
    if (!*c.god_before && current) { bool value{}; r.Invoke(set, nullptr, {&value}); }
    c.god_before.reset();
}
