// Station's API for FRust scripts, through the real ScriptRunner and the real Station declarations
// (StationAgentApi.frust), against a fake host that records what a script did. The fake stands in for the
// project; what this proves is that every declared function reaches the host with the right arguments, that
// values come back correctly (numbers, decimals, text), and that failures carry their reason.

#include "../Source/Agent/StationScriptApi.h"

#include <BuiltInFrustData.h>

#include <cmath>
#include <iostream>
#include <mutex>
#include <string>
#include <vector>

namespace
{
int failures = 0;

void check(bool ok, const std::string& what)
{
    std::cout << (ok ? "PASS  " : "FAIL  ") << what << std::endl;
    if (! ok)
        ++failures;
}

bool contains(const std::string& text, const std::string& part)
{
    return text.find(part) != std::string::npos;
}

class FakeHost final : public StationAgentHost
{
public:
    struct Track { std::string name; double volumeDb = 0.0; double pan = 0.0; bool muted = false; bool soloed = false; };
    std::vector<Track> tracks;
    bool playing = false;
    int mainThreadCalls = 0;

    std::string projectSummary() override { return std::to_string(tracks.size()) + " track(s), " + (playing ? "playing" : "stopped"); }
    int trackCount() override { return (int) tracks.size(); }
    std::string trackName(int t) override { return has(t) ? tracks[(size_t) t - 1].name : ""; }
    double trackVolumeDb(int t) override { return has(t) ? tracks[(size_t) t - 1].volumeDb : -60.0; }
    double trackPan(int t) override { return has(t) ? tracks[(size_t) t - 1].pan : 0.0; }
    bool trackMuted(int t) override { return has(t) && tracks[(size_t) t - 1].muted; }
    bool trackSoloed(int t) override { return has(t) && tracks[(size_t) t - 1].soloed; }

    int addTrack(const std::string& name, std::string&) override
    {
        tracks.push_back({ name.empty() ? "Track " + std::to_string(tracks.size() + 1) : name });
        return (int) tracks.size();
    }
    bool setTrackName(int t, const std::string& n, std::string& e) override { if (! ok(t, e)) return false; tracks[(size_t) t - 1].name = n; return true; }
    bool setTrackVolumeDb(int t, double db, std::string& e) override
    {
        if (! ok(t, e)) return false;
        if (db < station_agent::minVolumeDb || db > station_agent::maxVolumeDb) { e = "Volume must be between -60 and 0 dB."; return false; }
        tracks[(size_t) t - 1].volumeDb = db;
        return true;
    }
    bool setTrackPan(int t, double p, std::string& e) override
    {
        if (! ok(t, e)) return false;
        if (p < -1.0 || p > 1.0) { e = "Pan must be between -1.0 and 1.0."; return false; }
        tracks[(size_t) t - 1].pan = p;
        return true;
    }
    bool setTrackMuted(int t, bool m, std::string& e) override { if (! ok(t, e)) return false; tracks[(size_t) t - 1].muted = m; return true; }
    bool setTrackSoloed(int t, bool s, std::string& e) override { if (! ok(t, e)) return false; tracks[(size_t) t - 1].soloed = s; return true; }
    bool transportPlay(std::string&) override { playing = true; return true; }
    bool transportStop(std::string&) override { playing = false; return true; }

    // Assets and renders: a catalog in memory, standing in for the project's VFS container.
    struct Asset { std::string id; std::string name; std::string kind; int version = 1; std::string resourceKey; };
    std::vector<Asset> assets;
    std::vector<RenderRequest> renders;
    std::vector<std::pair<int, std::string>> placed;

    int assetCount() override { return (int) assets.size(); }
    std::string assetId(int i) override { return i >= 1 && i <= (int) assets.size() ? assets[(size_t) i - 1].id : ""; }
    std::string assetName(const std::string& id) override { auto* a = find(id); return a ? a->name : ""; }
    std::string assetKind(const std::string& id) override { auto* a = find(id); return a ? a->kind : ""; }
    std::string assetVersionId(const std::string& id) override { auto* a = find(id); return a ? a->id + "@" + std::to_string(a->version) : ""; }
    std::string assetResourceKey(const std::string& id) override { auto* a = find(id); return a ? a->resourceKey : ""; }
    std::string findAssetByResourceKey(const std::string& key) override
    {
        for (auto& a : assets)
            if (! key.empty() && a.resourceKey == key)
                return a.id;
        return {};
    }
    bool placeAsset(int t, const std::string& id, double, std::string& e) override
    {
        if (! ok(t, e)) return false;
        if (find(id) == nullptr) { e = "There is no asset " + id + "."; return false; }
        placed.push_back({ t, id });
        return true;
    }
    std::string renderToAsset(const RenderRequest& r, std::string& e) override
    {
        if (r.track != 0 && ! ok(r.track, e)) return {};
        if (r.bitsPerSample != 16 && r.bitsPerSample != 24 && r.bitsPerSample != 32) { e = "bits must be 16, 24 or 32."; return {}; }
        renders.push_back(r);
        for (auto& a : assets)
            if (! r.resourceKey.empty() && a.resourceKey == r.resourceKey)
            {
                ++a.version;
                return a.id;
            }
        assets.push_back({ "asset:" + std::to_string(assets.size() + 1), r.name, "render", 1, r.resourceKey });
        return assets.back().id;
    }

private:
    Asset* find(const std::string& id)
    {
        for (auto& a : assets)
            if (a.id == id)
                return &a;
        return nullptr;
    }
    bool has(int t) const { return t >= 1 && t <= (int) tracks.size(); }
    bool ok(int t, std::string& e) const
    {
        if (has(t)) return true;
        e = "There is no track " + std::to_string(t) + ".";
        return false;
    }
};

std::string apiText()
{
    int size = 0;
    const char* data = BuiltInFrustData::getNamedResource("StationAgentApi_frust", size);
    return data != nullptr ? std::string(data, (size_t) size) : std::string();
}
}

int main()
{
    FakeHost host;
    creation::frust::ScriptRunner runner(station_script::makeApi(host, apiText()),
                                         [](const std::function<void()>& work) { work(); return true; });

    check(! apiText().empty(), "Station's API declarations are embedded");

    // Build a small project with one script.
    auto result = runner.runBlocking(
        "pub fn run() -> String = {\n"
        "    let a = station_track_add(\"Bass\");\n"
        "    let b = station_track_add(\"\");\n"
        "    station_track_set_volume_db(a, -6.0);\n"
        "    station_track_set_pan(a, -0.5);\n"
        "    station_track_set_muted(b, 1);\n"
        "    station_track_set_soloed(a, 1);\n"
        "    station_track_set_name(b, \"Drums\");\n"
        "    station_transport_play();\n"
        "    station_log(station_project_summary());\n"
        "    station_track_name(a)\n"
        "}\n");
    check(result.ok, "a script using the Station API compiles and runs: " + result.error + (result.diagnostics.empty() ? "" : " / " + result.diagnostics[0].message));
    check(host.tracks.size() == 2 && host.tracks[0].name == "Bass" && host.tracks[1].name == "Drums", "tracks were added and renamed");
    check(host.tracks[0].volumeDb == -6.0 && host.tracks[0].pan == -0.5, "volume (decimal) and pan reached the host");
    check(host.tracks[1].muted && ! host.tracks[0].muted && host.tracks[0].soloed, "mute and solo reached the host");
    check(host.playing, "the transport was started");
    check(contains(result.output, "2 track(s), playing") && contains(result.output, "Bass"), "text comes back from the host: " + result.output);

    // Reading back.
    auto readBack = runner.runBlocking(
        "pub fn run() -> String = {\n"
        "    let n = station_track_count();\n"
        "    let db = station_track_volume_db(1);\n"
        "    let muted = station_track_muted(2);\n"
        "    if (n == 2) {\n"
        "        if (muted == 1) {\n"
        "            station_track_name(2)\n"
        "        } else {\n"
        "            \"not muted\"\n"
        "        }\n"
        "    } else {\n"
        "        \"wrong count\"\n"
        "    }\n"
        "}\n");
    check(readBack.ok && contains(readBack.output, "Drums"), "a script can read the project back: " + readBack.output + readBack.error);

    // Numbers can be reported without formatting them in FRust.
    auto logged = runner.runBlocking(
        "pub fn run() -> String = {\n"
        "    station_log_i64(\"tracks\", station_track_count());\n"
        "    station_log_f64(\"volume\", station_track_volume_db(1));\n"
        "    station_log_f64(\"pan\", station_track_pan(1));\n"
        "    \"done\"\n"
        "}\n");
    check(logged.ok && contains(logged.output, "tracks: 2") && contains(logged.output, "volume: -6") && contains(logged.output, "pan: -0.5"),
          "numbers are reported as label: value lines: " + logged.output + logged.error);

    // Failures carry their reason.
    auto failure = runner.runBlocking(
        "pub fn run() -> String = {\n"
        "    let ok = station_track_set_volume_db(9, -3.0);\n"
        "    if (ok == 0) {\n"
        "        station_last_error()\n"
        "    } else {\n"
        "        \"unexpectedly worked\"\n"
        "    }\n"
        "}\n");
    check(failure.ok && contains(failure.output, "no track 9"), "a failed call returns 0 and station_last_error says why: " + failure.output);

    auto outOfRange = runner.runBlocking(
        "pub fn run() -> String = {\n"
        "    let ok = station_track_set_volume_db(1, 12.0);\n"
        "    if (ok == 0) {\n"
        "        station_last_error()\n"
        "    } else {\n"
        "        \"unexpectedly worked\"\n"
        "    }\n"
        "}\n");
    check(outOfRange.ok && contains(outOfRange.output, "-60 and 0") && host.tracks[0].volumeDb == -6.0, "an out-of-range volume is refused and changes nothing: " + outOfRange.output);

    // Rendering and publishing: the request reaches the host intact, the asset id comes back, and the same resource key
    // republishes the same asset as a new version.
    auto rendered = runner.runBlocking(
        "pub fn run() -> String = {\n"
        "    let a = station_render_asset(\"Confirm\", \"strataforge/ui/confirm\", 2, 1.5, 3.0);\n"
        "    let b = station_render_asset_with(\"Confirm\", \"strataforge/ui/confirm\", 0, 0.0, 0.0, 2.5, 44100, 16, -1.0);\n"
        "    station_log(a);\n"
        "    station_log(station_asset_version_id(b));\n"
        "    station_log(station_asset_find(\"strataforge/ui/confirm\"));\n"
        "    station_asset_resource_key(a)\n"
        "}\n");
    check(rendered.ok, "a script can render and publish: " + rendered.error + (rendered.diagnostics.empty() ? "" : " / " + rendered.diagnostics[0].message));
    check(host.renders.size() == 2, "both renders reached the host");
    if (host.renders.size() == 2)
    {
        const auto& first = host.renders[0];
        const auto& second = host.renders[1];
        check(first.name == "Confirm" && first.resourceKey == "strataforge/ui/confirm" && first.track == 2 && first.startSeconds == 1.5
                  && first.lengthSeconds == 3.0 && first.bitsPerSample == 24 && first.sampleRate == 48000.0 && first.normalizeDb == 0.0,
              "station_render_asset passes name, key, track and range, with the default format");
        check(second.track == 0 && second.tailSeconds == 2.5 && second.sampleRate == 44100.0 && second.bitsPerSample == 16 && second.normalizeDb == -1.0,
              "station_render_asset_with passes tail, sample rate, bits and normalizing");
    }
    check(host.assets.size() == 1 && contains(rendered.output, "asset:1@2") && contains(rendered.output, "strataforge/ui/confirm"),
          "publishing again under the same key is a new version of the same asset: " + rendered.output);

    auto badRender = runner.runBlocking(
        "pub fn run() -> String = {\n"
        "    let a = station_render_asset_with(\"X\", \"\", 0, 0.0, 1.0, 0.0, 48000, 12, 0.0);\n"
        "    if (text_equals(a, \"\")) {\n"
        "        station_last_error()\n"
        "    } else {\n"
        "        \"unexpectedly worked\"\n"
        "    }\n"
        "}\n");
    check(badRender.ok && contains(badRender.output, "16, 24 or 32"), "a failed render returns \"\" and station_last_error says why: " + badRender.output);

    auto placedAsset = runner.runBlocking(
        "pub fn run() -> String = {\n"
        "    let n = station_asset_count();\n"
        "    let first = station_asset_id(1);\n"
        "    station_log(station_asset_kind(first));\n"
        "    station_log_i64(\"placed\", station_clip_place_asset(1, first, 4.0));\n"
        "    station_log_i64(\"missing\", station_clip_place_asset(1, \"asset:nope\", 0.0));\n"
        "    station_log_i64(\"count\", n);\n"
        "    station_asset_name(first)\n"
        "}\n");
    check(placedAsset.ok && contains(placedAsset.output, "render") && contains(placedAsset.output, "placed: 1") && contains(placedAsset.output, "missing: 0")
              && contains(placedAsset.output, "Confirm") && host.placed.size() == 1 && host.placed[0].first == 1,
          "a script can list assets and place one on a track: " + placedAsset.output + placedAsset.error);

    // dB and gain.
    check(station_agent::gainFromDb(0.0) == 1.0f && station_agent::gainFromDb(-60.0) == 0.0f, "0 dB is the top of the fader and -60 dB is silence");
    const float half = station_agent::gainFromDb(-6.0);
    check(half > 0.50f && half < 0.51f, "-6 dB is about half the fader's gain");
    check(std::abs(station_agent::dbFromGain(station_agent::gainFromDb(-12.0)) - (-12.0)) < 0.01, "gain and dB convert back and forth");

    std::cout << (failures == 0 ? "ALL PASSED" : "FAILURES: " + std::to_string(failures)) << std::endl;
    return failures == 0 ? 0 : 1;
}
