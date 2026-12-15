#include "rpl-objective-function.h"

namespace ns3
{

NS_OBJECT_ENSURE_REGISTERED(RplObjectiveFunction);

TypeId
RplObjectiveFunction::GetTypeId()
{
    static TypeId tid =
        TypeId("ns3::RplObjectiveFunction").SetParent<Object>().SetGroupName("Rpl");
    return tid;
}

RplObjectiveFunction::~RplObjectiveFunction()
{
}

} // namespace ns3
