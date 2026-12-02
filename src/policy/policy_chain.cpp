// src/policy/policy_chain.cpp — Spec §5.3.
//
// Composite pattern: a PolicyChain is a Policy, and it holds other Policies
// (which can be chains too).

#include "policy/policy_chain.h"

#include <utility>

bool PolicyChain::add(std::unique_ptr<Policy> child) {
    if (child == nullptr) return false;
    children_.push_back(std::move(child));    // unique_ptr cannot be copied, so move it
    return true;
}

std::size_t PolicyChain::size() const noexcept { return children_.size(); }

Decision PolicyChain::evaluate(const CommandRequest& req) {
    // nothing in the chain: deny by default
    if (children_.empty()) {
        return Decision::deny("empty policy chain (deny by default)", name());
    }

    bool have_ask = false;
    Decision first_ask;                        // only meaningful if have_ask is true

    for (const auto& child : children_) {
        Decision d = child->evaluate(req);

        if (d.kind == Decision::Kind::Deny) {
            return d;                          // first Deny wins, stop right away
        }
        if (d.kind == Decision::Kind::Ask && !have_ask) {
            have_ask = true;                   // remember only the FIRST Ask
            first_ask = d;
        }
    }

    if (have_ask) return first_ask;
    return Decision::allow("all policies allowed the command", name());
}
