// src/skills/skill_index.cpp — YOU IMPLEMENT. Spec §6.3.

#include "skills/skill_index.h"
#include "util/min_heap.h"
#include "util/text.h"

void SkillIndex::add(std::size_t doc_id, std::string_view text) {
    for (const std::string& word : unique_tokens(text)) {
        postings_[word].push_back(doc_id);
    }
}

const std::vector<std::size_t>* SkillIndex::postings(std::string_view word) const {
    const auto it = postings_.find(std::string(word));
    if (it == postings_.end()) {
        return nullptr;
    }
    return &it->second;
}

std::size_t SkillIndex::word_count() const noexcept {
    return postings_.size();
}

std::vector<std::size_t> SkillIndex::search(std::string_view query, std::size_t k) const {
    if (k == 0) {
        return {};
    }

    std::unordered_map<std::size_t, std::size_t> scores;
    for (const std::string& word : unique_tokens(query)) {
        const std::vector<std::size_t>* doc_ids = postings(word);
        if (doc_ids == nullptr) {
            continue;
        }
        for (std::size_t doc_id : *doc_ids) {
            ++scores[doc_id];
        }
    }

    std::vector<std::pair<std::size_t, std::size_t>> ranked;
    ranked.reserve(scores.size());
    for (const auto& score : scores) {
        ranked.push_back({score.second, score.first});
    }

    const auto worse_first = [](const auto& left, const auto& right) {
        return left.first != right.first ? left.first < right.first : left.second > right.second;
    };
    const std::vector<std::pair<std::size_t, std::size_t>> best = top_k(ranked, k, worse_first);

    std::vector<std::size_t> result;
    result.reserve(best.size());
    for (const auto& item : best) {
        result.push_back(item.second);
    }
    return result;
}
