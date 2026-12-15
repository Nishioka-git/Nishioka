/*
 * 意図: 1 つの RPL Instance の中に、Root の異なる DODAG が 2 つできることを確認する。
 *
 * scenario.cc は Root 1 台の 3 ノードで、参加・DAO・UDP を確認する。
 * このファイルはそれとは別に、同じ Instance ID でも DODAGID が違えば
 * 別の木として区別できるかを見る。UDP の到達確認はしない。
 *
 * 配置は直線。両端を Root にすると、DIO が左右から広がり、途中で境界ができる。
 *
 *   Node0 (root A) --80m-- Node1 -- ... -- Node8 --80m-- Node9 (root B)
 *
 * 電波到達距離は 100 m。間隔が 80 m なので、届くのは隣のノードだけ。
 * 1 ホップずつ親子が伸び、Rank は Root から離れるほど大きくなる。
 *
 * 両 Root は RPLInstanceID 0、Storing mode (MOP 2)。
 * DODAGID は Root のグローバルアドレスになる想定。
 *   左側: Node0 の GUA
 *   右側: Node9 の GUA
 *
 * 各ノードは 1 つの DODAG にだけ参加する。参加後は、別 DODAGID の DIO を無視する。
 * そのため Node4 と Node5 は隣同士でも、先に参加した側の DODAG に残る。
 * 経路表のエントリには、そのノードが所属する DODAGID を付ける。
 *
 * 合格条件:
 *   - 全ノードが参加している
 *   - DODAGID は root A か root B のどちらか
 *   - 両方の DODAG に 1 台以上いる
 * メンバー数の 5 と 5 は、この配置で期待される分割であり、合格条件にはしない。
 */

#include "ns3/core-module.h"
#include "ns3/internet-module.h"
#include "ns3/lr-wpan-module.h"
#include "ns3/mobility-module.h"
#include "ns3/rpl-module.h"
#include "ns3/sixlowpan-module.h"

#include <set>
#include <string>
#include <vector>

using namespace ns3;
// LrWpanMac など IEEE 802.15.4 の型は ns3::lrwpan にある。RPL の型は ns3 にある。
using namespace ns3::lrwpan;

namespace
{

constexpr uint16_t kPanId = 5;
constexpr uint32_t kNodeCount = 10; // 両端 Root と、その間のノードを置くための台数
constexpr double kSpacingM = 80.0;  // 隣とは届き、1 つ飛ばしとは届かない間隔
constexpr double kRangeM = 100.0;

// ノードに載っている RPL を取り出す。以降の Root 指定と所属確認に使う。
Ptr<Rpl>
GetRpl(Ptr<Node> node)
{
    return Ipv6RoutingHelper::GetRouting<Rpl>(node->GetObject<Ipv6>()->GetRoutingProtocol());
}

} // namespace

int
main(int argc, char** argv)
{
    CommandLine cmd(__FILE__);
    cmd.Parse(argc, argv);

    NodeContainer nodes;
    nodes.Create(kNodeCount);

    // 位置は固定。移動による参加のやり直しは、この確認の対象外。
    MobilityHelper mobility;
    mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel");
    Ptr<ListPositionAllocator> positions = CreateObject<ListPositionAllocator>();
    for (uint32_t i = 0; i < kNodeCount; ++i)
    {
        positions->Add(Vector(kSpacingM * i, 0.0, 0.0));
    }
    mobility.SetPositionAllocator(positions);
    mobility.Install(nodes);

    // 到達距離を切ることで、DIO が隣へだけ渡り、マルチホップの木になるようにする。
    LrWpanHelper lrWpanHelper;
    lrWpanHelper.SetPropagationDelayModel("ns3::ConstantSpeedPropagationDelayModel");
    lrWpanHelper.AddPropagationLossModel("ns3::RangePropagationLossModel",
                                         "MaxRange",
                                         DoubleValue(kRangeM));
    NetDeviceContainer lrwpanDevices = lrWpanHelper.Install(nodes);

    // PAN ID を揃え、短いアドレスをノードごとに変える。
    // 6LoWPAN はこの短いアドレスから IPv6 のインタフェース ID を作る。
    // 802.15.4 のスキャンやアソシエーションは行わない。
    for (uint32_t i = 0; i < lrwpanDevices.GetN(); ++i)
    {
        Ptr<LrWpanMac> mac = lrwpanDevices.Get(i)->GetObject<LrWpanNetDevice>()->GetMac();
        mac->SetPanId(kPanId);
        Ptr<MacPibAttributes> shortAttr = Create<MacPibAttributes>();
        shortAttr->macShortAddress = Mac16Address(static_cast<uint16_t>(i + 1));
        mac->MlmeSetRequest(MacPibAttributeIdentifier::macShortAddress, shortAttr);
    }

    // ルーティングを RPL にする。
    RplHelper rplHelper;
    InternetStackHelper internetv6;
    internetv6.SetRoutingHelper(rplHelper);
    internetv6.Install(nodes);

    // 全ノードを同じ Instance 0 に置く。
    // Instance が同じでも、Root が違えば DODAGID の違う木になる、という点が確認対象。
    std::vector<Ptr<Rpl>> rplByNode;
    rplByNode.reserve(kNodeCount);
    for (uint32_t i = 0; i < kNodeCount; ++i)
    {
        Ptr<Rpl> rpl = GetRpl(nodes.Get(i));
        NS_ABORT_MSG_UNLESS(rpl, "RPL routing protocol was not installed on node " << i);
        rpl->SetAttribute("RplInstanceId", UintegerValue(0));
        rplByNode.push_back(rpl);
    }

    // 左端を Root A にする。MOP 2 なので、DAO で下り経路も作る。
    rplByNode[0]->SetRoot(true);
    rplByNode[0]->SetAttribute("ModeOfOperation",
                               EnumValue<ModeOfOperation>(ModeOfOperation::STORING_NO_MULTICAST));
    // 右端を Root B にする。Instance ID は Root A と同じ 0 のまま。
    rplByNode[kNodeCount - 1]->SetRoot(true);
    rplByNode[kNodeCount - 1]->SetAttribute(
        "ModeOfOperation",
        EnumValue<ModeOfOperation>(ModeOfOperation::STORING_NO_MULTICAST));

    SixLowPanHelper sixlowpan;
    NetDeviceContainer devices = sixlowpan.Install(lrwpanDevices);

    // グローバルアドレスを付ける。2 番目の引数 true はアドレス設定を有効にする指定。
    // DODAGID には、このあと読む Root のグローバルアドレスを使う。
    Ipv6AddressHelper ipv6;
    ipv6.SetBase(Ipv6Address("2001:2::"), Ipv6Prefix(64));
    Ipv6InterfaceContainer deviceInterfaces = ipv6.Assign(devices,
                                                          std::vector<bool>(kNodeCount, true),
                                                          std::vector<bool>(kNodeCount, false));

    // 合格判定で使う DODAGID。Root 自身のグローバルアドレスと一致する想定。
    const Ipv6Address rootA = deviceInterfaces.GetAddress(0, 1);
    const Ipv6Address rootB = deviceInterfaces.GetAddress(kNodeCount - 1, 1);

    std::cout << "Topology: Node0(root A) --80m-- ... --80m-- Node9(root B), MaxRange=100m\n"
              << "Instance: all nodes RplInstanceId=0; MOP=2 (Storing)\n"
              << "Expect: DODAGID " << rootA << " on the left, " << rootB << " on the right.\n\n";

    for (uint32_t i = 0; i < kNodeCount; ++i)
    {
        std::cout << "Node" << i << " GUA=" << deviceInterfaces.GetAddress(i, 1) << "\n";
    }
    std::cout << "\n";

    // 20 秒は、DIO の広がりと DAO の下り経路が揃うのを待つ時間。
    // 経路表を出し、左右の DODAGID が混ざっていないかを目で確認できるようにする。
    const Time simTime = Seconds(20);
    Ptr<OutputStreamWrapper> stream = Create<OutputStreamWrapper>(&std::cout);
    for (uint32_t i = 0; i < rplByNode.size(); ++i)
    {
        Simulator::Schedule(simTime, &Rpl::PrintRoutingTable, rplByNode[i], stream, Time::S);
    }

    Simulator::Stop(simTime + MicroSeconds(1));
    Simulator::Run();

    // 終了後の所属を集計する。木の形（親と Rank）は表示するが、合否には使わない。
    std::cout << "\n=== Final DODAG membership (Instance 0) ===\n";
    std::set<Ipv6Address> seen;
    bool allJoined = true;
    bool idsKnown = true;
    uint32_t countA = 0;
    uint32_t countB = 0;

    for (uint32_t i = 0; i < kNodeCount; ++i)
    {
        Ptr<Rpl> rpl = rplByNode[i];
        const Ipv6Address id = rpl->GetDodagId();
        seen.insert(id);
        if (!rpl->IsJoined())
        {
            allJoined = false;
        }
        // Root 以外のアドレスが DODAGID になっていれば、想定した 2 つの木ではない。
        if (id != rootA && id != rootB)
        {
            idsKnown = false;
        }
        if (id == rootA)
        {
            ++countA;
        }
        if (id == rootB)
        {
            ++countB;
        }
        std::cout << "Node" << i << " joined=" << rpl->IsJoined() << " root=" << rpl->IsRoot()
                  << " rank=" << rpl->GetRank() << " parent=" << rpl->GetPreferredParent()
                  << " DODAGID=" << id << "\n";
    }

    // 片側だけができた場合は不合格。両方にメンバーがいれば、同じ Instance に 2 DODAG がある。
    const bool twoDodags = (countA > 0 && countB > 0 && idsKnown && allJoined);
    std::cout << "\nDODAG A members=" << countA << " DODAG B members=" << countB
              << " distinct DODAGIDs=" << seen.size() << "\n";
    if (twoDodags)
    {
        std::cout << "PASS: one Instance contains two DODAGs identified by DODAGID.\n";
    }
    else
    {
        std::cout << "UNEXPECTED: two DODAGs were not both formed on Instance 0.\n";
    }

    Simulator::Destroy();
    return twoDodags ? 0 : 1;
}
