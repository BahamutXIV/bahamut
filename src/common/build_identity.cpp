#include "build_identity.h"

#include "log/log.h"
#include "version.h"

namespace bahamut
{

void LogBuildIdentity()
{
    ShowInfoFmt("Last Branch: {}", ProjectBranch());
    ShowInfoFmt("SHA: {} ({})", ProjectVersion(), ProjectCommitDate());
}

} // namespace bahamut
