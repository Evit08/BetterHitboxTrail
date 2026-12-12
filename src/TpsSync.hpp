#pragma once

namespace hitboxtrail::tpssync
{
    // Read the active bypass setting; use the game's default when none is active.
    int current(bool isEditor);
}
