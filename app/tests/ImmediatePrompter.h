#pragma once

// A prompter for connection tests: it answers each question at once.

#include "core/Connection.h"

#include <functional>
#include <optional>

/// Makes a prompter of a function that answers a question at once.
inline core::Prompter
immediatePrompter(std::function<std::optional<QString>(const core::Prompt &)> answer)
{
    return [answer = std::move(answer)](const core::Prompt &prompt,
                                        const core::PromptReply &reply) { reply(answer(prompt)); };
}
