#pragma once

#include <core/permission_prompt_provider.h>

namespace orion {

// Asks the user in the active window whether an extension may have the
// optional permissions it requested, in plain words ("Read your browsing
// history", "Read and change your data on example.com").
PermissionPromptProvider* app_permission_prompt_provider();

} // namespace orion
