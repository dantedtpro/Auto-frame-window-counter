#include "Session.hpp"
#include <Geode/binding/MusicDownloadManager.hpp>
#include <cstdio>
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
    std::filesystem::path out, song;
} v;

std::string ffmpeg() {
    auto local = Mod::get()->getConfigDir() / "ffmpeg.exe";
    std::error_code ec;
    return std::filesystem::exists(local, ec) ? "\"" + local.string() + "\"" : "ffmpeg";
}

void say(std::string const& text) { Notification::create(text, NotificationIcon::Info)->show(); }
} // namespace

bool recording() { return v.pipe != nullptr; }
int videoFps() { return v.fps; }

void captureFrame(int copies) {
    if (!v.pipe) return;
    v.target->beginWithClear(0, 0, 0, 1);
    CCDirector::get()->getRunningScene()->visit();
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, v.width, v.height, GL_RGBA, GL_UNSIGNED_BYTE, v.pixels.data());
    v.target->end();
    for (int i = 0; i < copies; ++i)
        if (std::fwrite(v.pixels.data(), 1, v.pixels.size(), v.pipe) != v.pixels.size())
            return stopBusy("ffmpeg se cerro: revisa que este instalado");
}

void recordVideo() {
#ifdef GEODE_IS_WINDOWS
    if (busy()) return stopBusy("Cancelado");
    auto pl = PlayLayer::get();
    if (!pl) return say("El video se graba desde el modo juego");
    if (state().results.empty()) return say("Primero analiza el nivel");
    auto size = CCDirector::get()->getWinSize();
    v.target = CCRenderTexture::create(static_cast<int>(size.width), static_cast<int>(size.height));
    auto texture = v.target->getSprite()->getTexture();
    v.width = texture->getPixelsWide();
    v.height = texture->getPixelsHigh();
    v.pixels.resize(static_cast<size_t>(v.width) * v.height * 4);
    v.fps = static_cast<int>(Mod::get()->getSettingValue<int64_t>("video-fps"));
    int lines = static_cast<int>(Mod::get()->getSettingValue<int64_t>("video-height"));
    auto dir = Mod::get()->getSaveDir() / "videos";
    (void) utils::file::createDirectoryAll(dir);
    v.out = dir / fmt::format("{}-{}.mp4", pl->m_level->m_levelID.value(), std::time(nullptr));
    auto command = fmt::format("{} -y -loglevel error -f rawvideo -pix_fmt rgba -s {}x{} -r {} -i - "
        "-vf vflip,scale=-2:{} -c:v libx264 -preset veryfast -crf 18 -pix_fmt yuv420p \"{}\"",
        ffmpeg(), v.width, v.height, v.fps, lines, (v.out).string());
    v.pipe = _popen(("\"" + command + "\"").c_str(), "wb");
    if (!v.pipe) return say("No se pudo abrir ffmpeg");

    auto level = pl->m_level;
    v.song = level->m_songID > 0 ? std::filesystem::path(std::string(MusicDownloadManager::sharedState()->pathForSong(level->m_songID)))
        : std::filesystem::path(std::string(CCFileUtils::get()->fullPathForFilename(level->getAudioFileName().c_str(), false)));
    v.songStart = pl->m_levelSettings->m_songOffset;
    v.intro = 0;

    togglePlayback(); // arranca el replay; showIntro pone introLeft si esta activada
    if (state().mode != Mode::Play) return (void) _pclose(std::exchange(v.pipe, nullptr));
    if (Mod::get()->getSettingValue<bool>("intro")) {
        v.intro = state().introLeft;
        captureFrame(static_cast<int>(v.intro * v.fps));
        state().introLeft = 0;
    }
#else
    say("La grabacion es solo para Windows");
#endif
}

// cierra el video y le suma la cancion del nivel
void finishVideo() {
#ifdef GEODE_IS_WINDOWS
    if (!v.pipe) return;
    auto pipe = std::exchange(v.pipe, nullptr);
    for (int i = 0; i < v.fps * 2; ++i) std::fwrite(v.pixels.data(), 1, v.pixels.size(), pipe); // 2 s al final
    if (_pclose(pipe) != 0) return say("ffmpeg fallo al crear el video");
    std::error_code ec;
    if (Mod::get()->getSettingValue<bool>("video-audio") && std::filesystem::exists(v.song, ec)) {
        auto final = v.out;
        final.replace_extension(".audio.mp4");
        auto command = fmt::format("{} -y -loglevel error -i \"{}\" -ss {} -i \"{}\" -af \"adelay={}:all=1,apad\" "
            "-c:v copy -c:a aac -shortest \"{}\"", ffmpeg(), (v.out).string(), v.songStart,
            (v.song).string(), static_cast<int>(v.intro * 1000), (final).string());
        auto mux = _popen(("\"" + command + "\"").c_str(), "r");
        if (mux && _pclose(mux) == 0) std::filesystem::remove(v.out, ec);
    }
    utils::file::openFolder(v.out.parent_path());
    say("Video guardado");
#endif
}

} // namespace afw
