// SPDX-License-Identifier: MPL-2.0
// A text prompt's answer callback that notices when it is thrown away without being called (the prompt was
// replaced or closed): then `abandoned` is set. No locks, so it is safe wherever the callback is destroyed.
#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <string>

namespace bottles {

using Answer = std::function<void(bool, std::u16string)>;

inline Answer answer_or_abandon(Answer done, std::atomic<bool>& abandoned) {
    struct Token {
        std::atomic<bool>* abandoned;
        bool answered = false;
        ~Token() {
            if (!answered) *abandoned = true;
        }
    };
    auto token = std::make_shared<Token>();
    token->abandoned = &abandoned;
    return [token, done = std::move(done)](bool ok, std::u16string text) {
        token->answered = true;
        done(ok, std::move(text));
    };
}

}  // namespace bottles
