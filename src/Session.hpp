#pragma once
#include <Geode/Geode.hpp>
#include "Analyzer.hpp"
#include "TrialCache.hpp"
#include "AnalysisPlan.hpp"
#include "Optimizer.hpp"
#include "Framegaps.hpp"
#include "Precision.hpp"
#include "Coach.hpp"
#include "Diff.hpp"
#include "Notes.hpp"
#include "Report.hpp"
#include <map>
#include <set>
#include <array>
#include <chrono>
#include <filesystem>
#include <cmath>
#include <optional>

namespace afw {

struct Input {
    double time;              // frame (240 TPS) + fraccion
    int button;
    bool p1, down;
    float x = 0, y = 0;       // posicion del jugador
    bool hold = false;        // ship/wave/robot/swing: el release importa (en releases)
    bool fly = false;         // ship/wave/swing: se maniobra todo el tiempo
    float x2 = 0, y2 = 0;     // segundo jugador en dual
    int mode = 0;             // 0 cubo, 1 ship, 2 ball, 3 ufo, 4 wave, 5 robot, 6 spider, 7 swing
    bool sharedDual=false;
    bool practiceSeam=false;
};

struct Run {
    std::vector<Input> inputs;
    int end = 0;              // ultimo frame alcanzado
    bool completed = false;
    bool imported = false;    // macro de otro bot: tus intentos no la pisan
    bool stitched = false;    // armado con tramos de practica
};

struct Result {
    double time; int button; bool p1, down; double window; std::string tag;
    double early = 0, late = 0; float x = 0, y = 0;
    float x2 = 0, y2 = 0;
    Habit habit;
    bool checked = false, buffered = false, joined = false;
    bool routeChanged = false, holdTested = false, needsHold = false, holdChanged = false;
    bool extra = false;       // se puede sacar sin morir
    double move = 0, gain = 0; // ruta: mover este click agranda la ventana siguiente
    bool stale = false;       // el nivel cambio despues de medirlo
    double shift = 0, delta = 0; // reparacion: corrimiento y cambio de ancho
    double chainLo = -1, chainHi = -1; // ventana del siguiente segun donde hagas este
    std::string note;         // aclaracion para el HUD
    bool hit = false;
    bool fine = false;        // medido con decimales
    int mode = 0;         // lo clickeaste en este intento
    bool sharedDual=false;
    skill::Data personal;
    bool valid() const { return tag != "desync" && tag != "?" && tag != "skip"; }
    std::string classification() const {
        if (stale) return "Outdated";
        if (!down) return "Release";
        if (!checked) return "Untested";
        return extra ? (routeChanged ? "Route" : "Skip") : "Required";
    }
    std::string traits() const {
        if (!down || stale || !checked) return {};
        std::string text = joined ? "Keep" : buffered ? "Buffer" : "";
        if (needsHold || holdChanged) {
            if (!text.empty()) text += " + ";
            text += needsHold ? "Hold" : "Length";
        }
        return text;
    }
};

// Geode 6 usa asp::fs::Path; aca se trabaja con std::filesystem
inline std::filesystem::path saveDir() { return std::filesystem::path(geode::Mod::get()->getSaveDir().native()); }
inline std::filesystem::path configDir() { return std::filesystem::path(geode::Mod::get()->getConfigDir().native()); }
inline std::string utf(std::filesystem::path const& p) { auto u = p.u8string(); return {u.begin(), u.end()}; }

struct FoundMacro {
    std::filesystem::path path;
    std::string name, folder;
    uint64_t time=0;
    std::uintmax_t size = 0;
    std::string source, type, date;
    bool operator==(FoundMacro const&) const = default;
};

enum class Mode { Record, Play, Analyze };

struct Fix { double press, release; int kind; }; // 0 mover, 1 saltear, 2 micro-click

struct State {
    Mode mode = Mode::Record;
    int tick = 0;
    double accum = 0, fullStep = 0;
    bool injecting = false, resetting = false, dead = false, completed = false;
    int deathTick = -1;
    int finishTick=-1;
    double deathPercent=-1, bestPercent=-1, cutPercent=-1;
    bool cutRun=false, reportedDeath=false,previousCut=false;
    double previousPercent=-1;
    uint64_t previousMap=0;
    std::string analysisNotice;

    std::optional<Input> nerfFocus;
    bool nerfMatched=false;
    Run analyzed, optimized;
    uint64_t skillRevision=0,skillEpoch=1;
    std::filesystem::path latestRoute;
    opt::Search optimization;
    Run cur, last, macro;     // macro = copia que se reproduce
    std::vector<Input> queue; // inputs de esta pasada
    size_t next = 0;
    std::vector<Input> pending[2]; // sub-frame, [0]=P1 [1]=P2

    std::vector<Result> results;
    size_t index = 0;
    int referenceThrough=-1;
    bool libraryRun=false, alignReference=false;
    std::string profile;
    bool requestLibrary=false;
    bool timingSettings=false, untilNext=false, invalidTiming=false;
    int surviveFrames=0, marginFrames=0;
    std::optional<Search> search;
    int div = 1;

    bool oldTest = false;
    int attempts = 0, jumps = 0, clicks = 0;

    std::vector<Obj> objects; // foto del nivel (editor)
    uint64_t seen = 0, savedHash = 0;
    bool tracking = false;
    std::vector<Result> old;
    std::vector<Fix> fixes;
    size_t fix = 0;
    bool canRepair = false;
    double pendingShift = 0;
    bool fresh = false;       // run nuevo en el editor: analizar solo
    size_t culprit = 0;
    int goal = 0, repairs = 0;
    double broken = -1;
    std::vector<std::pair<double, double>> moved; // {tiempo nuevo, corrimiento}
    cocos2d::CCPoint camera;
    float zoom = 1;
    std::map<size_t, std::string> notes; // nota pendiente por tiempo del click
    std::vector<Input> targets; // solo estos clicks (al editar)
    bool checkpointIO=false;
    int restoredAt=-1;
    size_t restoredInputs=0;
    bool held[2][4] = {};        // botones apretados en el intento
    bool out = false;            // el ultimo click quedo fuera de su ventana
    bool showInEditor = false;   // ventanas visibles en el editor (se apaga al salir)
    size_t other = SIZE_MAX;     // segundo click a probar al reparar
    bool temporary = false, wantTemporary = false; // analisis rapido: no se guarda ni queda en el nivel
    std::vector<Result> backup;  // analisis anterior, por si se cancela
    bool restore = false;
    std::chrono::steady_clock::time_point feedbackAt;
    int baseDiv = 1;             // decimales pedidos; div es el de la prueba actual
    bool fixing = false;         // corrigiendo una macro desincronizada
    struct Saved { int tick; std::vector<Input> inputs; };
    std::map<CheckpointObject*, Saved> practice; // tramos grabados en practica
    double linked = 0;           // L* encadenada
    plan::AnalysisTime eta;
    std::vector<size_t> pressPrefix;
    std::chrono::steady_clock::time_point mapAt;
    std::chrono::steady_clock::time_point clickAt;
    int adapt = 0;               // reintentos moviendo el siguiente press
    struct Slice { float x = 0, min = 0, lo = 0, hi = 0, max = 0, half = 15, lift = 0; };
    std::vector<Slice> proj;                        // camino seguro por frame
    std::vector<gaps::Range> samples;
    std::vector<std::pair<int, float>> trial;
    std::vector<cocos2d::CCPoint> refPos;
    std::array<float, 512> mine{};                  // tus ultimas alturas
    bool mapsOutdated=false;
    double heard=-1;
    uint64_t gapKey=0, gapGeneration=0;
    gaps::DualMap gapMap;
    std::vector<gaps::Span> gapSpans;
    std::vector<gaps::Sample> gapTrial, gapTrail, gapBaseline;
    gaps::Sample gapTail{};
    bool framegaps = false, gapReferenceSafe = false;
    // Separate transient map from the active historical report.
    struct MapSlot {
        std::vector<Slice> path;
        std::vector<gaps::Span> spans;
        uint64_t key=0,generation=0;
        bool stale=false;
    } solo, parked;
    Run soloRun;
    uint64_t soloSource=0,buildingSource=0;
    bool mapOnly=false,soloPlayback=false,priorTemporary=false;
    int priorEnd=0;
    void swapMap(MapSlot& slot) {
        proj.swap(slot.path);gapSpans.swap(slot.spans);
        std::swap(gapKey,slot.key);std::swap(gapGeneration,slot.generation);
        std::swap(mapsOutdated,slot.stale);
    }
    bool projection = false, wantProjection = false;
    bool allowMusic = false;
    std::vector<float> refLift;
    std::vector<float> refHalf;                     // media altura del hitbox por frame
    gaps::Sample lastPlayed[2]{};
    bool markersBuilt = false, idle = false;
    uint64_t runId = 0;
    int trials = 0, expected = 1; // para la barra al medir solo lo cambiado
    bool quick = false;          // recalculo tras editar
    bool full = false;           // analisis completo en curso
    std::vector<Result> prior;   // analisis anterior, para no medir todo de nuevo
    float musicVolume = 1, sfxVolume = 1;
    bool muted = false;
    bool sampled = false;        // ya se ampliaron las muestras de este click
    bool converged = false;      // la prueba volvio al recorrido original
    double settle = 0;
    std::vector<plan::Probe> probes;
    size_t probeAt = 0;
    bool probeBoth=false;
    int trialEnd = 0;
    trial::Cache cache;
    bool centeredRoute = false, retryRoute = false;
    CheckpointObject* loadedCheckpoint = nullptr;
    plan::BufferCheck buffer;
    size_t shortened = 0;
    double tapEnd = 0;
    std::vector<size_t> measured;
    StartPosObject* startPos = nullptr;
    int align = 0, bestTick = -1; // macro offset search
    double bestOffset = 0;
    bool autoReplay = false;
    int phase = 0; // 3 probando arreglo, 4 buscando donde muere            // 0 ventana, 1 click de mas, 2 ruta
    std::vector<int> cands, counts;
    size_t repeatStart=0;
    size_t follow = 0;        // click siguiente (ruta)
    int from = 0;             // frame donde empezo el intento
    bool partial = false;     // intento desde checkpoint: no sirve como run
    std::map<CheckpointObject*, int> checkpoints;
    int end = 0;              // largo del run medido
    double lstar = 0;
    std::string feedback;     // tu timing contra el medido
    bool markersDirty = false, hidden = false;
    float introLeft = 0;
    std::chrono::steady_clock::time_point started;
    // Archive replay temporarily owns the visible report. The quit hook
    // saves the level slot after stopBusy, so restore it before returning.
    struct Archive {
        Archive() {} // Explicit constructor for Clang with MSVC optional traits.
        MapSlot map;
        Run last,analyzed,macro;
        std::vector<Result> results;
        int end=0;
        uint64_t hash=0;
        double lstar=0,linked=0,percent=-1;
        bool cut=false,temp=false,wantTemp=false;
        std::string notice;
    };
    std::optional<Archive> archive;
    void exchangeArchive(){
        auto& v=*archive;
        swapMap(v.map);
        using std::swap;
        swap(last,v.last);swap(analyzed,v.analyzed);swap(macro,v.macro);
        swap(results,v.results);swap(end,v.end);swap(savedHash,v.hash);
        swap(lstar,v.lstar);swap(linked,v.linked);swap(cutPercent,v.percent);
        swap(cutRun,v.cut);swap(temporary,v.temp);swap(wantTemporary,v.wantTemp);
        swap(analysisNotice,v.notice);
        markersDirty=true;
        ++skillEpoch;
    }
    void restoreArchive(){
        if(!archive)return;
        exchangeArchive();
        archive.reset();
    }
};

inline State* nerfSandbox=nullptr;
State& state();
void openSmartNerf(Result const& click, geode::Function<void()> refresh);
void startAttempt();
void closeAttempt(bool completed);
void record(GJBaseGameLayer* layer, bool down, int button, bool p1);
void inject(GJBaseGameLayer* layer);
void selectPrecision(std::string const& name);
void toggleAnalysis();
void togglePlayback();
bool beginReplayGaps();
void stopBusy(char const* msg);
void stepBusy(GJBaseGameLayer* layer);
GJBaseGameLayer* activeLayer();
bool inEditor();
bool selectVerifiedRoute(GJGameLevel*, Run const&, std::string const&);
void save(GJGameLevel* level, Run const& run);
Run load(GJGameLevel* level);
std::string overlayText();
float progress();
void loadResults(GJGameLevel* level);
void updatePrecision();
void reanalyze();
void reanalyzeLocal(std::set<size_t> const& picks);
void watchLevel();
void toggleEditorWindows();
void quickAnalysis();
void optimizeMacro();
constexpr int routePhase=11;
void pathfinder();
void clearRoute();
void startRouteSearch(PlayLayer* pl);
namespace route { struct Live; }
route::Live const& routeView();
void routeCollision(bool second,int objectID);
void sampleFlight(PlayLayer*,int);
void captureRouteFinish(PlayLayer*);
bool continueRouteSearch();
bool routeWaitingForField();
void stepRoute();
float routeProgress();
std::string routeStatus();
void clearRoutePreview();
void clearReplayHUD(GJBaseGameLayer* layer);
bool shownResult(Result const& r);
void playSong();
void stopSong();
void videoMusic();
matjson::Value analysisJson();
void parseResults(matjson::Value root);
matjson::Value runJson(Run const& run);
Run parseRun(matjson::Value root);
void saveResume(GJGameLevel* level);
void clearResume(GJGameLevel* level);
bool canResume(GJGameLevel* level, Run const& run);
bool resumeAnalysis(GJGameLevel* level);
void storeAnalysis(GJGameLevel* level);
std::vector<std::filesystem::path> listAnalyses();
bool useAnalysis(std::filesystem::path const& path,bool persist=true);
void projClear();
void projTick(GJBaseGameLayer* layer);
void projEnd(bool survived);
void projBuild(GJGameLevel* level);
void projLoad(GJGameLevel* level,uint64_t generation=0);
std::string corridorReport();
void projFrame(GJBaseGameLayer* layer);
void projRemove(GJBaseGameLayer* layer);
void clearRings(GJBaseGameLayer* layer);
void framegapsReplay();
void analyzeGaps();
bool playSoloMap();
void showProjectionCard(GJBaseGameLayer* layer);
void restoreMacro();
std::vector<Obj> snapshot(GJBaseGameLayer* layer);
uint64_t levelHash(std::vector<Obj> const& list);
void deathReport(bool died,skill::Impact impact={});
std::vector<Click> clickList();
void exportReport();
std::filesystem::path browseMacro();
void scanMacros(geode::Function<void(std::vector<FoundMacro>)> done,std::filesystem::path picked={});
bool useMacro(std::filesystem::path const& path);
void forgetImport();
void removeMacro(GJGameLevel* level);
void saveResults(GJGameLevel* level);
struct Band { double lo, hi; cocos2d::ccColor3B color; bool on; std::string name; };
std::vector<Band>& bands();
void saveBands();
void resetBands();
int tiers();
int tierOf(double window);
int measureLimit();
std::string tierShort(int tier);
std::string soundFile(double window);
void videoSound(std::string const& file);
void restart();
void fastClear();
bool fastChecking();
void fastStep();
void fastTick();
bool fastPromote();
void fastVerify(bool died);
void fastRestart();
bool recording();
int videoFps();
void recordVideo();
void captureFrame(int copies);
void finishVideo();
cocos2d::ccColor3B tierColor(int tier);
void refreshVisuals(GJBaseGameLayer* layer);
void showIntro(GJBaseGameLayer* layer);
void openMenu(geode::Function<void()> resume);

inline bool busy() { return state().mode != Mode::Record; }

} // namespace afw
