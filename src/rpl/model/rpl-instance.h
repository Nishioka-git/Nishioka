#ifndef RPL_INSTANCE_H
#define RPL_INSTANCE_H

#include "rpl-header.h"
#include "rpl-objective-function.h"
#include "rpl-tables.h"

#include "ns3/ipv6-address.h"
#include "ns3/nstime.h"
#include "ns3/trickle-timer.h"

#include <cstdint>
#include <vector>

namespace ns3
{

/**
 * @ingroup rpl
 * @brief Per-RPL-Instance control and forwarding state (\RFC{6550} Sec. 5).
 *
 * A node may belong to multiple Instances; each has its own DODAG view,
 * preferred parent, Rank, Objective Function, Trickle/DAO timers, and
 * routing table.
 */
class RplInstance
{
  public:
    explicit RplInstance(uint8_t instanceId);

    uint8_t instanceId;

    RplRoutingTable routingTable;

    bool isRoot{false};
    bool joined{false};

    uint8_t versionNumber{1};
    uint8_t dtsn{0};
    uint16_t rank{1};
    ModeOfOperation mop{ModeOfOperation::NO_DOWNWARD_ROUTES};
    uint8_t dodagPreference{0};
    Ipv6Address dodagId{Ipv6Address::GetZero()};

    Ipv6Address preferredParent{Ipv6Address::GetZero()};
    uint32_t parentInterface{0};
    uint16_t parentRank{0};
    Ipv6Address backupParent{Ipv6Address::GetZero()}; //!< OF0 backup feasible successor
    uint32_t backupInterface{0};
    uint16_t backupRank{0xffff};
    /** Lowest Rank advertised in the current DODAG Version (L in \RFC{6550} Sec. 8.2.2.4). */
    uint16_t lowestAdvertisedRank{0xffff};
    std::vector<RplParentCandidate> parentCandidates;
    Ptr<RplObjectiveFunction> objectiveFunction;

    uint8_t dioIntervalMin{3};
    uint8_t dioIntervalDoublings{20};
    uint16_t dioRedundancy{10};
    TrickleTimer trickle;
    bool trickleStarted{false};

    bool authEnabled{false};
    uint8_t pathControlSize{0};
    uint16_t maxRankIncrease{0};
    uint16_t minHopRankIncrease{1};
    uint16_t ocp{0};
    uint8_t defaultLifetime{0xFF};
    uint16_t lifetimeUnit{0xFFFF};
    bool haveDodagConfiguration{false};

    Time daoDelay{Seconds(1)};
    EventId daoTimerEvent;
    uint8_t daoSequence{0};
    uint8_t pathSequence{0};
};

} // namespace ns3

#endif /* RPL_INSTANCE_H */
