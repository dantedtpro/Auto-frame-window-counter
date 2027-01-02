#pragma once
#include "Reach.hpp"
#include <vector>
#include "Skill.hpp"
class GameObject;
#include <cstdint>
#include <string>
class PlayLayer;
namespace afw {
skill::Impact captureImpact(PlayLayer*,GameObject*,int,double);
void logAttempt(skill::Impact);
skill::Outcomes recentAttempts();
std::uint64_t profileGeneration();
void learningOpen(PlayLayer*);
void learningIndex(PlayLayer*);
void learningReset();
void learningStart();
bool reachGeometry(PlayLayer*,reach::Field&);
bool learningAvailable();
bool learningProfileReady();
void learningTick(PlayLayer*,int,bool lookup=false);
void learningCommit(bool solved);
std::vector<int> learnedSeed(std::vector<int> const&,int,bool);
void rankGuides(std::vector<std::vector<int>>&);
std::string learningStatus();
}
