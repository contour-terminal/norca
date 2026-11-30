// SPDX-License-Identifier: Apache-2.0
//
// The module norca built serves its dashboard in a tab: it draws on the first frame and moves on a key.

#include <host/GuestFixtures.hpp>

using namespace norca::hosttest;
using namespace vtextension;
using namespace std::string_view_literals;

TEST_CASE("DaemonGuest: the guest draws its tab and moves on a key", "[daemon][guest][norca]")
{
    // The five-PR list: the deadline holds under AddressSanitizer too; ThreadSanitizer stretches it.
    auto rig = RepaintRig { MeasuredSeed { .configJson = std::string(NorcaConfig), .runs = {} },
                            "github/prs-open.json",
                            vtextension::testing::guestTestLimits() };
    CHECK(rig.tab.firstFrame.starts_with("\x1b[?2026h"));
    std::ignore = rig.tab.takeWritten();

    // With no run the Fleet holds `+ new agent` alone, which no move leaves: `?`, which shows the keys, is
    // the key that changes the screen.
    rig.tab.type("?");
    rig.update(DaemonHint::Tabs);
    CHECK(rig.tab.takeWritten() > 0);

    // Nothing typed, nothing changed: nothing is written.
    rig.update(DaemonHint::Tabs);
    CHECK(rig.tab.takeWritten() == 0);
}
