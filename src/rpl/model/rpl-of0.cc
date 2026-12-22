#include "rpl-of0.h"

#include "ns3/log.h"
#include "ns3/uinteger.h"

#include <algorithm>

namespace ns3
{

NS_LOG_COMPONENT_DEFINE("RplOf0");

NS_OBJECT_ENSURE_REGISTERED(RplOf0);

TypeId
RplOf0::GetTypeId()
{
    static TypeId tid =
        TypeId("ns3::RplOf0")
            .SetParent<RplObjectiveFunction>()
            .SetGroupName("Rpl")
            .AddConstructor<RplOf0>()
            .AddAttribute("StepOfRank",
                          "OF0 step_of_rank (Sp). RFC 6552 default 3; range 1..9.",
                          UintegerValue(DEFAULT_STEP_OF_RANK),
                          MakeUintegerAccessor(&RplOf0::m_stepOfRank),
                          MakeUintegerChecker<uint8_t>(MINIMUM_STEP_OF_RANK, MAXIMUM_STEP_OF_RANK))
            .AddAttribute("RankFactor",
                          "OF0 rank_factor (Rf). RFC 6552 range 1..4.",
                          UintegerValue(DEFAULT_RANK_FACTOR),
                          MakeUintegerAccessor(&RplOf0::m_rankFactor),
                          MakeUintegerChecker<uint8_t>(MINIMUM_RANK_FACTOR, MAXIMUM_RANK_FACTOR))
            .AddAttribute("StretchOfRank",
                          "OF0 stretch_of_rank (Sr). RFC 6552 range 0..5.",
                          UintegerValue(DEFAULT_RANK_STRETCH),
                          MakeUintegerAccessor(&RplOf0::m_stretchOfRank),
                          MakeUintegerChecker<uint8_t>(0, MAXIMUM_RANK_STRETCH));
    return tid;
}

RplOf0::RplOf0()
    : m_stepOfRank(DEFAULT_STEP_OF_RANK),
      m_rankFactor(DEFAULT_RANK_FACTOR),
      m_stretchOfRank(DEFAULT_RANK_STRETCH)
{
}

RplOf0::~RplOf0()
{
}

uint16_t
RplOf0::GetOcp() const
{
    return 0;
}

uint8_t
RplOf0::StepOfRank() const
{
    // \RFC{6552} Sec. 4.1: step_of_rank MUST stay in [1,9].
    if (m_stepOfRank < MINIMUM_STEP_OF_RANK)
    {
        return MINIMUM_STEP_OF_RANK;
    }
    if (m_stepOfRank > MAXIMUM_STEP_OF_RANK)
    {
        return MAXIMUM_STEP_OF_RANK;
    }
    return m_stepOfRank;
}

uint8_t
RplOf0::StretchOfRank(uint8_t sp) const
{
    // \RFC{6552} Sec. 4.1: the stretched step_of_rank (Sp + Sr) MUST stay in [1,9].
    const uint8_t sr = std::min(m_stretchOfRank, MAXIMUM_RANK_STRETCH);
    return std::min<uint8_t>(sr, MAXIMUM_STEP_OF_RANK - sp);
}

uint16_t
RplOf0::CalculateRank(uint16_t parentRank, uint16_t minHopRankIncrease) const
{
    if (parentRank == INFINITE_RANK || minHopRankIncrease == 0)
    {
        return INFINITE_RANK;
    }
    // \RFC{6552}: rank_increase = (Rf * Sp + Sr) * MinHopRankIncrease
    const uint8_t sp = StepOfRank();
    const uint8_t sr = StretchOfRank(sp);
    const uint32_t weighted =
        static_cast<uint32_t>(m_rankFactor) * sp + static_cast<uint32_t>(sr);
    const uint32_t increase = weighted * static_cast<uint32_t>(minHopRankIncrease);
    const uint32_t next = static_cast<uint32_t>(parentRank) + increase;
    return next > INFINITE_RANK ? INFINITE_RANK : static_cast<uint16_t>(next);
}

bool
RplOf0::VersionGreater(uint8_t a, uint8_t b)
{
    return static_cast<int8_t>(a - b) > 0;
}

bool
RplOf0::VersionEqual(uint8_t a, uint8_t b)
{
    return a == b;
}

bool
RplOf0::IsAcceptableParent(const RplParentCandidate& candidate,
                           const RplParentSelectionContext& ctx,
                           uint16_t* resultingRank) const
{
    // Sp (with stretch) MUST be in [MINIMUM_STEP_OF_RANK, MAXIMUM_STEP_OF_RANK].
    const uint8_t sp = StepOfRank();
    if (sp < MINIMUM_STEP_OF_RANK || sp > MAXIMUM_STEP_OF_RANK)
    {
        return false;
    }
    if (candidate.rank == INFINITE_RANK || candidate.address.IsAny())
    {
        return false;
    }

    const uint16_t via = CalculateRank(candidate.rank, ctx.minHopRankIncrease);
    if (resultingRank)
    {
        *resultingRank = via;
    }
    if (via == INFINITE_RANK)
    {
        return false;
    }

    // \RFC{6550} Sec. 8.2.1 / 8.2.2.4: Rank MUST be greater than parent set members.
    if (via <= candidate.rank)
    {
        return false;
    }

    // Same DODAG Version: MUST NOT advertise above L + DAGMaxRankIncrease.  This also holds
    // after detaching and rejoining a Version this node was a member of (\RFC{6550} Sec. 8.2.2.4).
    if (!ctx.currentDodagId.IsAny() && candidate.dodagId == ctx.currentDodagId &&
        VersionEqual(candidate.versionNumber, ctx.currentVersion) && ctx.maxRankIncrease != 0 &&
        ctx.lowestAdvertisedRank != INFINITE_RANK)
    {
        const uint32_t ceiling =
            static_cast<uint32_t>(ctx.lowestAdvertisedRank) + ctx.maxRankIncrease;
        if (via != INFINITE_RANK && via > ceiling)
        {
            return false;
        }
    }

    return true;
}

std::size_t
RplOf0::SelectPreferredParent(const std::vector<RplParentCandidate>& candidates,
                              const RplParentSelectionContext& ctx) const
{
    if (candidates.empty())
    {
        return NPOS;
    }

    uint16_t bestRank = INFINITE_RANK;
    std::size_t bestIndex = NPOS;

    for (std::size_t i = 0; i < candidates.size(); ++i)
    {
        uint16_t via = INFINITE_RANK;
        if (!IsAcceptableParent(candidates[i], ctx, &via))
        {
            continue;
        }
        if (bestIndex == NPOS || via < bestRank)
        {
            bestRank = via;
            bestIndex = i;
        }
        else if (via == bestRank && i == ctx.currentPreferredIndex)
        {
            // Prefer sticking to the current preferred on a Rank tie.
            bestIndex = i;
        }
    }

    return bestIndex;
}

std::size_t
RplOf0::SelectBackupParent(const std::vector<RplParentCandidate>& candidates,
                           std::size_t preferredIndex,
                           const RplParentSelectionContext& ctx) const
{
    if (candidates.empty() || preferredIndex == NPOS || preferredIndex >= candidates.size())
    {
        return NPOS;
    }

    const RplParentCandidate& preferred = candidates[preferredIndex];
    uint16_t preferredVia = INFINITE_RANK;
    if (!IsAcceptableParent(preferred, ctx, &preferredVia))
    {
        return NPOS;
    }

    uint16_t bestRank = INFINITE_RANK;
    std::size_t bestIndex = NPOS;

    for (std::size_t i = 0; i < candidates.size(); ++i)
    {
        // \RFC{6552} Sec. 4.2.2: backup MUST NOT be the preferred parent.
        if (i == preferredIndex)
        {
            continue;
        }
        const RplParentCandidate& c = candidates[i];
        if (c.address == preferred.address)
        {
            continue;
        }

        // Same DODAGID as the preferred / current attachment when joined.
        if (ctx.joined && !ctx.currentDodagId.IsAny() && c.dodagId != ctx.currentDodagId)
        {
            continue;
        }
        if (!ctx.joined && c.dodagId != preferred.dodagId)
        {
            continue;
        }

        // MUST be same Version or a subsequent Version.
        const bool sameVer = VersionEqual(c.versionNumber, preferred.versionNumber);
        const bool newerVer = VersionGreater(c.versionNumber, preferred.versionNumber);
        if (!sameVer && !newerVer)
        {
            continue;
        }

        uint16_t via = INFINITE_RANK;
        if (!IsAcceptableParent(c, ctx, &via))
        {
            continue;
        }

        // Same Version: MUST NOT select a router with Rank higher than this node.
        if (sameVer && c.rank > preferredVia)
        {
            continue;
        }

        // Prefer lesser Rank (SHOULD in RFC; used to pick among feasible backups).
        if (bestIndex == NPOS || c.rank < bestRank)
        {
            bestRank = c.rank;
            bestIndex = i;
        }
    }

    return bestIndex;
}

} // namespace ns3
