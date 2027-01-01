#pragma once
#include <nlohmann/json.hpp>
#include "Gdr.hpp"
#include <algorithm>
#include <cstdint>
#include <cmath>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>

// Macro file readers (pure logic). Layouts of the older bot formats follow matcool/gd-macro-converter (MIT).
namespace afw::macro {

struct Action { double frame; int button; bool p2, down; };
struct Parsed { double fps = 240; std::vector<Action> actions; std::string error; };

struct Bytes {
    std::vector<uint8_t> const& d; size_t p = 0;
    bool has(size_t n) const { return p + n <= d.size(); }
    template <class T> T get() { T v{}; std::memcpy(&v, d.data() + p, sizeof v); p += sizeof v; return v; }
};

inline double number(nlohmann::json const& o, char const* key, double fallback = 0) {
    auto it = o.find(key);
    if (it == o.end()) return fallback;
    if (it->is_boolean()) return it->get<bool>();
    return it->is_number() ? it->get<double>() : fallback;
}

inline void fromJson(nlohmann::json const& j, Parsed& out) {
    if (!j.is_object()) { out.error = "Not a macro file"; return; }
    if (j.contains("inputs") && j["inputs"].is_array()) { // GDR (json or msgpack)
        out.fps = number(j, "framerate", 240);
        if(j.contains("framerate") && (!j["framerate"].is_number() || !std::isfinite(out.fps) || out.fps<=0)) {
            out.error="Invalid GDR frame rate";return;
        }
        for (auto const& i : j["inputs"]) {
            auto btn=number(i,"btn",1);
            auto flag=[&](char const* key) {
                double value=number(i,key,-1);
                return value==0 || value==1;
            };
            if(!i.is_object() || (i.contains("btn") && !i["btn"].is_number()) ||
               !(btn==1 || btn==2 || btn==3) || !i.contains("frame") || !i["frame"].is_number() ||
               !flag("down") || (i.contains("2p") && !flag("2p"))) {
                out.error="Invalid GDR input";return;
            }
            out.actions.push_back({number(i, "frame"), static_cast<int>(btn),
                number(i, "2p") != 0, number(i, "down") != 0});
        }
    } else if (j.contains("events") && j.contains("meta") && j["meta"].is_object()) { // Mega Hack .mhr.json
        out.fps = number(j["meta"], "fps", 240);
        for (auto const& i : j["events"]) if (i.is_object() && i.contains("down"))
            out.actions.push_back({number(i, "frame"), 1, number(i, "p2") != 0, number(i, "down") != 0});
    } else if (j.contains("macro") && j["macro"].is_array()) { // TASBot
        out.fps = number(j, "fps", 240);
        for (auto const& i : j["macro"]) if (i.is_object()) for (int p = 1; p <= 2; ++p) {
            auto key = "player_" + std::to_string(p);
            double click = number(i, (key + "_click").c_str());
            if (i.contains(key) && i[key].is_object()) click = number(i[key], "click", click);
            if (click != 0) out.actions.push_back({number(i, "frame"), 1, p == 2, click == 1});
        }
    } else if (j.contains("Echo Replay")) {
        out.fps = number(j, "FPS", 240);
        double start = number(j, "Starting Frame");
        for (auto const& i : j["Echo Replay"]) if (i.is_object())
            out.actions.push_back({number(i, "Frame") + start, 1, number(i, "Player 2") != 0, number(i, "Hold") != 0});
    } else out.error = "Unknown JSON macro";
}

// Match the native AFW reader on the first import, before Pathfinder sees
// the guide. Repeated key states are not new edges. Preserve original ties.
inline bool timeline(Parsed& data,double offset) {
    if(!data.error.empty() || !std::isfinite(data.fps) || data.fps<=0 || !std::isfinite(offset)) return false;
    for(auto& a:data.actions) {
        double t=a.frame*240./data.fps+1.+offset;
        if(!std::isfinite(t) || t>1.e8 || t< -1.e8 || a.button<1 || a.button>3) return false;
        a.frame=std::max(0.,t);
    }
    std::stable_sort(data.actions.begin(),data.actions.end(),[](auto const& a,auto const& b){
        return a.frame<b.frame;
    });
    bool held[2][4]{};
    std::size_t n=0;
    for(auto a:data.actions) {
        auto& down=held[a.p2][a.button];
        if(down==a.down) continue;
        down=a.down;
        data.actions[n++]=a;
    }
    data.actions.resize(n);
    return n>0 && n<=20000;
}

// name must be lowercase
inline Parsed parse(std::vector<uint8_t> data, std::string const& name) {
    Parsed out;
    auto ends = [&](char const* e) { std::string s = e; return name.size() >= s.size() && name.compare(name.size() - s.size(), s.size(), s) == 0; };
    Bytes b{data};
    if (ends(".gdr2")) {
        auto res = GdrReplay::importData(std::span<uint8_t>(data));
        if (res.isErr()) out.error = "Invalid GDR2 file";
        else {
            auto const& r = res.unwrap();
            out.fps = r.framerate;
            for (auto const& i : r.inputs) out.actions.push_back({static_cast<double>(i.frame), i.button, i.player2, i.down});
        }
    } else if (ends(".gdr")) {
        auto j = nlohmann::json::from_msgpack(data, true, false);
        if (j.is_discarded()) j = nlohmann::json::parse(data.begin(), data.end(), nullptr, false);
        fromJson(j, out);
    } else if (ends(".json")) {
        fromJson(nlohmann::json::parse(data.begin(), data.end(), nullptr, false), out);
    } else if (ends(".zbf")) {
        if (!b.has(8)) { out.error = "Empty file"; return out; }
        float delta = b.get<float>(), speed = b.get<float>();
        out.fps = delta > 0 && speed > 0 ? 1.0 / delta / speed : 240;
        while (b.has(6)) {
            auto frame = b.get<uint32_t>();
            bool down = b.get<uint8_t>() == 0x31, p1 = b.get<uint8_t>() == 0x31;
            out.actions.push_back({static_cast<double>(frame), 1, !p1, down});
        }
    } else if (ends(".kd")) {
        if (!b.has(4)) { out.error = "Empty file"; return out; }
        out.fps = b.get<float>();
        while (b.has(6)) {
            auto frame = b.get<uint32_t>();
            bool down = b.get<uint8_t>() != 0, p2 = b.get<uint8_t>() != 0;
            out.actions.push_back({static_cast<double>(frame), 1, p2, down});
        }
    } else if (ends(".replay")) {
        if (!b.has(10) || std::memcmp(data.data(), "RPLY", 4) != 0 || data[4] != 2 || data[5] != 1)
            out.error = "Only frame based ReplayBot v2 is supported";
        else {
            b.p = 6;
            out.fps = b.get<float>();
            while (b.has(5)) {
                auto frame = b.get<uint32_t>();
                auto st = b.get<uint8_t>();
                out.actions.push_back({static_cast<double>(frame), 1, (st >> 1) != 0, (st & 1) != 0});
            }
        }
    } else if (ends(".xbot")) {
        std::istringstream in(std::string(data.begin(), data.end()));
        std::string word, mode;
        in >> word >> out.fps >> mode;
        if (mode != "frames") out.error = "Only frame based xBot macros are supported";
        else for (int st; in >> st;) {
            double frame;
            if (!(in >> frame)) break;
            out.actions.push_back({frame, 1, (st >> 1) != 0, (st & 1) != 0});
        }
    } else out.error = "Format not supported";
    if (out.error.empty() && out.actions.empty()) out.error = "The macro has no inputs";
    if(out.error.empty() && (!std::isfinite(out.fps) || out.fps<=0)) out.error="Invalid macro frame rate";
    return out;
}

} // namespace afw::macro
