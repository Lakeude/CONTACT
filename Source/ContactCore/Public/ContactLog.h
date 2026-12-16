// CONTACT - ContactCore

#pragma once

#include "CoreMinimal.h"
#include "Logging/LogMacros.h"

CONTACTCORE_API DECLARE_LOG_CATEGORY_EXTERN(LogContact, Log, All);

/** Dedicated category for the zero-AI-combatant guard so violations are trivially greppable in server logs. */
CONTACTCORE_API DECLARE_LOG_CATEGORY_EXTERN(LogContactParticipation, Log, All);
