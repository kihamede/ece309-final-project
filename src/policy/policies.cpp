// src/policy/policies.cpp — Spec §5.2.

#include "policy/policies.h"

#include <utility>

// ---------------------------------------------------------------------------
// AllowlistPolicy: only programs on the list may run
// ---------------------------------------------------------------------------

AllowlistPolicy::AllowlistPolicy(const std::vector<std::string>& programs)
    : programs_(programs.begin(), programs.end()) {}

Decision AllowlistPolicy::evaluate(const CommandRequest& req) {
    if (programs_.count(req.program) > 0) {
        return Decision::allow("'" + req.program + "' is on the allowlist", name());
    }
    return Decision::deny("'" + req.program + "' is not on the allowlist", name());
}

// ---------------------------------------------------------------------------
// ArgumentPatternPolicy: deny if the command line contains a bad pattern
// ---------------------------------------------------------------------------

ArgumentPatternPolicy::ArgumentPatternPolicy(std::vector<std::string> patterns)
    : patterns_(std::move(patterns)) {}

Decision ArgumentPatternPolicy::evaluate(const CommandRequest& req) {
    std::string line = req.command_line();
    for (const std::string& p : patterns_) {
        if (p.empty()) continue;                       // every string contains ""
        if (line.find(p) != std::string::npos) {       // npos means "not found"
            return Decision::deny("command contains forbidden pattern \"" + p + "\"", name());
        }
    }
    return Decision::allow("no forbidden pattern found", name());
}

// ---------------------------------------------------------------------------
// ConfirmPolicy: some programs need the user to say yes first
// ---------------------------------------------------------------------------

ConfirmPolicy::ConfirmPolicy(const std::vector<std::string>& programs)
    : programs_(programs.begin(), programs.end()) {}

Decision ConfirmPolicy::evaluate(const CommandRequest& req) {
    if (programs_.count(req.program) > 0) {
        return Decision::ask("'" + req.program + "' needs confirmation", name());
    }
    return Decision::allow("'" + req.program + "' does not need confirmation", name());
}

// ---------------------------------------------------------------------------
// RateLimitPolicy: at most max_ allowed commands in any window_ seconds
// (sliding window kept in a queue of timestamps)
// ---------------------------------------------------------------------------

RateLimitPolicy::RateLimitPolicy(std::size_t max_commands, double window_seconds, const Clock& clock)
    : max_(max_commands), window_(window_seconds), clock_(clock) {}

Decision RateLimitPolicy::evaluate(const CommandRequest& req) {
    (void)req;                                         // the rate limit does not look at the command
    double now = clock_.now_seconds();

    // forget timestamps that are no longer inside the window.
    // The oldest one is at the front, so we only ever look at the front.
    while (!times_.empty() && now - times_.front() >= window_) {
        times_.pop();
    }

    // already at the limit? deny, and do NOT record this request
    if (times_.size() >= max_) {
        return Decision::deny("rate limit: " + std::to_string(max_) + " commands per " +
                              std::to_string(window_) + " s", name());
    }

    times_.push(now);                                  // only allowed requests are recorded
    return Decision::allow("under the rate limit", name());
}

std::size_t RateLimitPolicy::tracked() const noexcept { return times_.size(); }
