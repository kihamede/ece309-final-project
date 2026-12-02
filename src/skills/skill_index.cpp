// src/skills/skill_index.cpp — Spec §6.3.
//
// Inverted index: word -> list of document ids that contain the word.

#include "skills/skill_index.h"
#include "util/min_heap.h"
#include "util/text.h"

#include <utility>

void SkillIndex::add(std::size_t doc_id, std::string_view text) {
    // unique_tokens, so a word repeated in one document posts the id only once
    for (const std::string& word : unique_tokens(text)) {
        postings_[word].push_back(doc_id);
    }
}

const std::vector<std::size_t>* SkillIndex::postings(std::string_view word) const {
    auto it = postings_.find(std::string(word));      // the keys are std::string
    if (it == postings_.end()) return nullptr;
    return &it->second;
}

std::size_t SkillIndex::word_count() const noexcept {
    return postings_.size();
}

std::vector<std::size_t> SkillIndex::search(std::string_view query, std::size_t k) const {
    std::vector<std::size_t> result;
    std::vector<std::string> words = unique_tokens(query);
    if (words.empty() || k == 0) return result;

    // score[doc] = how many distinct query words the document contains.
    // Only the posting lists of the query words are read, not every document.
    std::unordered_map<std::size_t, std::size_t> score;
    for (const std::string& w : words) {
        auto it = postings_.find(w);
        if (it == postings_.end()) continue;
        for (std::size_t doc : it->second) ++score[doc];
    }

    // (score, doc_id) pairs
    std::vector<std::pair<std::size_t, std::size_t>> candidates;
    for (const auto& entry : score) candidates.push_back(std::make_pair(entry.second, entry.first));

    // top_k keeps the k LARGEST by the comparator, and the comparator means
    // "a is WORSE than b". A lower score is worse. With equal scores the
    // LARGER doc id is worse (smaller doc ids must win ties).
    auto worse = [](const std::pair<std::size_t, std::size_t>& a,
                    const std::pair<std::size_t, std::size_t>& b) {
        if (a.first != b.first) return a.first < b.first;
        return a.second > b.second;
    };

    std::vector<std::pair<std::size_t, std::size_t>> best = top_k(candidates, k, worse);
    for (const auto& p : best) result.push_back(p.second);
    return result;
}
