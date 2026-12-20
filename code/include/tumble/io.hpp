#pragma once
#include <cstdio>
#include <string>
#include <vector>
#include "tumble/skills.hpp"
namespace tumble {
void printReports(const PassController& pc, FILE* out);
void writeFramesJson(const std::string& path, const Body& body, const std::vector<Frame>& frames, const PassController& pc);
}
