#include "rpl.h"

#include "rpl-of0.h"

#include "ns3/boolean.h"
#include "ns3/enum.h"
#include "ns3/icmpv6-header.h"
#include "ns3/ipv6-header.h"
#include "ns3/ipv6-packet-info-tag.h"
#include "ns3/ipv6-raw-socket-factory.h"
#include "ns3/ipv6-route.h"
#include "ns3/log.h"
#include "ns3/loopback-net-device.h"
#include "ns3/node.h"
#include "ns3/output-stream-wrapper.h"
#include "ns3/simulator.h"
#include "ns3/socket.h"
#include "ns3/uinteger.h"

#include <algorithm>
#include <iomanip>
#include <iostream>

namespace ns3
{

NS_LOG_COMPONENT_DEFINE("Rpl");

NS_OBJECT_ENSURE_REGISTERED(Rpl);

/// Root が広告する既定 Rank。
static constexpr uint16_t RPL_ROOT_RANK = 1;

Rpl::Rpl()
    : m_ipv6(nullptr),
      m_acceptHeardInstances(true),
      m_isRoot(false),
      m_initialized(false),
      m_multicastRecvSocket(nullptr),
      m_dioIntervalMin(3),
      m_dioIntervalDoublings(20),
      m_dioRedundancy(10),
      m_authEnabled(false),
      m_pathControlSize(0),
      m_maxRankIncrease(0),
      m_minHopRankIncrease(1),
      m_ocp(0),
      m_defaultLifetime(0xFF),
      m_lifetimeUnit(0xFFFF),
      m_disInterval(Seconds(0.5)),
      m_disMaxAttempts(5),
      m_disAttempts(0),
      m_rplInstanceId(0),
      m_versionNumber(1),
      m_mop(ModeOfOperation::NO_DOWNWARD_ROUTES),
      m_daoDelay(Seconds(1))
{
    GetOrCreateInstance(m_rplInstanceId);
}

Rpl::~Rpl()
{
}

TypeId
Rpl::GetTypeId()
{
    static TypeId tid =
        TypeId("ns3::Rpl")
            .SetParent<Ipv6RoutingProtocol>()
            .SetGroupName("Rpl")
            .AddConstructor<Rpl>()
            .AddAttribute("IsRoot",
                          "True if this node acts as the DODAG root.",
                          BooleanValue(false),
                          MakeBooleanAccessor(&Rpl::m_isRoot),
                          MakeBooleanChecker())
            .AddAttribute("DioIntervalMin",
                          "RFC 6550 DIOIntervalMin. Trickle Imin is 2^DioIntervalMin milliseconds.",
                          UintegerValue(3),
                          MakeUintegerAccessor(&Rpl::m_dioIntervalMin),
                          MakeUintegerChecker<uint8_t>(0, 20))
            .AddAttribute("DioIntervalDoublings",
                          "RFC 6550 DIOIntervalDoublings. Trickle Imax is Imin * 2^DioIntervalDoublings.",
                          UintegerValue(20),
                          MakeUintegerAccessor(&Rpl::m_dioIntervalDoublings),
                          MakeUintegerChecker<uint8_t>(0, 20))
            .AddAttribute("DioRedundancyConstant",
                          "RFC 6550 DIORedundancyConstant k. Zero disables Trickle suppression.",
                          UintegerValue(10),
                          MakeUintegerAccessor(&Rpl::m_dioRedundancy),
                          MakeUintegerChecker<uint16_t>())
            .AddAttribute("DisInterval",
                          "Interval between DIS probes while the node is unjoined.",
                          TimeValue(Seconds(0.5)),
                          MakeTimeAccessor(&Rpl::m_disInterval),
                          MakeTimeChecker())
            .AddAttribute("DisMaxAttempts",
                          "Maximum number of DIS transmissions while unjoined (0 = disabled).",
                          UintegerValue(5),
                          MakeUintegerAccessor(&Rpl::m_disMaxAttempts),
                          MakeUintegerChecker<uint32_t>())
            .AddAttribute("RplInstanceId",
                          "Default RPLInstanceID advertised in DIO messages.",
                          UintegerValue(0),
                          MakeUintegerAccessor(&Rpl::m_rplInstanceId),
                          MakeUintegerChecker<uint8_t>())
            .AddAttribute("AcceptHeardInstances",
                          "If true, create/join Instance state for heard non-default DIO IDs.",
                          BooleanValue(true),
                          MakeBooleanAccessor(&Rpl::m_acceptHeardInstances),
                          MakeBooleanChecker())
            .AddAttribute("VersionNumber",
                          "DODAG Version Number advertised in DIO messages.",
                          UintegerValue(1),
                          MakeUintegerAccessor(&Rpl::m_versionNumber),
                          MakeUintegerChecker<uint8_t>())
            .AddAttribute("ModeOfOperation",
                          "RFC 6550 MOP advertised by the root in DIO. Non-root nodes adopt the "
                          "value from the DIO of their parent. 2 = Storing mode (DAO enabled).",
                          EnumValue<ModeOfOperation>(ModeOfOperation::NO_DOWNWARD_ROUTES),
                          MakeEnumAccessor<ModeOfOperation>(&Rpl::m_mop),
                          MakeEnumChecker(ModeOfOperation::NO_DOWNWARD_ROUTES,
                                          "NoDownwardRoutes",
                                          ModeOfOperation::NON_STORING,
                                          "NonStoring",
                                          ModeOfOperation::STORING_NO_MULTICAST,
                                          "StoringNoMulticast",
                                          ModeOfOperation::STORING_WITH_MULTICAST,
                                          "StoringWithMulticast"))
            .AddAttribute("DaoDelay",
                          "RFC 6550 DelayDAO: time between a route change and the DAO that "
                          "advertises it (changes within this time are aggregated).",
                          TimeValue(Seconds(1)),
                          MakeTimeAccessor(&Rpl::m_daoDelay),
                          MakeTimeChecker())
            .AddAttribute("MinHopRankIncrease",
                          "RFC 6550 MinHopRankIncrease advertised in DODAG Configuration. "
                          "Own Rank = parent Rank + MinHopRankIncrease. Default 1 matches "
                          "the minimal Rank scheme used by the example (RFC default is 256).",
                          UintegerValue(1),
                          MakeUintegerAccessor(&Rpl::m_minHopRankIncrease),
                          MakeUintegerChecker<uint16_t>(1));
    return tid;
}

void
Rpl::ApplySeeds(RplInstance& inst) const
{
    inst.dioIntervalMin = m_dioIntervalMin;
    inst.dioIntervalDoublings = m_dioIntervalDoublings;
    inst.dioRedundancy = m_dioRedundancy;
    inst.authEnabled = m_authEnabled;
    inst.pathControlSize = m_pathControlSize;
    inst.maxRankIncrease = m_maxRankIncrease;
    inst.minHopRankIncrease = m_minHopRankIncrease;
    inst.ocp = m_ocp;
    inst.defaultLifetime = m_defaultLifetime;
    inst.lifetimeUnit = m_lifetimeUnit;
    inst.versionNumber = m_versionNumber;
    inst.mop = m_mop;
    inst.daoDelay = m_daoDelay;
}

RplInstance&
Rpl::GetOrCreateInstance(uint8_t instanceId)
{
    auto it = m_instances.find(instanceId);
    if (it != m_instances.end())
    {
        return *it->second;
    }
    auto inst = std::make_unique<RplInstance>(instanceId);
    ApplySeeds(*inst);
    RplInstance& ref = *inst;
    m_instances.emplace(instanceId, std::move(inst));
    return ref;
}

RplInstance*
Rpl::GetInstance(uint8_t instanceId)
{
    auto it = m_instances.find(instanceId);
    return it == m_instances.end() ? nullptr : it->second.get();
}

const RplInstance*
Rpl::GetInstance(uint8_t instanceId) const
{
    auto it = m_instances.find(instanceId);
    return it == m_instances.end() ? nullptr : it->second.get();
}

RplInstance&
Rpl::DefaultInstance()
{
    return GetOrCreateInstance(m_rplInstanceId);
}

const RplInstance&
Rpl::DefaultInstance() const
{
    const RplInstance* p = GetInstance(m_rplInstanceId);
    NS_ASSERT_MSG(p, "Default Instance missing");
    return *p;
}

void
Rpl::BecomeRoot(RplInstance& inst)
{
    inst.isRoot = true;
    inst.joined = true;
    inst.preferredParent = Ipv6Address::GetZero();
    inst.parentRank = 0;
    inst.backupParent = Ipv6Address::GetZero();
    inst.backupInterface = 0;
    inst.backupRank = RplObjectiveFunction::INFINITE_RANK;
    inst.rank = RPL_ROOT_RANK;
    inst.lowestAdvertisedRank = RPL_ROOT_RANK;
    inst.haveDodagConfiguration = true;
    if (inst.dodagId.IsAny() && m_ipv6)
    {
        for (uint32_t i = 0; i < m_ipv6->GetNInterfaces(); ++i)
        {
            Ipv6Address id = SelectDodagId(i);
            if (!id.IsAny())
            {
                inst.dodagId = id;
                break;
            }
        }
    }
    inst.routingTable.SetDodagId(inst.dodagId);
    EnsureObjectiveFunction(inst);
    ConfigureTrickle(inst);
    StartTrickle(inst);
    if (inst.instanceId == m_rplInstanceId)
    {
        m_disTimerEvent.Cancel();
    }
}

void
Rpl::ClearRoot(RplInstance& inst)
{
    inst.isRoot = false;
    StopTrickle(inst);
    if (inst.instanceId == m_rplInstanceId && !inst.joined)
    {
        ScheduleNextDis();
    }
}

void
Rpl::DoDispose()
{
    NS_LOG_FUNCTION(this);

    m_disTimerEvent.Cancel();
    for (auto& e : m_instances)
    {
        StopTrickle(*e.second);
        e.second->daoTimerEvent.Cancel();
        e.second->parentCandidates.clear();
        e.second->objectiveFunction = nullptr;
        e.second->routingTable.Dispose();
    }
    m_instances.clear();

    for (auto& entry : m_sockets)
    {
        entry.first->SetRecvCallback(MakeNullCallback<void, Ptr<Socket>>());
        entry.first->Close();
    }
    m_sockets.clear();

    if (m_multicastRecvSocket)
    {
        m_multicastRecvSocket->SetRecvCallback(MakeNullCallback<void, Ptr<Socket>>());
        m_multicastRecvSocket->Close();
        m_multicastRecvSocket = nullptr;
    }

    m_ipv6 = nullptr;
    Ipv6RoutingProtocol::DoDispose();
}

void
Rpl::DoInitialize()
{
    NS_LOG_FUNCTION(this);

    m_initialized = true;

    NS_ASSERT_MSG(m_ipv6, "SetIpv6 must be called before DoInitialize");

    RplInstance& def = DefaultInstance();
    ApplySeeds(def);

    for (uint32_t i = 0; i < m_ipv6->GetNInterfaces(); ++i)
    {
        if (m_interfaceExclusions.find(i) != m_interfaceExclusions.end())
        {
            continue;
        }
        if (!m_ipv6->IsUp(i))
        {
            continue;
        }
        if (DynamicCast<LoopbackNetDevice>(m_ipv6->GetNetDevice(i)))
        {
            continue;
        }

        m_ipv6->SetForwarding(i, true);
        BindToInterface(i);
    }

    EnsureObjectiveFunction(def);

    if (m_isRoot)
    {
        BecomeRoot(def);
    }
    else
    {
        ScheduleNextDis();
    }

    Ipv6RoutingProtocol::DoInitialize();
}

void
Rpl::SetIpv6(Ptr<Ipv6> ipv6)
{
    NS_LOG_FUNCTION(this << ipv6);
    m_ipv6 = ipv6;
}

Ptr<Ipv6Route>
Rpl::RouteOutput(Ptr<Packet> p,
                 const Ipv6Header& header,
                 Ptr<NetDevice> oif,
                 Socket::SocketErrno& sockerr)
{
    NS_LOG_FUNCTION(this << header.GetDestination() << oif);

    Ptr<Ipv6Route> rtentry = Lookup(header.GetDestination(), true, oif);
    if (rtentry)
    {
        sockerr = Socket::ERROR_NOTERROR;
    }
    else
    {
        sockerr = Socket::ERROR_NOROUTETOHOST;
        NS_LOG_WARN("RouteOutput FAIL dst=" << header.GetDestination() << " NOROUTETOHOST");
    }
    return rtentry;
}

bool
Rpl::RouteInput(Ptr<const Packet> p,
                const Ipv6Header& header,
                Ptr<const NetDevice> idev,
                const UnicastForwardCallback& ucb,
                const MulticastForwardCallback& mcb,
                const LocalDeliverCallback& lcb,
                const ErrorCallback& ecb)
{
    NS_LOG_FUNCTION(this << p << header << header.GetSource() << header.GetDestination() << idev);

    NS_ASSERT(m_ipv6);
    NS_ASSERT(m_ipv6->GetInterfaceForDevice(idev) >= 0);
    uint32_t iif = m_ipv6->GetInterfaceForDevice(idev);

    if (header.GetDestination().IsMulticast())
    {
        return false;
    }

    if (header.GetDestination().IsLinkLocal() || header.GetSource().IsLinkLocal())
    {
        if (!ecb.IsNull())
        {
            ecb(p, header, Socket::ERROR_NOROUTETOHOST);
        }
        return false;
    }

    if (!m_ipv6->IsForwarding(iif))
    {
        if (!ecb.IsNull())
        {
            ecb(p, header, Socket::ERROR_NOROUTETOHOST);
        }
        return true;
    }

    Ptr<Ipv6Route> rtentry = Lookup(header.GetDestination(), false, nullptr);
    if (rtentry)
    {
        ucb(idev, rtentry, p, header);
        return true;
    }

    NS_LOG_WARN("RouteInput FAIL dst=" << header.GetDestination() << " NOROUTETOHOST");
    return false;
}

void
Rpl::NotifyInterfaceUp(uint32_t interface)
{
    NS_LOG_FUNCTION(this << interface);

    if (!m_initialized)
    {
        return;
    }

    if (m_interfaceExclusions.find(interface) != m_interfaceExclusions.end())
    {
        return;
    }

    if (DynamicCast<LoopbackNetDevice>(m_ipv6->GetNetDevice(interface)))
    {
        return;
    }

    m_ipv6->SetForwarding(interface, true);
    BindToInterface(interface);

    RplInstance& def = DefaultInstance();
    if (def.isRoot && def.dodagId.IsAny())
    {
        def.dodagId = SelectDodagId(interface);
        def.routingTable.SetDodagId(def.dodagId);
    }
}

void
Rpl::NotifyInterfaceDown(uint32_t interface)
{
    NS_LOG_FUNCTION(this << interface);
    UnbindFromInterface(interface);
    InvalidateRoutesOnInterface(interface);
}

void
Rpl::NotifyAddAddress(uint32_t interface, Ipv6InterfaceAddress address)
{
    NS_LOG_FUNCTION(this << interface << address);

    if (!m_ipv6->IsUp(interface))
    {
        return;
    }
    if (m_interfaceExclusions.find(interface) != m_interfaceExclusions.end())
    {
        return;
    }

    RplInstance& def = DefaultInstance();

    if (address.GetScope() == Ipv6InterfaceAddress::GLOBAL)
    {
        if (address.GetOnLink())
        {
            Ipv6Address networkAddress = address.GetAddress().CombinePrefix(address.GetPrefix());
            AddNetworkRouteTo(def,
                              networkAddress,
                              address.GetPrefix(),
                              Ipv6Address::GetZero(),
                              interface);
        }

        if (def.isRoot && def.dodagId.IsAny())
        {
            def.dodagId = address.GetAddress();
            def.routingTable.SetDodagId(def.dodagId);
        }
    }

    if (m_initialized && address.GetScope() == Ipv6InterfaceAddress::LINKLOCAL)
    {
        BindToInterface(interface);
        if (!def.isRoot && !def.joined)
        {
            ScheduleNextDis();
        }
    }
}

void
Rpl::NotifyRemoveAddress(uint32_t interface, Ipv6InterfaceAddress address)
{
    NS_LOG_FUNCTION(this << interface << address);

    if (!m_ipv6->IsUp(interface))
    {
        return;
    }

    if (address.GetScope() == Ipv6InterfaceAddress::GLOBAL && address.GetOnLink())
    {
        Ipv6Address networkAddress = address.GetAddress().CombinePrefix(address.GetPrefix());
        RemoveNetworkRoute(networkAddress, address.GetPrefix());
    }
}

void
Rpl::NotifyAddRoute(Ipv6Address dst,
                    Ipv6Prefix mask,
                    Ipv6Address nextHop,
                    uint32_t interface,
                    Ipv6Address /*prefixToUse*/)
{
    NS_LOG_FUNCTION(this << dst << mask << nextHop << interface);

    RplInstance& def = DefaultInstance();
    if (nextHop == Ipv6Address::GetZero())
    {
        AddNetworkRouteTo(def, dst, mask, nextHop, interface);
    }
    else if (dst != Ipv6Address::GetZero())
    {
        AddNetworkRouteTo(def, dst, mask, nextHop, interface);
    }
    else
    {
        AddDefaultRouteTo(nextHop, interface);
    }
}

void
Rpl::NotifyRemoveRoute(Ipv6Address dst,
                       Ipv6Prefix mask,
                       Ipv6Address nextHop,
                       uint32_t interface,
                       Ipv6Address /*prefixToUse*/)
{
    NS_LOG_FUNCTION(this << dst << mask << nextHop << interface);
    RemoveNetworkRoute(dst, mask);
}

void
Rpl::PrintRoutingTable(Ptr<OutputStreamWrapper> stream, Time::Unit unit) const
{
    NS_LOG_FUNCTION(this);

    std::ostream* os = stream->GetStream();
    std::ios oldState(nullptr);
    oldState.copyfmt(*os);

    *os << std::resetiosflags(std::ios::adjustfield) << std::setiosflags(std::ios::left);
    for (const auto& e : m_instances)
    {
        *os << "[Node " << GetObject<Node>()->GetId() << "] | ";
        *os << "Time: " << Simulator::Now().As(unit) << " | ";
        *os << "Instance=" << int(e.first);
        if (e.first == m_rplInstanceId)
        {
            *os << " (default)";
        }
        *os << " DODAGID=" << e.second->dodagId;
        *os << "\n";
        e.second->routingTable.Print(stream);
    }
    os->copyfmt(oldState);
}

void
Rpl::SetInterfaceExclusions(std::set<uint32_t> exceptions)
{
    NS_LOG_FUNCTION(this);
    m_interfaceExclusions = exceptions;
}

void
Rpl::AddDefaultRouteTo(Ipv6Address nextHop, uint32_t interface)
{
    NS_LOG_FUNCTION(this << nextHop << interface);
    AddNetworkRouteTo(DefaultInstance(),
                      Ipv6Address("::"),
                      Ipv6Prefix::GetZero(),
                      nextHop,
                      interface);
}

void
Rpl::SetRoot(bool isRoot)
{
    NS_LOG_FUNCTION(this << isRoot);
    m_isRoot = isRoot;

    if (!m_initialized)
    {
        return;
    }

    if (m_isRoot)
    {
        BecomeRoot(DefaultInstance());
    }
    else
    {
        ClearRoot(DefaultInstance());
    }
}

void
Rpl::SetRoot(uint8_t instanceId, bool isRoot)
{
    RplInstance& inst = GetOrCreateInstance(instanceId);
    if (instanceId == m_rplInstanceId)
    {
        m_isRoot = isRoot;
    }
    if (!m_initialized)
    {
        inst.isRoot = isRoot;
        return;
    }
    if (isRoot)
    {
        BecomeRoot(inst);
    }
    else
    {
        ClearRoot(inst);
    }
}

bool
Rpl::IsRoot() const
{
    // Attribute seed (m_isRoot) until BecomeRoot syncs the default Instance.
    return m_isRoot;
}

bool
Rpl::IsRoot(uint8_t instanceId) const
{
    const RplInstance* inst = GetInstance(instanceId);
    return inst && inst->isRoot;
}

bool
Rpl::IsJoined() const
{
    return DefaultInstance().joined;
}

bool
Rpl::IsJoined(uint8_t instanceId) const
{
    const RplInstance* inst = GetInstance(instanceId);
    return inst && inst->joined;
}

Ipv6Address
Rpl::GetPreferredParent() const
{
    return DefaultInstance().preferredParent;
}

Ipv6Address
Rpl::GetPreferredParent(uint8_t instanceId) const
{
    const RplInstance* inst = GetInstance(instanceId);
    return inst ? inst->preferredParent : Ipv6Address::GetZero();
}

uint16_t
Rpl::GetRank() const
{
    return DefaultInstance().rank;
}

uint16_t
Rpl::GetRank(uint8_t instanceId) const
{
    const RplInstance* inst = GetInstance(instanceId);
    return inst ? inst->rank : 0;
}

Ipv6Address
Rpl::GetDodagId() const
{
    return DefaultInstance().dodagId;
}

Ipv6Address
Rpl::GetDodagId(uint8_t instanceId) const
{
    const RplInstance* inst = GetInstance(instanceId);
    return inst ? inst->dodagId : Ipv6Address::GetZero();
}

bool
Rpl::HasDownwardRoute(Ipv6Address dest)
{
    return HasDownwardRoute(m_rplInstanceId, dest);
}

bool
Rpl::HasDownwardRoute(uint8_t instanceId, Ipv6Address dest)
{
    RplInstance* inst = GetInstance(instanceId);
    if (!inst)
    {
        return false;
    }
    Ptr<RplRoutingTableEntry> found;
    if (!inst->routingTable.LookUpEntry(dest, found))
    {
        return false;
    }
    return found->GetType() == RplRouteType::DOWNWARD &&
           found->GetStatus() == RplRouteStatus::VALID;
}

void
Rpl::EnableInstance(uint8_t instanceId)
{
    GetOrCreateInstance(instanceId);
}

void
Rpl::BindToInterface(uint32_t interface)
{
    NS_LOG_FUNCTION(this << interface);

    Ipv6Address linkLocal = GetLinkLocalAddress(interface);
    if (linkLocal.IsAny())
    {
        NS_LOG_LOGIC("No link-local address yet on interface " << interface);
        return;
    }

    for (const auto& entry : m_sockets)
    {
        if (entry.second == interface)
        {
            return;
        }
    }

    Ptr<Node> node = GetObject<Node>();
    Ptr<Socket> socket =
        Socket::CreateSocket(node, Ipv6RawSocketFactory::GetTypeId());
    socket->SetAttribute("Protocol", UintegerValue(Ipv6Header::IPV6_ICMPV6));
    socket->BindToNetDevice(m_ipv6->GetNetDevice(interface));
    socket->Bind(Inet6SocketAddress(linkLocal, 0));
    socket->SetRecvCallback(MakeCallback(&Rpl::Receive, this));
    socket->SetRecvPktInfo(true);
    m_sockets[socket] = interface;
    NS_LOG_LOGIC("RPL: bound ICMPv6 socket on " << linkLocal << " if " << interface);

    if (!m_multicastRecvSocket)
    {
        m_multicastRecvSocket =
            Socket::CreateSocket(node, Ipv6RawSocketFactory::GetTypeId());
        m_multicastRecvSocket->SetAttribute("Protocol",
                                            UintegerValue(Ipv6Header::IPV6_ICMPV6));
        m_multicastRecvSocket->Bind(Inet6SocketAddress(Ipv6Address::GetAny(), 0));
        m_multicastRecvSocket->Ipv6JoinGroup(RPL_ALL_NODES_MULTICAST);
        m_multicastRecvSocket->SetRecvCallback(MakeCallback(&Rpl::Receive, this));
        m_multicastRecvSocket->SetRecvPktInfo(true);
        NS_LOG_LOGIC("RPL: joined all-RPL-nodes multicast " << RPL_ALL_NODES_MULTICAST);
    }
}

void
Rpl::UnbindFromInterface(uint32_t interface)
{
    NS_LOG_FUNCTION(this << interface);

    for (auto it = m_sockets.begin(); it != m_sockets.end();)
    {
        if (it->second == interface)
        {
            it->first->SetRecvCallback(MakeNullCallback<void, Ptr<Socket>>());
            it->first->Close();
            it = m_sockets.erase(it);
        }
        else
        {
            ++it;
        }
    }
}

void
Rpl::Receive(Ptr<Socket> socket)
{
    NS_LOG_FUNCTION(this << socket);

    Address from;
    while (Ptr<Packet> packet = socket->RecvFrom(from))
    {
        Inet6SocketAddress inetAddr = Inet6SocketAddress::ConvertFrom(from);
        Ipv6Address srcFrom = inetAddr.GetIpv6();

        uint32_t incomingIf = 0;
        Ipv6PacketInfoTag interfaceInfo;
        if (packet->RemovePacketTag(interfaceInfo))
        {
            for (uint32_t i = 0; i < m_ipv6->GetNInterfaces(); ++i)
            {
                if (m_ipv6->GetNetDevice(i)->GetIfIndex() == interfaceInfo.GetRecvIf())
                {
                    incomingIf = i;
                    break;
                }
            }
        }

        Ipv6Header ipv6Hdr;
        packet->RemoveHeader(ipv6Hdr);
        Ipv6Address dst = ipv6Hdr.GetDestination();
        Ipv6Address src = ipv6Hdr.GetSource().IsAny() ? srcFrom : ipv6Hdr.GetSource();

        if (socket == m_multicastRecvSocket && !dst.IsMulticast())
        {
            continue;
        }

        Icmpv6Header icmp;
        packet->RemoveHeader(icmp);
        if (icmp.GetType() != RPL_ICMPV6_TYPE)
        {
            continue;
        }

        auto code = static_cast<RplIcmpv6Code>(icmp.GetCode());
        if (code == RplIcmpv6Code::DIO)
        {
            HandleDio(packet, src, dst, incomingIf);
        }
        else if (code == RplIcmpv6Code::DIS)
        {
            HandleDis(packet, src, dst, incomingIf);
        }
        else if (code == RplIcmpv6Code::DAO)
        {
            HandleDao(packet, src, dst, incomingIf);
        }
        else if (code == RplIcmpv6Code::DAO_ACK)
        {
            HandleDaoAck(packet, src, dst, incomingIf);
        }
        else
        {
            NS_LOG_LOGIC("Ignore unimplemented RPL code " << int(icmp.GetCode()));
        }
    }
}

void
Rpl::HandleDio(Ptr<Packet> packet, Ipv6Address src, Ipv6Address dst, uint32_t interface)
{
    NS_LOG_FUNCTION(this << src << dst << interface);

    if (IsLocalAddress(src))
    {
        return;
    }

    DioBaseObjectHeader dio;
    if (packet->GetSize() < dio.GetSerializedSize())
    {
        NS_LOG_WARN("Drop DIO: too short size=" << packet->GetSize());
        return;
    }
    packet->RemoveHeader(dio);

    const uint8_t instanceId = dio.GetRplInstanceId();
    if (instanceId != m_rplInstanceId && !m_acceptHeardInstances && !GetInstance(instanceId))
    {
        return;
    }

    ProcessDio(GetOrCreateInstance(instanceId), packet, dio, src, interface);
}

void
Rpl::HandleDis(Ptr<Packet> packet, Ipv6Address src, Ipv6Address dst, uint32_t interface)
{
    NS_LOG_FUNCTION(this << src << dst << interface);

    if (IsLocalAddress(src))
    {
        return;
    }

    bool anyJoined = false;
    for (const auto& e : m_instances)
    {
        if (e.second->joined)
        {
            anyJoined = true;
            break;
        }
    }
    if (!anyJoined)
    {
        return;
    }

    DisBaseObjectHeader dis;
    if (packet->GetSize() < dis.GetSerializedSize())
    {
        NS_LOG_WARN("Drop DIS: too short size=" << packet->GetSize());
        return;
    }
    packet->RemoveHeader(dis);

    const uint32_t nodeId = GetObject<Node>()->GetId();
    const bool unicast = !dst.IsMulticast();

    std::cout << Simulator::Now().As(Time::S) << " [RPL DIS Rx] node=" << nodeId << " src=" << src
              << " dst=" << dst << " unicast=" << unicast << "\n";

    if (!unicast)
    {
        for (auto& e : m_instances)
        {
            if (e.second->joined && e.second->trickleStarted)
            {
                e.second->trickle.InconsistentEvent();
            }
        }
        return;
    }

    Ptr<Socket> socket = nullptr;
    for (const auto& entry : m_sockets)
    {
        if (entry.second == interface)
        {
            socket = entry.first;
            break;
        }
    }
    if (!socket && !m_sockets.empty())
    {
        socket = m_sockets.begin()->first;
        interface = m_sockets.begin()->second;
    }
    if (!socket)
    {
        NS_LOG_WARN("No socket to reply DIO for DIS");
        return;
    }

    for (auto& e : m_instances)
    {
        if (e.second->joined)
        {
            SendDioOnInterface(*e.second, interface, socket, src);
        }
    }
}

void
Rpl::HandleDao(Ptr<Packet> packet, Ipv6Address src, Ipv6Address dst, uint32_t interface)
{
    NS_LOG_FUNCTION(this << src << dst << interface);

    if (IsLocalAddress(src) || dst.IsMulticast())
    {
        return;
    }

    if (packet->GetSize() < 4)
    {
        NS_LOG_WARN("Drop DAO: too short size=" << packet->GetSize());
        return;
    }
    uint8_t first[2];
    packet->CopyData(first, 2);
    const uint32_t baseSize = (first[1] & 0x40) ? 20 : 4;
    if (packet->GetSize() < baseSize)
    {
        NS_LOG_WARN("Drop DAO: too short size=" << packet->GetSize());
        return;
    }

    DaoBaseObjectHeader dao;
    packet->RemoveHeader(dao);
    RplInstance* inst = GetInstance(dao.GetRplInstanceId());
    if (!inst)
    {
        return;
    }
    ProcessDao(*inst, packet, dao, src, interface);
}

void
Rpl::HandleDaoAck(Ptr<Packet> packet, Ipv6Address src, Ipv6Address dst, uint32_t interface)
{
    NS_LOG_FUNCTION(this << src << dst << interface);

    if (IsLocalAddress(src) || packet->GetSize() < 4)
    {
        return;
    }
    uint8_t first[2];
    packet->CopyData(first, 2);
    if (packet->GetSize() < ((first[1] & 0x80) ? 20u : 4u))
    {
        return;
    }

    DaoAckBaseObjectHeader ack;
    packet->RemoveHeader(ack);
    if (!GetInstance(ack.GetRplInstanceId()))
    {
        return;
    }

    std::cout << Simulator::Now().As(Time::S) << " [RPL DAO-ACK Rx] node=" << GetObject<Node>()->GetId()
              << " inst=" << int(ack.GetRplInstanceId()) << " src=" << src
              << " seq=" << int(ack.GetDaoSequence()) << " status=" << int(ack.GetStatus()) << "\n";
}

bool
Rpl::IsStoringMode(const RplInstance& inst) const
{
    return inst.mop == ModeOfOperation::STORING_NO_MULTICAST ||
           inst.mop == ModeOfOperation::STORING_WITH_MULTICAST;
}

Ptr<Socket>
Rpl::GetSocketForInterface(uint32_t interface) const
{
    for (const auto& entry : m_sockets)
    {
        if (entry.second == interface)
        {
            return entry.first;
        }
    }
    return nullptr;
}

bool
Rpl::IsLocalAddress(Ipv6Address addr) const
{
    for (uint32_t i = 0; i < m_ipv6->GetNInterfaces(); ++i)
    {
        for (uint32_t j = 0; j < m_ipv6->GetNAddresses(i); ++j)
        {
            if (m_ipv6->GetAddress(i, j).GetAddress() == addr)
            {
                return true;
            }
        }
    }
    return false;
}

void
Rpl::SendDis()
{
    NS_LOG_FUNCTION(this);

    const RplInstance& def = DefaultInstance();
    if (def.joined || def.isRoot)
    {
        return;
    }

    if (m_disMaxAttempts == 0 || m_disAttempts >= m_disMaxAttempts)
    {
        return;
    }

    if (m_sockets.empty())
    {
        ScheduleNextDis();
        return;
    }

    for (const auto& entry : m_sockets)
    {
        SendDisOnInterface(entry.second, entry.first);
    }
    ++m_disAttempts;
    ScheduleNextDis();
}

void
Rpl::SendDisOnInterface(uint32_t interface, Ptr<Socket> socket)
{
    NS_LOG_FUNCTION(this << interface << socket);

    Ipv6Address src = GetLinkLocalAddress(interface);
    if (src.IsAny())
    {
        NS_LOG_LOGIC("Skip DIS on if " << interface << ": no link-local");
        return;
    }

    DisBaseObjectHeader dis;
    Ptr<Packet> packet = Create<Packet>();
    packet->AddHeader(dis);

    Icmpv6Header icmp;
    icmp.SetType(RPL_ICMPV6_TYPE);
    icmp.SetCode(static_cast<uint8_t>(RplIcmpv6Code::DIS));
    uint16_t payloadLen = icmp.GetSerializedSize() + dis.GetSerializedSize();
    icmp.CalculatePseudoHeaderChecksum(src,
                                       RPL_ALL_NODES_MULTICAST,
                                       payloadLen,
                                       Ipv6Header::IPV6_ICMPV6);
    packet->AddHeader(icmp);

    SocketIpv6HopLimitTag hopLimitTag;
    hopLimitTag.SetHopLimit(255);
    packet->AddPacketTag(hopLimitTag);

    std::cout << Simulator::Now().As(Time::S) << " [RPL DIS Tx] node=" << GetObject<Node>()->GetId()
              << " if=" << interface << " src=" << src << " dst=" << RPL_ALL_NODES_MULTICAST
              << " attempt=" << (m_disAttempts + 1) << "/" << m_disMaxAttempts << "\n";

    int sent = socket->SendTo(packet, 0, Inet6SocketAddress(RPL_ALL_NODES_MULTICAST, 0));
    if (sent <= 0)
    {
        NS_LOG_WARN("DIS SendTo failed on interface " << interface);
    }
}

void
Rpl::ScheduleNextDis()
{
    NS_LOG_FUNCTION(this);
    m_disTimerEvent.Cancel();
    const RplInstance& def = DefaultInstance();
    if (def.joined || def.isRoot)
    {
        return;
    }
    if (m_disMaxAttempts == 0 || m_disAttempts >= m_disMaxAttempts)
    {
        return;
    }
    if (!m_disInterval.IsStrictlyPositive())
    {
        return;
    }
    m_disTimerEvent = Simulator::Schedule(m_disInterval, &Rpl::SendDis, this);
}

Ipv6Address
Rpl::SelectDodagId(uint32_t interface) const
{
    Ipv6Address linkLocal = Ipv6Address::GetZero();
    for (uint32_t j = 0; j < m_ipv6->GetNAddresses(interface); ++j)
    {
        Ipv6InterfaceAddress addr = m_ipv6->GetAddress(interface, j);
        if (addr.GetScope() == Ipv6InterfaceAddress::GLOBAL)
        {
            return addr.GetAddress();
        }
        if (addr.GetScope() == Ipv6InterfaceAddress::LINKLOCAL)
        {
            linkLocal = addr.GetAddress();
        }
    }
    return linkLocal;
}

Ipv6Address
Rpl::GetLinkLocalAddress(uint32_t interface) const
{
    for (uint32_t j = 0; j < m_ipv6->GetNAddresses(interface); ++j)
    {
        Ipv6InterfaceAddress addr = m_ipv6->GetAddress(interface, j);
        if (addr.GetScope() == Ipv6InterfaceAddress::LINKLOCAL)
        {
            return addr.GetAddress();
        }
    }
    return Ipv6Address::GetZero();
}

Ptr<Ipv6Route>
Rpl::Lookup(Ipv6Address dest, bool setSource, Ptr<NetDevice> oif)
{
    NS_LOG_FUNCTION(this << dest << setSource << oif);

    Ptr<Ipv6Route> rtentry = nullptr;
    uint16_t longestMask = 0;

    if (dest.IsLinkLocalMulticast())
    {
        NS_ASSERT_MSG(oif,
                      "Try to send on link-local multicast address, and no interface index is given!");
        rtentry = Create<Ipv6Route>();
        if (setSource)
        {
            rtentry->SetSource(
                m_ipv6->SourceAddressSelection(m_ipv6->GetInterfaceForDevice(oif), dest));
        }
        rtentry->SetDestination(dest);
        rtentry->SetGateway(Ipv6Address::GetZero());
        rtentry->SetOutputDevice(oif);
        return rtentry;
    }

    int32_t oifIndex = -1;
    if (oif)
    {
        oifIndex = m_ipv6->GetInterfaceForDevice(oif);
    }

    if (dest.IsLinkLocal())
    {
        int32_t linkIf = oifIndex;
        if (linkIf < 0)
        {
            for (uint32_t i = 0; i < m_ipv6->GetNInterfaces(); ++i)
            {
                if (!DynamicCast<LoopbackNetDevice>(m_ipv6->GetNetDevice(i)))
                {
                    linkIf = static_cast<int32_t>(i);
                    break;
                }
            }
        }
        if (linkIf < 0)
        {
            return nullptr;
        }
        rtentry = Create<Ipv6Route>();
        if (setSource)
        {
            rtentry->SetSource(m_ipv6->SourceAddressSelection(linkIf, dest));
        }
        rtentry->SetDestination(dest);
        rtentry->SetGateway(Ipv6Address::GetZero());
        rtentry->SetOutputDevice(m_ipv6->GetNetDevice(linkIf));
        return rtentry;
    }

    Ptr<RplRoutingTableEntry> best;
    auto consider = [&](RplRoutingTable& table) {
        Ptr<RplRoutingTableEntry> found;
        if (!table.LookUpEntry(dest, found, oifIndex))
        {
            return;
        }
        const uint16_t len = found->GetPrefix().GetPrefixLength();
        if (!best || len > longestMask)
        {
            longestMask = len;
            best = found;
        }
    };
    if (RplInstance* def = GetInstance(m_rplInstanceId))
    {
        consider(def->routingTable);
    }
    for (auto& e : m_instances)
    {
        if (e.first == m_rplInstanceId)
        {
            continue;
        }
        consider(e.second->routingTable);
    }


    if (best)
    {
        rtentry = Create<Ipv6Route>();
        if (setSource)
        {
            rtentry->SetSource(m_ipv6->SourceAddressSelection(best->GetInterface(), dest));
        }
        rtentry->SetDestination(best->GetDestination());
        rtentry->SetGateway(best->GetNextHop());
        rtentry->SetOutputDevice(m_ipv6->GetNetDevice(best->GetInterface()));
        NS_LOG_LOGIC("Lookup dst=" << dest << " match=" << best->GetDestination() << "/"
                                   << int(longestMask) << " via " << best->GetNextHop());
    }

    return rtentry;
}

void
Rpl::RemoveNetworkRoute(Ipv6Address network, Ipv6Prefix networkPrefix)
{
    NS_LOG_FUNCTION(this << network << networkPrefix);
    DefaultInstance().routingTable.Delete(network, networkPrefix);
}

void
Rpl::InvalidateRoutesOnInterface(uint32_t interface)
{
    NS_LOG_FUNCTION(this << interface);
    for (auto& e : m_instances)
    {
        RplInstance& inst = *e.second;
        inst.routingTable.DeleteByInterface(interface);
        // Neighbors on a down interface are unreachable and leave the parent set.
        auto& candidates = inst.parentCandidates;
        candidates.erase(std::remove_if(candidates.begin(),
                                        candidates.end(),
                                        [interface](const RplParentCandidate& c) {
                                            return c.interface == interface;
                                        }),
                         candidates.end());
        if (inst.joined && !inst.isRoot)
        {
            MaybeUpdatePreferredParent(inst);
        }
    }
}


void
Rpl::ProcessDio(RplInstance& inst,
                    Ptr<Packet> packet,
                    const DioBaseObjectHeader& dio,
                    Ipv6Address src,
                    uint32_t interface)
{
    if (inst.joined && dio.GetDodagId() != inst.dodagId)
    {
        // \RFC{6550} Sec. 8.2.2.3: a node joins only one DODAG per RPL Instance.
        std::cout << Simulator::Now().As(Time::S) << " [RPL DIO Ignore] node="
                  << GetObject<Node>()->GetId() << " inst=" << int(inst.instanceId)
                  << " src=" << src << " DODAGID=" << dio.GetDodagId()
                  << " member-of=" << inst.dodagId << "\n";
        return;
    }

    bool haveConfig = false;
    DodagConfigurationOptionHeader config;
    while (packet->GetSize() > 0)
    {
        uint8_t type;
        packet->CopyData(&type, 1);
        if (type == static_cast<uint8_t>(DioOptions::PAD1))
        {
            packet->RemoveAtStart(1);
            continue;
        }
        if (packet->GetSize() < 2)
        {
            break;
        }
        uint8_t tl[2];
        packet->CopyData(tl, 2);
        const uint32_t total = 2u + tl[1];
        if (packet->GetSize() < total)
        {
            break;
        }
        Ptr<Packet> option = packet->CreateFragment(0, total);
        packet->RemoveAtStart(total);
        if (type == static_cast<uint8_t>(DioOptions::DODAG_CONFIGURATION) && total >= 16)
        {
            option->RemoveHeader(config);
            haveConfig = true;
        }
    }

    if (inst.isRoot)
    {
        if (inst.trickleStarted)
        {
            inst.trickle.ConsistentEvent();
        }
        return;
    }

    if (haveConfig)
    {
        ApplyDodagConfiguration(inst, config);
    }

    EnsureObjectiveFunction(inst);
    UpdateParentCandidate(inst, src, interface, dio);
    MaybeUpdatePreferredParent(inst);
}

void
Rpl::EnsureObjectiveFunction(RplInstance& inst)
{
    if (inst.objectiveFunction && inst.objectiveFunction->GetOcp() == inst.ocp)
    {
        return;
    }
    inst.objectiveFunction = CreateObject<RplOf0>();
    if (inst.ocp != 0)
    {
        NS_LOG_WARN("Unsupported OCP=" << inst.ocp << " on inst " << int(inst.instanceId)
                                       << "; using OF0");
    }
}

void
Rpl::UpdateParentCandidate(RplInstance& inst,
                                Ipv6Address parent,
                                uint32_t interface,
                                const DioBaseObjectHeader& dio)
{
    RplParentCandidate candidate;
    candidate.address = parent;
    candidate.interface = interface;
    candidate.rank = dio.GetRank();
    candidate.versionNumber = dio.GetVersionNumber();
    candidate.dodagPreference = dio.GetDodagPreference();
    candidate.grounded = dio.IsGrounded();
    candidate.dodagId = dio.GetDodagId();
    candidate.mop = dio.GetModeOfOperation();
    candidate.dtsn = dio.GetDtsn();

    const std::size_t idx = FindParentCandidateIndex(inst, parent);
    if (candidate.rank == RplObjectiveFunction::INFINITE_RANK)
    {
        // \RFC{6550} Sec. 8.2.2.5: a node advertising INFINITE_RANK has detached and MUST NOT
        // remain in the parent set.
        if (idx != RplObjectiveFunction::NPOS)
        {
            inst.parentCandidates.erase(inst.parentCandidates.begin() + idx);
        }
        return;
    }
    if (idx == RplObjectiveFunction::NPOS)
    {
        inst.parentCandidates.push_back(candidate);
    }
    else
    {
        inst.parentCandidates[idx] = candidate;
    }
}

std::size_t
Rpl::FindParentCandidateIndex(const RplInstance& inst, Ipv6Address parent) const
{
    for (std::size_t i = 0; i < inst.parentCandidates.size(); ++i)
    {
        if (inst.parentCandidates[i].address == parent)
        {
            return i;
        }
    }
    return RplObjectiveFunction::NPOS;
}

RplParentSelectionContext
Rpl::MakeParentSelectionContext(const RplInstance& inst, std::size_t currentPreferredIndex) const
{
    RplParentSelectionContext ctx;
    ctx.minHopRankIncrease = inst.minHopRankIncrease;
    ctx.maxRankIncrease = inst.maxRankIncrease;
    ctx.lowestAdvertisedRank = inst.lowestAdvertisedRank;
    ctx.currentRank = inst.rank;
    ctx.currentVersion = inst.versionNumber;
    ctx.currentDodagId = inst.dodagId;
    ctx.joined = inst.joined;
    ctx.currentPreferredIndex = currentPreferredIndex;
    return ctx;
}

void
Rpl::UpdateBackupParent(RplInstance& inst, std::size_t preferredIndex)
{
    inst.backupParent = Ipv6Address::GetZero();
    inst.backupInterface = 0;
    inst.backupRank = RplObjectiveFunction::INFINITE_RANK;
    if (!inst.objectiveFunction || preferredIndex == RplObjectiveFunction::NPOS)
    {
        return;
    }
    const RplParentSelectionContext ctx = MakeParentSelectionContext(inst, preferredIndex);
    const std::size_t backup =
        inst.objectiveFunction->SelectBackupParent(inst.parentCandidates, preferredIndex, ctx);
    if (backup == RplObjectiveFunction::NPOS)
    {
        return;
    }
    const RplParentCandidate& b = inst.parentCandidates[backup];
    inst.backupParent = b.address;
    inst.backupInterface = b.interface;
    inst.backupRank = b.rank;
}

void
Rpl::NoteAdvertisedRank(RplInstance& inst)
{
    if (inst.rank < inst.lowestAdvertisedRank)
    {
        inst.lowestAdvertisedRank = inst.rank;
    }
}

void
Rpl::MaybeUpdatePreferredParent(RplInstance& inst)
{
    if (!inst.objectiveFunction || inst.isRoot)
    {
        return;
    }
    std::size_t selected = RplObjectiveFunction::NPOS;
    if (!inst.parentCandidates.empty())
    {
        const std::size_t current = FindParentCandidateIndex(inst, inst.preferredParent);
        const RplParentSelectionContext ctx = MakeParentSelectionContext(inst, current);
        selected = inst.objectiveFunction->SelectPreferredParent(inst.parentCandidates, ctx);
    }
    if (selected == RplObjectiveFunction::NPOS)
    {
        // \RFC{6552} Sec. 4.2.1 rule 1: the current parent MUST NOT be kept once it violates
        // \RFC{6550} Sec. 8 and no other candidate is acceptable.
        if (inst.joined)
        {
            DetachFromDodag(inst);
        }
        return;
    }
    const RplParentCandidate& candidate = inst.parentCandidates[selected];
    const uint16_t nextRank =
        inst.objectiveFunction->CalculateRank(candidate.rank, inst.minHopRankIncrease);
    if (inst.joined && candidate.address == inst.preferredParent && nextRank == inst.rank &&
        candidate.interface == inst.parentInterface)
    {
        UpdateBackupParent(inst, selected);
        if (inst.trickleStarted)
        {
            inst.trickle.ConsistentEvent();
        }
        return;
    }
    AcceptParent(inst, candidate);
}

void
Rpl::AcceptParent(RplInstance& inst, const RplParentCandidate& candidate)
{
    EnsureObjectiveFunction(inst);
    const bool firstJoin = !inst.joined;
    const bool parentChanged = inst.preferredParent != candidate.address;
    // inst.dodagId / versionNumber still hold the previous Version after a detach, so rejoining
    // that same Version keeps L (\RFC{6550} Sec. 8.2.2.4).
    const bool versionChanged = inst.versionNumber != candidate.versionNumber ||
                                inst.dodagId != candidate.dodagId;
    inst.joined = true;
    inst.dodagId = candidate.dodagId;
    inst.preferredParent = candidate.address;
    inst.parentInterface = candidate.interface;
    inst.parentRank = candidate.rank;
    inst.rank = inst.objectiveFunction->CalculateRank(candidate.rank, inst.minHopRankIncrease);
    inst.versionNumber = candidate.versionNumber;
    inst.mop = candidate.mop;
    inst.dodagPreference = candidate.dodagPreference;
    inst.dtsn = candidate.dtsn;
    inst.routingTable.SetDodagId(inst.dodagId);
    if (versionChanged)
    {
        // New Version / DODAG: L is reset; first advertisement will set L (\RFC{6550} Sec. 8.2.2.4).
        inst.lowestAdvertisedRank = RplObjectiveFunction::INFINITE_RANK;
    }
    InstallParentDefaultRoute(inst);

    const std::size_t preferredIndex = FindParentCandidateIndex(inst, inst.preferredParent);
    UpdateBackupParent(inst, preferredIndex);

    if (inst.instanceId == m_rplInstanceId)
    {
        m_disTimerEvent.Cancel();
    }

    std::cout << Simulator::Now().As(Time::S) << " [RPL Parent] node=" << GetObject<Node>()->GetId()
              << " inst=" << int(inst.instanceId) << " parent=" << inst.preferredParent
              << " parentRank=" << inst.parentRank << " myRank=" << inst.rank
              << " backup=" << inst.backupParent << " DODAGID=" << inst.dodagId << "\n";

    if (firstJoin)
    {
        ConfigureTrickle(inst);
        StartTrickle(inst);
    }
    else if (inst.trickleStarted && parentChanged)
    {
        inst.trickle.InconsistentEvent();
    }
    ScheduleDao(inst);
}

void
Rpl::DetachFromDodag(RplInstance& inst)
{
    // Poison the sub-DODAG with one INFINITE_RANK DIO, then leave the DODAG
    // (\RFC{6550} Sec. 8.2.2.5 / 8.2.2.6).  DODAGID, Version, and L are kept so that
    // rejoining the same Version still honors L + DAGMaxRankIncrease.
    std::cout << Simulator::Now().As(Time::S) << " [RPL Detach] node=" << GetObject<Node>()->GetId()
              << " inst=" << int(inst.instanceId) << " formerParent=" << inst.preferredParent
              << " DODAGID=" << inst.dodagId << " reason=no acceptable parent\n";
    inst.rank = RplObjectiveFunction::INFINITE_RANK;
    SendDio(inst.instanceId);

    inst.joined = false;
    inst.preferredParent = Ipv6Address::GetZero();
    inst.parentInterface = 0;
    inst.parentRank = RplObjectiveFunction::INFINITE_RANK;
    inst.backupParent = Ipv6Address::GetZero();
    inst.backupInterface = 0;
    inst.backupRank = RplObjectiveFunction::INFINITE_RANK;
    inst.routingTable.Delete(Ipv6Address("::"), Ipv6Prefix::GetZero());
    inst.daoTimerEvent.Cancel();
    StopTrickle(inst);

    if (inst.instanceId == m_rplInstanceId)
    {
        m_disAttempts = 0;
        ScheduleNextDis();
    }
}

void
Rpl::InstallParentDefaultRoute(RplInstance& inst)
{
    inst.routingTable.Delete(Ipv6Address("::"), Ipv6Prefix::GetZero());
    AddNetworkRouteTo(inst,
                           Ipv6Address("::"),
                           Ipv6Prefix::GetZero(),
                           inst.preferredParent,
                           inst.parentInterface);
}

void
Rpl::ApplyDodagConfiguration(RplInstance& inst, const DodagConfigurationOptionHeader& config)
{
    if (inst.isRoot)
    {
        return;
    }
    const uint16_t newMinHop =
        config.GetMinHopRankIncrease() == 0 ? 1 : config.GetMinHopRankIncrease();
    const bool trickleChanged = inst.dioIntervalMin != config.GetDioIntervalMin() ||
                                inst.dioIntervalDoublings != config.GetDioIntervalDoublings() ||
                                inst.dioRedundancy != config.GetDioRedundancyConstant();
    inst.authEnabled = config.IsAuthenticationEnabled();
    inst.pathControlSize = config.GetPathControlSize();
    inst.dioIntervalDoublings = config.GetDioIntervalDoublings();
    inst.dioIntervalMin = config.GetDioIntervalMin();
    inst.dioRedundancy = config.GetDioRedundancyConstant();
    const uint16_t previousOcp = inst.ocp;
    inst.maxRankIncrease = config.GetMaxRankIncrease();
    inst.minHopRankIncrease = newMinHop;
    inst.ocp = config.GetObjectiveCodePoint();
    inst.defaultLifetime = config.GetDefaultLifetime();
    inst.lifetimeUnit = config.GetLifetimeUnit();
    inst.haveDodagConfiguration = true;
    if (previousOcp != inst.ocp)
    {
        EnsureObjectiveFunction(inst);
    }
    if (trickleChanged)
    {
        ConfigureTrickle(inst);
        if (inst.trickleStarted)
        {
            inst.trickle.Reset();
        }
    }
    std::cout << Simulator::Now().As(Time::S) << " [RPL Config] node=" << GetObject<Node>()->GetId()
              << " inst=" << int(inst.instanceId) << " Imin=" << int(inst.dioIntervalMin)
              << " OCP=" << inst.ocp << "\n";
}

void
Rpl::ConfigureTrickle(RplInstance& inst)
{
    const uint32_t iminMs = 1u << inst.dioIntervalMin;
    inst.trickle.SetParameters(MilliSeconds(iminMs), inst.dioIntervalDoublings, inst.dioRedundancy);
    inst.trickle.SetFunction(&Rpl::SendDio, this);
    inst.trickle.SetArguments(inst.instanceId);
}

void
Rpl::StartTrickle(RplInstance& inst)
{
    if (!inst.joined || inst.trickleStarted)
    {
        return;
    }
    inst.trickle.Reset();
    inst.trickleStarted = true;
}

void
Rpl::StopTrickle(RplInstance& inst)
{
    inst.trickle.Stop();
    inst.trickleStarted = false;
}

void
Rpl::ScheduleDao(RplInstance& inst)
{
    if (inst.isRoot || !inst.joined || !IsStoringMode(inst))
    {
        return;
    }
    if (inst.daoTimerEvent.IsPending())
    {
        return;
    }
    inst.daoTimerEvent = Simulator::Schedule(inst.daoDelay, &Rpl::SendDao, this, inst.instanceId);
}

void
Rpl::SendDao(uint8_t instanceId)
{
    RplInstance* p = GetInstance(instanceId);
    if (!p)
    {
        return;
    }
    RplInstance& inst = *p;
    if (inst.isRoot || !inst.joined || inst.preferredParent.IsAny() || !IsStoringMode(inst))
    {
        return;
    }
    Ptr<Socket> socket = GetSocketForInterface(inst.parentInterface);
    Ipv6Address src = GetLinkLocalAddress(inst.parentInterface);
    if (!socket || src.IsAny())
    {
        return;
    }

    std::vector<std::pair<Ipv6Address, uint8_t>> targets;
    for (uint32_t i = 0; i < m_ipv6->GetNInterfaces(); ++i)
    {
        for (uint32_t j = 0; j < m_ipv6->GetNAddresses(i); ++j)
        {
            Ipv6InterfaceAddress addr = m_ipv6->GetAddress(i, j);
            if (addr.GetScope() == Ipv6InterfaceAddress::GLOBAL)
            {
                targets.emplace_back(addr.GetAddress(), 128);
            }
        }
    }
    for (const auto& entry : inst.routingTable.GetEntries())
    {
        if (entry->GetType() == RplRouteType::DOWNWARD &&
            entry->GetStatus() == RplRouteStatus::VALID)
        {
            targets.emplace_back(entry->GetDestination(), entry->GetPrefix().GetPrefixLength());
        }
    }
    if (targets.empty())
    {
        return;
    }

    Ptr<Packet> packet = Create<Packet>();
    TransitInformationOptionHeader transit;
    transit.SetPathSequence(++inst.pathSequence);
    transit.SetPathLifetime(0xFF);
    packet->AddHeader(transit);
    for (auto it = targets.rbegin(); it != targets.rend(); ++it)
    {
        RplTargetOptionHeader target;
        target.SetTarget(it->first, it->second);
        packet->AddHeader(target);
    }
    DaoBaseObjectHeader dao;
    dao.SetRplInstanceId(inst.instanceId);
    dao.SetK(true);
    dao.SetDaoSequence(++inst.daoSequence);
    packet->AddHeader(dao);

    Icmpv6Header icmp;
    icmp.SetType(RPL_ICMPV6_TYPE);
    icmp.SetCode(static_cast<uint8_t>(RplIcmpv6Code::DAO));
    uint16_t payloadLen = icmp.GetSerializedSize() + packet->GetSize();
    icmp.CalculatePseudoHeaderChecksum(src, inst.preferredParent, payloadLen, Ipv6Header::IPV6_ICMPV6);
    packet->AddHeader(icmp);
    SocketIpv6HopLimitTag hopLimitTag;
    hopLimitTag.SetHopLimit(255);
    packet->AddPacketTag(hopLimitTag);

    std::cout << Simulator::Now().As(Time::S) << " [RPL DAO Tx] node=" << GetObject<Node>()->GetId()
              << " inst=" << int(inst.instanceId) << " dst=" << inst.preferredParent
              << " targets=" << targets.size() << "\n";
    socket->SendTo(packet, 0, Inet6SocketAddress(inst.preferredParent, 0));
}

void
Rpl::SendDio(uint8_t instanceId)
{
    RplInstance* p = GetInstance(instanceId);
    if (!p || !p->joined)
    {
        return;
    }
    RplInstance& inst = *p;
    if (inst.isRoot && inst.dodagId.IsAny())
    {
        for (uint32_t i = 0; i < m_ipv6->GetNInterfaces(); ++i)
        {
            Ipv6Address id = SelectDodagId(i);
            if (!id.IsAny())
            {
                inst.dodagId = id;
                inst.routingTable.SetDodagId(inst.dodagId);
                break;
            }
        }
    }
    if (inst.dodagId.IsAny())
    {
        return;
    }
    for (const auto& entry : m_sockets)
    {
        SendDioOnInterface(inst, entry.second, entry.first, RPL_ALL_NODES_MULTICAST);
    }
}

void
Rpl::SendDioOnInterface(RplInstance& inst,
                             uint32_t interface,
                             Ptr<Socket> socket,
                             Ipv6Address dst)
{
    if (!inst.joined)
    {
        return;
    }
    if (inst.isRoot && inst.dodagId.IsAny())
    {
        inst.dodagId = SelectDodagId(interface);
        inst.routingTable.SetDodagId(inst.dodagId);
    }
    if (inst.dodagId.IsAny())
    {
        return;
    }
    Ipv6Address src = GetLinkLocalAddress(interface);
    if (src.IsAny())
    {
        return;
    }
    DioBaseObjectHeader dio = BuildDioHeader(inst);
    Ptr<Packet> packet = Create<Packet>();
    if (inst.haveDodagConfiguration || inst.isRoot)
    {
        packet->AddHeader(BuildDodagConfiguration(inst));
        inst.haveDodagConfiguration = true;
    }
    packet->AddHeader(dio);
    Icmpv6Header icmp;
    icmp.SetType(RPL_ICMPV6_TYPE);
    icmp.SetCode(static_cast<uint8_t>(RplIcmpv6Code::DIO));
    uint16_t payloadLen = icmp.GetSerializedSize() + packet->GetSize();
    icmp.CalculatePseudoHeaderChecksum(src, dst, payloadLen, Ipv6Header::IPV6_ICMPV6);
    packet->AddHeader(icmp);
    SocketIpv6HopLimitTag hopLimitTag;
    hopLimitTag.SetHopLimit(255);
    packet->AddPacketTag(hopLimitTag);
    std::cout << Simulator::Now().As(Time::S) << " [RPL DIO Tx] node=" << GetObject<Node>()->GetId()
              << " inst=" << int(inst.instanceId) << " Rank=" << dio.GetRank()
              << " DODAGID=" << dio.GetDodagId() << "\n";
    socket->SendTo(packet, 0, Inet6SocketAddress(dst, 0));
}

void
Rpl::SendDaoAck(RplInstance& inst,
                     Ipv6Address dst,
                     uint32_t interface,
                     uint8_t daoSequence,
                     uint8_t status)
{
    Ptr<Socket> socket = GetSocketForInterface(interface);
    Ipv6Address src = GetLinkLocalAddress(interface);
    if (!socket || src.IsAny())
    {
        return;
    }
    DaoAckBaseObjectHeader ack;
    ack.SetRplInstanceId(inst.instanceId);
    ack.SetDaoSequence(daoSequence);
    ack.SetStatus(status);
    Ptr<Packet> packet = Create<Packet>();
    packet->AddHeader(ack);
    Icmpv6Header icmp;
    icmp.SetType(RPL_ICMPV6_TYPE);
    icmp.SetCode(static_cast<uint8_t>(RplIcmpv6Code::DAO_ACK));
    uint16_t payloadLen = icmp.GetSerializedSize() + ack.GetSerializedSize();
    icmp.CalculatePseudoHeaderChecksum(src, dst, payloadLen, Ipv6Header::IPV6_ICMPV6);
    packet->AddHeader(icmp);
    SocketIpv6HopLimitTag hopLimitTag;
    hopLimitTag.SetHopLimit(255);
    packet->AddPacketTag(hopLimitTag);
    socket->SendTo(packet, 0, Inet6SocketAddress(dst, 0));
}

DioBaseObjectHeader
Rpl::BuildDioHeader(RplInstance& inst)
{
    NoteAdvertisedRank(inst);
    DioBaseObjectHeader dio;
    dio.SetRplInstanceId(inst.instanceId);
    dio.SetVersionNumber(inst.versionNumber);
    dio.SetRank(inst.rank);
    dio.SetGrounded(true);
    dio.SetModeOfOperation(inst.mop);
    dio.SetDodagPreference(inst.dodagPreference);
    dio.SetDtsn(inst.dtsn);
    dio.SetDodagId(inst.dodagId);
    return dio;
}

DodagConfigurationOptionHeader
Rpl::BuildDodagConfiguration(const RplInstance& inst) const
{
    DodagConfigurationOptionHeader config;
    config.SetAuthenticationEnabled(inst.authEnabled);
    config.SetPathControlSize(inst.pathControlSize);
    config.SetDioIntervalDoublings(inst.dioIntervalDoublings);
    config.SetDioIntervalMin(inst.dioIntervalMin);
    config.SetDioRedundancyConstant(static_cast<uint8_t>(
        inst.dioRedundancy > 255 ? 255 : inst.dioRedundancy));
    config.SetMaxRankIncrease(inst.maxRankIncrease);
    config.SetMinHopRankIncrease(inst.minHopRankIncrease);
    config.SetObjectiveCodePoint(inst.ocp);
    config.SetDefaultLifetime(inst.defaultLifetime);
    config.SetLifetimeUnit(inst.lifetimeUnit);
    return config;
}

void
Rpl::AddNetworkRouteTo(RplInstance& inst,
                            Ipv6Address network,
                            Ipv6Prefix networkPrefix,
                            Ipv6Address nextHop,
                            uint32_t interface)
{
    RplRouteType type = RplRouteType::DOWNWARD;
    if (nextHop.IsAny())
    {
        type = RplRouteType::LOCAL;
    }
    else if (network.IsAny() && networkPrefix.GetPrefixLength() == 0)
    {
        type = RplRouteType::UPWARD;
    }
    Ptr<RplRoutingTableEntry> existing;
    if (inst.routingTable.LookUpExact(network, networkPrefix, existing))
    {
        existing->SetNextHop(nextHop);
        existing->SetInterface(interface);
        existing->SetType(type);
        existing->SetStatus(RplRouteStatus::VALID);
        existing->SetDodagId(inst.dodagId);
        return;
    }
    Ptr<RplRoutingTableEntry> entry =
        Create<RplRoutingTableEntry>(network, networkPrefix, nextHop, interface, type);
    entry->SetDodagId(inst.dodagId);
    inst.routingTable.AddEntry(entry);
}

void
Rpl::ProcessDao(RplInstance& inst,
                    Ptr<Packet> packet,
                    const DaoBaseObjectHeader& dao,
                    Ipv6Address src,
                    uint32_t interface)
{
    if (!inst.joined || !IsStoringMode(inst))
    {
        return;
    }

    struct Target
    {
        Ipv6Address address;
        uint8_t prefixLength;
        uint8_t pathLifetime;
        uint8_t pathSequence;
    };
    std::vector<Target> targets;
    size_t pendingFrom = 0;
    while (packet->GetSize() > 0)
    {
        uint8_t type;
        packet->CopyData(&type, 1);
        if (type == static_cast<uint8_t>(DaoOptions::PAD1))
        {
            packet->RemoveAtStart(1);
            continue;
        }
        if (packet->GetSize() < 2)
        {
            break;
        }
        uint8_t tl[2];
        packet->CopyData(tl, 2);
        const uint32_t total = 2u + tl[1];
        if (packet->GetSize() < total)
        {
            break;
        }
        Ptr<Packet> option = packet->CreateFragment(0, total);
        packet->RemoveAtStart(total);
        if (type == static_cast<uint8_t>(DaoOptions::RPL_TARGET) && total >= 4)
        {
            RplTargetOptionHeader opt;
            option->RemoveHeader(opt);
            targets.push_back({opt.GetTarget(), opt.GetPrefixLength(), 0xFF, 0});
        }
        else if (type == static_cast<uint8_t>(DaoOptions::TRANSIT_INFORMATION) && total >= 6)
        {
            TransitInformationOptionHeader opt;
            option->RemoveHeader(opt);
            for (size_t k = pendingFrom; k < targets.size(); ++k)
            {
                targets[k].pathLifetime = opt.GetPathLifetime();
                targets[k].pathSequence = opt.GetPathSequence();
            }
            pendingFrom = targets.size();
        }
    }

    const uint32_t nodeId = GetObject<Node>()->GetId();
    std::cout << Simulator::Now().As(Time::S) << " [RPL DAO Rx] node=" << nodeId
              << " inst=" << int(inst.instanceId) << " src=" << src
              << " targets=" << targets.size() << "\n";

    bool changed = false;
    for (const auto& t : targets)
    {
        if (IsLocalAddress(t.address) || t.address.IsLinkLocal() || t.address.IsMulticast())
        {
            continue;
        }
        Ipv6Prefix prefix(t.prefixLength);
        Ptr<RplRoutingTableEntry> existing;
        const bool found = inst.routingTable.LookUpExact(t.address, prefix, existing);
        if (t.pathLifetime == 0)
        {
            if (found && existing->GetNextHop() == src)
            {
                inst.routingTable.Delete(t.address, prefix);
                changed = true;
            }
            continue;
        }
        if (!found || existing->GetNextHop() != src || existing->GetInterface() != interface)
        {
            AddNetworkRouteTo(inst, t.address, prefix, src, interface);
            changed = true;
            std::cout << Simulator::Now().As(Time::S) << " [RPL Route] node=" << nodeId
                      << " inst=" << int(inst.instanceId) << " add DOWNWARD " << t.address << "/"
                      << int(t.prefixLength) << " via " << src << " DODAGID=" << inst.dodagId
                      << "\n";
        }
        if (inst.routingTable.LookUpExact(t.address, prefix, existing))
        {
            existing->SetPathSequence(t.pathSequence);
            existing->SetLifeTime(t.pathLifetime == 0xFF ? Time::Max() : Seconds(t.pathLifetime));
        }
    }
    if (dao.GetK())
    {
        SendDaoAck(inst, src, interface, dao.GetDaoSequence(), 0);
    }
    if (changed)
    {
        ScheduleDao(inst);
    }
}

} // namespace ns3
