#pragma once
#include <span>
#include "analyzer/rules.h"
namespace hc::analyzer::detail {
struct RuleText { const char *title, *description, *reason, *solution, *sideEffects; };
struct RuleEntry { const char* id; Category category; Severity severity; RuleLevel level; RuleText it, en; };
std::span<const RuleEntry> catalog();
const RuleEntry& entry(std::string_view id);
} // namespace hc::analyzer::detail
