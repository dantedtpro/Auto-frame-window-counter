#include "Session.hpp"
#include <Geode/binding/MusicDownloadManager.hpp>
#include <cstdio>
#include <map>
#include <memory>

using namespace geode::prelude;

// Graba el replay a MP4 con ffmpeg.exe (en la carpeta de config del mod o en el PATH).
namespace afw {
namespace {
struct Video {
    FILE* pipe = nullptr;
    Ref<CCRenderTexture> target;
    std::vector<uint8_t> pixels;
    int width = 0, height = 0, fps = 60;
    double intro = 0, songStart = 0;
    long frames = 0;
    std::vector<std::pair<int, std::string>> sounds; // {ms, archivo}
    std::filesystem::path out, song;
} v;

std::string ffmpeg() {
    auto local = configDir() / "ffmpeg.exe";
    std::error_code ec;
    return std::filesystem::exists(local, ec) ? "\"" + local.string() + "\"" : "ffmpeg";
}

void say(std::string const& text) { Notification::create(text, NotificationIcon::Info)->show(); }
} // namespace

bool recording() { return v.pipe != nullptr; }
void videoSound(std::string const& file) {
    if (v.pipe) v.sounds.push_back({static_cast<int>(v.frames * 1000 / v.fps), file});
}
int videoFps() { return v.fps; }

void captureFrame(int copies) {
    if (!v.pipe) return;
    v.target->beginWithClear(0, 0, 0, 1);
    CCDirector::get()->getRunningScene()->visit();
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, v.width, v.height, GL_RGBA, GL_UNSIGNED_BYTE, v.pixels.data());
    v.target->end();
    v.frames += copies;
    for (int i = 0; i < copies; ++i)
        if (std::fwrite(v.pixels.data(), 1, v.pixels.size(), v.pipe) != v.pixels.size())
            return stopBusy("ffmpeg closed: check that it is installed");
}

void recordVideo() {
#ifdef GEODE_IS_WINDOWS
    if (busy()) return stopBusy("Cancelado");
    auto pl = PlayLayer::get();
    if (!pl) return say("Record from play mode");
    if (state().results.empty()) return say("Analyze the level first");
    auto size = CCDirector::get()->getWinSize();
    v.target = CCRenderTexture::create(static_cast<int>(size.width), static_cast<int>(size.height));
    auto texture = v.target->getSprite()->getTexture();
    v.width = texture->getPixelsWide();
    v.height = texture->getPixelsHigh();
    v.pixels.resize(static_cast<size_t>(v.width) * v.height * 4);
    v.fps = static_cast<int>(Mod::get()->getSettingValue<int64_t>("video-fps"));
    int lines = static_cast<int>(Mod::get()->getSettingValue<int64_t>("video-height"));
    auto dir = saveDir() / "videos";
    (void) utils::file::createDirectoryAll(utf(dir));
    v.out = dir / fmt::format("{}-{}.mp4", pl->m_level->m_levelID.value(), std::time(nullptr));
    auto command = fmt::format("{} -y -loglevel error -f rawvideo -pix_fmt rgba -s {}x{} -r {} -i - "
        "-vf vflip,scale=-2:{} -c:v libx264 -preset veryfast -crf 18 -pix_fmt yuv420p \"{}\"",
        ffmpeg(), v.width, v.height, v.fps, lines, (v.out).string());
    v.pipe = _popen(("\"" + command + "\"").c_str(), "wb");
    if (!v.pipe) return say("Could not start ffmpeg");

    auto level = pl->m_level;
    v.song = level->m_songID > 0 ? std::filesystem::path(std::string(MusicDownloadManager::sharedState()->pathForSong(level->m_songID)))
        : std::filesystem::path(std::string(CCFileUtils::get()->fullPathForFilename(level->getAudioFileName().c_str(), false)));
    v.songStart = pl->m_levelSettings->m_songOffset;
    v.intro = 0;
    v.frames = 0;
    v.sounds.clear();

    togglePlayback(); // arranca el replay; showIntro pone introLeft si esta activada
    if (state().mode != Mode::Play) return (void) _pclose(std::exchange(v.pipe, nullptr));
    if (Mod::get()->getSettingValue<bool>("intro")) {
        v.intro = state().introLeft;
        captureFrame(static_cast<int>(v.intro * v.fps));
        state().introLeft = 0;
    }
#else
    say("Recording works on Windows only");
#endif
}

// cierra el video y le suma la cancion del nivel
void finishVideo() {
#ifdef GEODE_IS_WINDOWS
    if (!v.pipe) return;
    auto pipe = std::exchange(v.pipe, nullptr);
    for (int i = 0; i < v.fps * 2; ++i) std::fwrite(v.pixels.data(), 1, v.pixels.size(), pipe); // 2 s al final
    if (_pclose(pipe) != 0) return say("ffmpeg failed to create the video");
    std::error_code ec;
    bool song = Mod::get()->getSettingValue<bool>("video-audio") && std::filesystem::exists(v.song, ec);
    if (song || !v.sounds.empty()) {
        auto final = v.out;
        final.replace_extension(".audio.mp4");
        std::string inputs, filter, mix;
        int index = 1, parts = 0;
        if (song) {
            inputs += fmt::format(" -ss {} -i \"{}\"", v.songStart, v.song.string());
            filter += fmt::format("[{}:a]adelay={}:all=1,apad[song];", index++, static_cast<int>(v.intro * 1000));
            mix += "[song]";
            ++parts;
        }
        std::map<std::string, std::vector<int>> byFile;
        for (auto const& [ms, file] : v.sounds) byFile[file].push_back(ms);
        for (auto const& [file, times] : byFile) {
            inputs += fmt::format(" -i \"{}\"", file);
            filter += fmt::format("[{}:a]asplit={}", index, times.size());
            for (size_t i = 0; i < times.size(); ++i) filter += fmt::format("[a{}x{}]", index, i);
            filter += ";";
            for (size_t i = 0; i < times.size(); ++i) {
                filter += fmt::format("[a{0}x{1}]adelay={2}:all=1[d{0}x{1}];", index, i, times[i]);
                mix += fmt::format("[d{}x{}]", index, i);
                ++parts;
            }
            ++index;
        }
        filter += mix + fmt::format("amix=inputs={}:normalize=0:dropout_transition=0,apad[out]", parts);
        auto script = v.out.parent_path() / "filter.txt";
        (void) utils::file::writeString(utf(script), filter);
        auto command = fmt::format("{} -y -loglevel error -i \"{}\"{} -/filter_complex \"{}\" -map 0:v -map \"[out]\" "
            "-c:v copy -c:a aac -shortest \"{}\"", ffmpeg(), v.out.string(), inputs, script.string(), final.string());
        auto mux = _popen(("\"" + command + "\"").c_str(), "r");
        if (mux && _pclose(mux) == 0) std::filesystem::remove(v.out, ec);
    }
    utils::file::openFolder(utf(v.out.parent_path()));
    say("Video saved");
#endif
}

} // namespace afw
